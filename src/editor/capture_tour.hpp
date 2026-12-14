#ifndef HADES_EDITOR_CAPTURE_TOUR_HPP
#define HADES_EDITOR_CAPTURE_TOUR_HPP

#include <array>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace hades
{
  /// Drives the editor through a scripted sequence of steps read from a JSON
  /// file and saves frames along the way, which is how the screenshots and the
  /// homepage animation in the docs are produced (see
  /// `scripts/capture_docs_media.sh`).
  ///
  /// The tour advances by a fixed timestep, so a recording plays back at the
  /// same speed however long the frame readback takes. Input is synthetic,
  /// with keys posted as SDL events (reaching ImGui and a running game alike)
  /// and the mouse fed to ImGui directly, which keeps the real pointer out of
  /// the recording.
  class CaptureTour
  {
  public:
    /// What the tour needs from the editor, bound by the window manager.
    struct Host
    {
      std::function<bool(const std::string &path)> openWorkspace;
      std::function<bool(const std::string &entityName)> selectEntity;
      std::function<void(const std::string &pluginId)> showPlugin;
      std::function<void(const std::string &pluginId)> hidePlugin;
      std::function<void(const std::string &relativePath)> openBlueprint;
      std::function<void(bool play)> setPlaying;
      std::function<bool()> isPlaying;
      std::function<void(bool enabled)> setGameView;
      /// Target x, y, z, distance, yaw and pitch of the scene camera.
      std::function<std::array<float, 6>()> getCamera;
      std::function<void(const std::array<float, 6> &pose)> setCamera;
      std::function<void(const std::string &path)> captureFrame;
      /// Logs the positions of entities whose names start with a prefix,
      /// which helps when writing a tour that plays a game.
      std::function<void(const std::string &namePrefix)> logPositions;
      std::function<void()> quit;
    };

    struct MouseState
    {
      float x = 0.0f;
      float y = 0.0f;
      bool leftDown = false;
      bool rightDown = false;
      float wheel = 0.0f;
      bool ctrlDown = false;
    };

    bool load(const std::filesystem::path &tourFile, const std::filesystem::path &outputDirectory, std::string *errorMessage);

    bool active() const { return loaded_ && !finished_; }
    int window_width() const { return windowWidth_; }
    int window_height() const { return windowHeight_; }
    float timestep() const { return 1.0f / static_cast<float>(framesPerSecond_); }
    const MouseState &mouse() const { return mouse_; }

    /// Runs the steps due this frame. Call once per frame before the editor
    /// renders, after the platform backend has started the ImGui frame.
    void update(Host &host);

    /// Draws a pointer at the synthetic mouse position, since the operating
    /// system cursor is not part of the swapchain image.
    void draw_cursor() const;

  private:
    struct HeldKey
    {
      int keyCode = 0;
      int framesLeft = 0;
    };

    bool run_step(const nlohmann::json &step, Host &host);
    void advance_mouse();
    void advance_camera(Host &host);
    void post_key(int keyCode, bool down) const;
    int seconds_to_frames(double seconds) const;

    bool loaded_ = false;
    bool finished_ = false;
    std::filesystem::path outputDirectory_;
    std::vector<nlohmann::json> steps_;
    std::size_t nextStep_ = 0;
    int framesPerSecond_ = 30;
    int windowWidth_ = 1600;
    int windowHeight_ = 900;
    bool drawCursor_ = true;

    int waitFrames_ = 0;
    int waitForPlayFrames_ = 0;
    bool waitingForPlay_ = false;

    MouseState mouse_;
    float mouseFromX_ = 0.0f;
    float mouseFromY_ = 0.0f;
    float mouseToX_ = 0.0f;
    float mouseToY_ = 0.0f;
    int mouseMoveFrames_ = 0;
    int mouseMoveFrame_ = 0;
    int releaseClickFrames_ = 0;

    std::array<float, 6> cameraFrom_{};
    std::array<float, 6> cameraTo_{};
    int cameraMoveFrames_ = 0;
    int cameraMoveFrame_ = 0;

    std::vector<HeldKey> heldKeys_;

    bool recording_ = false;
    int recordStride_ = 2;
    int recordCounter_ = 0;
    int recordedFrames_ = 0;
    std::filesystem::path recordDirectory_;
  };
}

#endif
