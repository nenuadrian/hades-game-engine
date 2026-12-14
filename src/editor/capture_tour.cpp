#include "capture_tour.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <system_error>

#include <SDL.h>

#include "imgui.h"
#include "imgui_internal.h"

#include "../engine/core/log.hpp"

namespace hades
{
  namespace
  {
    float smoothstep(float t)
    {
      t = std::clamp(t, 0.0f, 1.0f);
      return t * t * (3.0f - 2.0f * t);
    }
  }

  bool CaptureTour::load(
      const std::filesystem::path &tourFile,
      const std::filesystem::path &outputDirectory,
      std::string *errorMessage)
  {
    std::ifstream stream(tourFile);
    if (!stream)
    {
      if (errorMessage != nullptr)
      {
        *errorMessage = "cannot open tour file " + tourFile.string();
      }
      return false;
    }

    nlohmann::json document;
    try
    {
      stream >> document;
    }
    catch (const nlohmann::json::exception &error)
    {
      if (errorMessage != nullptr)
      {
        *errorMessage = "tour file is not valid JSON: " + std::string(error.what());
      }
      return false;
    }

    if (!document.contains("steps") || !document["steps"].is_array())
    {
      if (errorMessage != nullptr)
      {
        *errorMessage = "tour file needs a \"steps\" array";
      }
      return false;
    }

    framesPerSecond_ = std::max(1, document.value("fps", 30));
    recordStride_ = std::max(1, document.value("recordStride", 2));
    drawCursor_ = document.value("cursor", true);
    if (document.contains("window") && document["window"].is_array() && document["window"].size() == 2)
    {
      windowWidth_ = document["window"][0].get<int>();
      windowHeight_ = document["window"][1].get<int>();
    }
    mouse_.x = mouseToX_ = static_cast<float>(windowWidth_) * 0.5f;
    mouse_.y = mouseToY_ = static_cast<float>(windowHeight_) * 0.5f;

    steps_.assign(document["steps"].begin(), document["steps"].end());
    outputDirectory_ = outputDirectory;
    std::error_code ec;
    std::filesystem::create_directories(outputDirectory_, ec);
    if (ec)
    {
      if (errorMessage != nullptr)
      {
        *errorMessage = "cannot create " + outputDirectory_.string() + ": " + ec.message();
      }
      return false;
    }

    loaded_ = true;
    return true;
  }

  int CaptureTour::seconds_to_frames(double seconds) const
  {
    return std::max(0, static_cast<int>(std::lround(seconds * framesPerSecond_)));
  }

  void CaptureTour::post_key(int keyCode, bool down) const
  {
    SDL_Event event{};
    event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.key.keysym.sym = keyCode;
    event.key.keysym.scancode = SDL_GetScancodeFromKey(keyCode);
    SDL_PushEvent(&event);
  }

  void CaptureTour::advance_mouse()
  {
    mouse_.wheel = 0.0f;
    if (mouseMoveFrame_ < mouseMoveFrames_)
    {
      ++mouseMoveFrame_;
      const float t = smoothstep(static_cast<float>(mouseMoveFrame_) / static_cast<float>(mouseMoveFrames_));
      mouse_.x = mouseFromX_ + (mouseToX_ - mouseFromX_) * t;
      mouse_.y = mouseFromY_ + (mouseToY_ - mouseFromY_) * t;
    }

    if (releaseClickFrames_ > 0 && --releaseClickFrames_ == 0)
    {
      mouse_.leftDown = false;
      mouse_.rightDown = false;
    }
  }

  void CaptureTour::advance_camera(Host &host)
  {
    if (cameraMoveFrame_ >= cameraMoveFrames_)
    {
      return;
    }
    ++cameraMoveFrame_;
    const float t = smoothstep(static_cast<float>(cameraMoveFrame_) / static_cast<float>(cameraMoveFrames_));
    std::array<float, 6> pose{};
    for (std::size_t i = 0; i < pose.size(); ++i)
    {
      pose[i] = cameraFrom_[i] + (cameraTo_[i] - cameraFrom_[i]) * t;
    }
    host.setCamera(pose);
  }

