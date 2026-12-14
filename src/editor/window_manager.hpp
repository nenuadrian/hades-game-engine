#ifndef HADES_EDITOR_WINDOW_MANAGER_HPP
#define HADES_EDITOR_WINDOW_MANAGER_HPP

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "../engine/core/ecs/component_manager.hpp"
#include "../engine/core/ecs/entity_manager.hpp"
#include "../engine/core/ecs/system_manager.hpp"
#include "../engine/blueprint/blueprint_engine_host.hpp"
#include "../engine/blueprint/blueprint_runtime.hpp"
#include "../engine/core/events/event_bus.hpp"
#include "../engine/runtime/script_runtime.hpp"
#include "capture_tour.hpp"
#include "detached_play_window.hpp"
#include "editor.hpp"
#include "workspace_manager.hpp"

struct SDL_Window;
union SDL_Event;
struct ImGuiContext;

namespace hades
{
  class AudioEngine;
  class AudioSystem;
  class PhysicsSystem;
  class PhysicsWorld;
  class Renderer;
  class RenderSystem;
#ifdef HADES_ENABLE_API
  class HadesAPI;
#endif

  class WindowManager
  {
  private:
    struct SDLWindowDeleter
    {
      void operator()(SDL_Window *window) const;
    };

    class SdlSession
    {
    public:
      bool init(std::uint32_t flags);
      ~SdlSession();

    private:
      bool initialized = false;
    };

    class ImGuiSession
    {
    public:
      bool init(SDL_Window *window, Renderer &renderer, bool enableViewports = false);
      void process_event(const SDL_Event &event);
      /// `tour`, when set, supplies the timestep and the mouse for this frame.
      void begin_frame(const CaptureTour *tour = nullptr);
      void render();
      void close();
      ~ImGuiSession();

    private:
      void shutdown();

      ImGuiContext *context_ = nullptr;
      Renderer *renderer_ = nullptr;
      bool enableViewports_ = false;
      bool initialized = false;
    };

    using WindowPtr = std::unique_ptr<SDL_Window, SDLWindowDeleter>;

    EntityManager entityManager;
    ComponentManager componentManager;
    SystemManager systemManager;
    EventBus eventBus;
    ScriptRuntime scriptRuntime;
    BlueprintRuntime blueprintRuntime;
    EngineBlueprintHost blueprintHost;
    WorkspaceManager workspaceManager;
    Editor editor;
    // Keep destruction order: ImGui, audio, renderer, SDL window, then SDL itself.
    SdlSession sdl_session;
    WindowPtr window{nullptr};
    DetachedPlayWindow playWindow;
    std::unique_ptr<Renderer> renderer;
    std::unique_ptr<AudioEngine> audio_engine;
    std::shared_ptr<AudioSystem> audioSystem;
    std::unique_ptr<PhysicsWorld> physics_world;
    std::shared_ptr<PhysicsSystem> physicsSystem;
    std::shared_ptr<RenderSystem> renderSystem;
    ImGuiSession imgui_session;
    bool initialized = false;
    bool running = false;
    bool wasPlayingLastFrame = false;
  #ifdef HADES_ENABLE_API
    std::unique_ptr<HadesAPI> previewApi_;
  #endif
    bool creatingWorkspace = false;
    std::string workspaceStatusMessage;
    std::array<char, 1024> createWorkspaceParentBuffer{};
    std::array<char, 256> createWorkspaceNameBuffer{};
    std::vector<std::uint32_t> workspaceLogoPixels;
    int workspaceLogoWidth = 0;
    int workspaceLogoHeight = 0;
    std::string imguiIniPath_;
    std::unordered_set<std::int64_t> activeTrackpadFingers_;

    void request_quit();
    bool persist_workspace_state(const std::filesystem::path &workspacePath, std::string *errorMessage = nullptr);
    void process_editor_events();
    void render_workspace_logo() const;
    void render_workspace_selector();
    void open_workspace(const std::string &workspacePath);
    void create_workspace();
    void seed_default_world_entities(const std::filesystem::path &workspacePath);
    void reset_workspace_session();
    void stop_active_play_mode(const std::string &message = std::string());
    void sync_play_window();
  #ifdef HADES_ENABLE_API
    void start_preview_api_if_needed();
    void stop_preview_api();
    std::string collect_preview_entity_state_json();
  #endif
    void update_window_title();
    bool init();
    void render_frame();
    void bind_tour_host();
    bool select_entity_by_name(const std::string &name);

    CaptureTour tour_;
    CaptureTour::Host tourHost_;

  public:
    WindowManager();
    ~WindowManager();

    /// Runs `tourFile` once the editor starts, saving frames into
    /// `outputDirectory`. Call before run().
    bool load_tour(const std::filesystem::path &tourFile, const std::filesystem::path &outputDirectory, std::string *errorMessage);

    int run();
  };
}

#endif
