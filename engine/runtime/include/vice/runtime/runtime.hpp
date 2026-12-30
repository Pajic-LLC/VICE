#pragma once

#include <vice/platform/event.hpp>
#include <vice/platform/types.hpp>
#include <vice/project/project.hpp>
#include <vice/render/rhi.hpp>
#include <vice/runtime/astronomy.hpp>
#include <vice/runtime/observation.hpp>
#include <vice/runtime/module_api.hpp>
#include <vice/runtime/local_first_person.hpp>
#include <vice/runtime/offline_focus.hpp>
#include <vice/runtime/render_quality.hpp>
#include <vice/runtime/render_resolution.hpp>
#include <vice/world/world.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace vice::jobs { class Scheduler; }
namespace vice::rigid_body { class AuthoredSimulation; }
namespace vice::presentation { class System; }

namespace vice::runtime {

struct LaunchPaths {
    std::filesystem::path manifest;
    std::filesystem::path cooked_cache_root;
};

struct LoadedProject {
    project::Manifest manifest;
    std::filesystem::path manifest_path;
    std::filesystem::path cooked_content_root;
    std::filesystem::path startup_world_path;
    std::unique_ptr<world::World> world;
};

struct LoadResult {
    std::optional<LoadedProject> project;
    std::string diagnostics;
};

[[nodiscard]] LaunchPaths staged_launch_paths(
    const std::filesystem::path& executable,
    std::string* diagnostics = nullptr
);

[[nodiscard]] LaunchPaths explicit_launch_paths(
    const std::filesystem::path& manifest,
    const std::filesystem::path& cooked_cache_root,
    std::string* diagnostics = nullptr
);

[[nodiscard]] LoadResult load_project(const LaunchPaths& launch);
[[nodiscard]] bool requires_authored_physics(const world::World& world);
[[nodiscard]] bool reset_project_physics(world::World& world, const std::filesystem::path& cooked_content_root,
                                          jobs::Scheduler& jobs, rigid_body::AuthoredSimulation& physics,
                                          std::string& diagnostics);

class PresentationProxySession;
struct GameContext {
    const project::Manifest& project;
    world::World& world;
    rigid_body::AuthoredSimulation* physics = nullptr;
    presentation::System* presentation = nullptr;
    OfflineFocus* offline_focus = nullptr;  // Native launcher only; null for capture, editor, unknown hosts.
    // Runtime-owned and available only during the writable update callback.
    std::optional<module::LocalFirstPersonRequest>* local_first_person_request = nullptr;
    // Optional local host-owned record. Headless/capture hosts leave null.
    const module::GamepadSnapshot* local_gamepad = nullptr;
    bool local_gamepad_update = false;
    bool visual_joint_update = false; // explicit opted-in focused update only
    PresentationProxySession* presentation_proxy_session = nullptr; // owner-local native only
    bool presentation_proxy_admit=false,presentation_proxy_update=false;
    // Dev-only native local mailbox. Cleared each real game update and on focus
    // loss/stop; capture/editor and retail leave null. The host validates actor,
    // attachment, tick and current physics before displaying anything.
    std::optional<module::DeveloperVehicleTelemetry>* developer_vehicle_hud=nullptr;
    bool developer_vehicle_hud_update=false;
};

class GameModule {
public:
    virtual ~GameModule() = default;
    [[nodiscard]] virtual bool wants_local_gamepad() const noexcept { return false; }
    [[nodiscard]] virtual bool wants_visual_joint_offsets() const noexcept { return false; }
    [[nodiscard]] virtual bool wants_presentation_proxies() const noexcept { return false; }

    [[nodiscard]] virtual bool on_start(GameContext& context) {
        (void)context;
        return true;
    }

    virtual void on_event(GameContext& context, const platform::Event& event) {
        (void)context;
        (void)event;
    }

    virtual void on_update(GameContext& context, double delta_seconds) {
        (void)context;
        (void)delta_seconds;
    }

    virtual void on_frame(GameContext& context, render::Color& clear_color) {
        (void)context;
        (void)clear_color;
    }

    virtual void on_stop(GameContext& context) {
        (void)context;
    }
};

class GameModuleLifecycle final {
public:
    GameModuleLifecycle(GameModule& module, GameContext context) noexcept;
    ~GameModuleLifecycle();

    GameModuleLifecycle(const GameModuleLifecycle&) = delete;
    GameModuleLifecycle& operator=(const GameModuleLifecycle&) = delete;

    [[nodiscard]] bool start();
    void event(const platform::Event& event);
    void update(double delta_seconds);
    void frame(render::Color& clear_color);
    void stop();

    [[nodiscard]] std::optional<LocalFirstPersonView> resolve_local_view() const noexcept;
    [[nodiscard]] bool started() const noexcept { return started_; }
    [[nodiscard]] bool stopped() const noexcept { return stopped_; }

private:
    GameModule* module_ = nullptr;
    GameContext context_;
    std::optional<module::LocalFirstPersonRequest> local_first_person_request_;
    bool started_ = false;
    bool stopped_ = false;
    bool visual_joint_focused_=true;
};

struct EventDecision {
    bool quit = false;
    std::optional<platform::WindowMetrics> resize;
};

[[nodiscard]] EventDecision classify_event(
    const platform::Event& event,
    platform::WindowId game_window
) noexcept;

struct ApplicationConfig {
    std::uint32_t width = 1280;
    std::uint32_t height = 720;
    bool resizable = true;
    render::Color clear_color{0.035F, 0.045F, 0.065F, 1.0F};
    float exposure = 1.0F;
    bool adapt_exposure = true;
    enum class ReviewProfile { standard, balanced, probes, interleaved, quarter };
    ReviewProfile review_profile = ReviewProfile::standard;
    RenderQualityTier quality_tier = RenderQualityTier::automatic;
    bool review_profile_explicit = false;
    bool size_in_pixels = false;
    bool development_debug_hud = false; // Explicit dev player sessions only; retail remains off.
    SessionAuthority session_authority = SessionAuthority::unknown;
    RenderResolution render_resolution = RenderResolution::native;
    RuntimeAstronomySettings astronomy{};
};

class RuntimeSceneRenderer;

// The windowed player and fixed-input gameplay capture use this same setup.
[[nodiscard]] std::optional<ApplicationConfig::ReviewProfile>
parse_review_profile(std::string_view name) noexcept;
[[nodiscard]] std::string_view review_profile_name(ApplicationConfig::ReviewProfile profile) noexcept;
[[nodiscard]] bool configure_gameplay_renderer(RuntimeSceneRenderer& renderer,
                                               const ApplicationConfig& config,
                                               std::string* diagnostics);

[[nodiscard]] int run_native_game(
    LoadedProject& runtime_project,
    GameModule& module,
    const ApplicationConfig& config = {},
    RuntimeObserver* observer = nullptr
);

} // namespace vice::runtime