  void CaptureTour::update(Host &host)
  {
    if (!active())
    {
      return;
    }

    advance_mouse();
    advance_camera(host);

    for (auto it = heldKeys_.begin(); it != heldKeys_.end();)
    {
      if (--it->framesLeft <= 0)
      {
        post_key(it->keyCode, false);
        it = heldKeys_.erase(it);
      }
      else
      {
        ++it;
      }
    }

    if (recording_ && (recordCounter_++ % recordStride_) == 0)
    {
      char name[32];
      std::snprintf(name, sizeof(name), "%05d.bmp", recordedFrames_++);
      host.captureFrame((recordDirectory_ / name).string());
    }

    if (waitingForPlay_)
    {
      if (host.isPlaying())
      {
        waitingForPlay_ = false;
      }
      else if (--waitForPlayFrames_ <= 0)
      {
        Log::error_tagged("tour", "play mode did not start in time, stopping the tour");
        finished_ = true;
        host.quit();
        return;
      }
      else
      {
        return;
      }
    }

    if (waitFrames_ > 0)
    {
      --waitFrames_;
      return;
    }
    if (mouseMoveFrame_ < mouseMoveFrames_ || cameraMoveFrame_ < cameraMoveFrames_)
    {
      return;
    }

    while (nextStep_ < steps_.size())
    {
      const nlohmann::json &step = steps_[nextStep_++];
      if (!run_step(step, host))
      {
        return;
      }
    }

    if (nextStep_ >= steps_.size() && waitFrames_ == 0 && !waitingForPlay_)
    {
      Log::info_tagged("tour", "tour finished, %d recorded frames", recordedFrames_);
      finished_ = true;
      host.quit();
    }
  }

  // Returns true when the next step can run in the same frame, and false
  // when this step has to play out over the frames that follow.
  bool CaptureTour::run_step(const nlohmann::json &step, Host &host)
  {
    if (step.contains("note"))
    {
      Log::info_tagged("tour", "%s", step["note"].get<std::string>().c_str());
    }

    if (step.contains("workspace"))
    {
      if (!host.openWorkspace(step["workspace"].get<std::string>()))
      {
        Log::error_tagged("tour", "cannot open workspace %s", step["workspace"].get<std::string>().c_str());
        finished_ = true;
        host.quit();
        return false;
      }
    }
    if (step.contains("select"))
    {
      if (!host.selectEntity(step["select"].get<std::string>()))
      {
        Log::warn_tagged("tour", "no entity named %s", step["select"].get<std::string>().c_str());
      }
    }
    if (step.contains("show"))
    {
      host.showPlugin(step["show"].get<std::string>());
    }
    if (step.contains("hide"))
    {
      host.hidePlugin(step["hide"].get<std::string>());
    }
    if (step.contains("window"))
    {
      // Places a floating window, matched by the end of its title so icon
      // prefixes in the title do not need spelling out.
      const std::string title = step["window"].get<std::string>();
      ImGuiWindow *match = nullptr;
      for (ImGuiWindow *window : ImGui::GetCurrentContext()->Windows)
      {
        const std::string name = window->Name;
        if (name.size() >= title.size() && name.compare(name.size() - title.size(), title.size(), title) == 0)
        {
          match = window;
          break;
        }
      }
      if (match == nullptr)
      {
        Log::warn_tagged("tour", "no window titled %s", title.c_str());
      }
      else
      {
        if (step.contains("pos"))
        {
          ImGui::SetWindowPos(match, ImVec2(step["pos"][0].get<float>(), step["pos"][1].get<float>()));
        }
        if (step.contains("size"))
        {
          ImGui::SetWindowSize(match, ImVec2(step["size"][0].get<float>(), step["size"][1].get<float>()));
        }
        ImGui::FocusWindow(match);
      }
    }
    if (step.contains("blueprint"))
    {
      host.openBlueprint(step["blueprint"].get<std::string>());
    }
    if (step.contains("game_view"))
    {
      host.setGameView(step["game_view"].get<bool>());
    }
    if (step.contains("ctrl"))
    {
      mouse_.ctrlDown = step["ctrl"].get<bool>();
    }
    if (step.contains("key"))
    {
      const std::string name = step["key"].get<std::string>();
      const SDL_Keycode keyCode = SDL_GetKeyFromName(name.c_str());
      if (keyCode == SDLK_UNKNOWN)
      {
        Log::warn_tagged("tour", "unknown key %s", name.c_str());
      }
      else
      {
        post_key(keyCode, true);
        heldKeys_.push_back({keyCode, std::max(1, seconds_to_frames(step.value("hold", 0.1)))});
      }
    }
    if (step.contains("scroll"))
    {
      mouse_.wheel = step["scroll"].get<float>();
    }
    if (step.contains("press"))
    {
      (step["press"].get<std::string>() == "right" ? mouse_.rightDown : mouse_.leftDown) = true;
    }
    if (step.contains("release"))
    {
      (step["release"].get<std::string>() == "right" ? mouse_.rightDown : mouse_.leftDown) = false;
    }
    if (step.contains("click"))
    {
      (step["click"].get<std::string>() == "right" ? mouse_.rightDown : mouse_.leftDown) = true;
      releaseClickFrames_ = 2;
    }
    if (step.contains("log_positions"))
    {
      host.logPositions(step["log_positions"].get<std::string>());
    }
    if (step.contains("screenshot"))
    {
      host.captureFrame((outputDirectory_ / (step["screenshot"].get<std::string>() + ".bmp")).string());
    }
    if (step.contains("record"))
    {
      if (step["record"].is_string())
      {
        recordDirectory_ = outputDirectory_ / step["record"].get<std::string>();
        std::error_code ec;
        std::filesystem::remove_all(recordDirectory_, ec);
        std::filesystem::create_directories(recordDirectory_, ec);
        recording_ = true;
        recordCounter_ = 0;
        recordedFrames_ = 0;
      }
      else
      {
        // false pauses and true resumes the current recording, so slow
        // moments such as compiling scripts stay out of it.
        recording_ = step["record"].get<bool>() && !recordDirectory_.empty();
      }
    }
    if (step.contains("quit"))
    {
      finished_ = true;
      host.quit();
      return false;
    }

    bool blocks = false;
    if (step.contains("play"))
    {
      const bool play = step["play"].get<bool>();
      host.setPlaying(play);
      if (play)
      {
        waitingForPlay_ = true;
        waitForPlayFrames_ = seconds_to_frames(step.value("timeout", 120.0));
        blocks = true;
      }
    }
    if (step.contains("await_play"))
    {
      // Waits for play mode that a click on the toolbar has asked for.
      waitingForPlay_ = true;
      waitForPlayFrames_ = seconds_to_frames(step.value("timeout", 120.0));
      blocks = true;
    }
    if (step.contains("mouse"))
    {
      mouseFromX_ = mouse_.x;
      mouseFromY_ = mouse_.y;
      mouseToX_ = step["mouse"][0].get<float>();
      mouseToY_ = step["mouse"][1].get<float>();
      mouseMoveFrames_ = std::max(1, seconds_to_frames(step.value("over", 0.6)));
      mouseMoveFrame_ = 0;
      blocks = true;
    }
    if (step.contains("camera"))
    {
      // "camera": [targetX, targetY, targetZ, distance, yaw, pitch], eased
      // over "over" seconds, or set at once when "over" is 0.
      cameraFrom_ = host.getCamera();
      for (std::size_t i = 0; i < cameraTo_.size(); ++i)
      {
        cameraTo_[i] = step["camera"][i].get<float>();
      }
      cameraMoveFrames_ = seconds_to_frames(step.value("over", 0.0));
      cameraMoveFrame_ = 0;
      if (cameraMoveFrames_ == 0)
      {
        host.setCamera(cameraTo_);
      }
      else
      {
        blocks = true;
      }
    }
    if (step.contains("wait"))
    {
      waitFrames_ = seconds_to_frames(step["wait"].get<double>());
      blocks = blocks || waitFrames_ > 0;
    }
    // A screenshot saves the frame being built, which means the next step has
    // to wait a frame before it changes the editor.
    return !blocks && !step.contains("screenshot");
  }

  void CaptureTour::draw_cursor() const
  {
    if (!active() || !drawCursor_)
    {
      return;
    }

    // A classic arrow pointer, white with a dark outline, drawn above all
    // windows at the synthetic position.
    ImDrawList *drawList = ImGui::GetForegroundDrawList();
    const float scale = 1.15f;
    const ImVec2 origin(mouse_.x, mouse_.y);
    const ImVec2 shape[] = {
        {0.0f, 0.0f}, {0.0f, 17.0f}, {4.2f, 13.2f}, {7.2f, 19.8f}, {10.0f, 18.6f}, {7.1f, 12.2f}, {12.6f, 12.2f}};
    ImVec2 points[IM_ARRAYSIZE(shape)];
    for (int i = 0; i < IM_ARRAYSIZE(shape); ++i)
    {
      points[i] = ImVec2(origin.x + shape[i].x * scale, origin.y + shape[i].y * scale);
    }
    drawList->AddConcavePolyFilled(points, IM_ARRAYSIZE(points), IM_COL32(255, 255, 255, 255));
    drawList->AddPolyline(points, IM_ARRAYSIZE(points), IM_COL32(20, 20, 20, 255), ImDrawFlags_Closed, 1.4f);
    if (mouse_.leftDown)
    {
      drawList->AddCircle(origin, 11.0f, IM_COL32(120, 220, 140, 220), 24, 2.0f);
    }
  }
}
