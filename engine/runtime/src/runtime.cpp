#include <vice/runtime/gameplay_clock.hpp>
#include <vice/runtime/gameplay_input.hpp>
#include <vice/runtime/gamepad_input.hpp>
#include <vice/runtime/runtime.hpp>
#include <vice/runtime/planetary_terrain_benchmark.hpp>
#include <vice/presentation/system.hpp>
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
#include <vice/jobs/jobs.hpp>
#include <vice/rigid_body/authored_simulation.hpp>
#include "collision_mesh_index.hpp"
#endif

#include <vice/core/log.hpp>
#include <vice/core/platform.hpp>
#include <vice/core/time.hpp>
#include <vice/platform/services.hpp>
#include <vice/render/telemetry.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/runtime/presentation_proxy_session.hpp>
#include <vice/world/snapshot_file.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <string>
#include <vice/runtime/profile.hpp>
#include <vice/runtime/developer_hud_host.hpp>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <thread>
#include <type_traits>
#include <utility>
#include <variant>

namespace vice::runtime {
namespace {

[[nodiscard]] std::filesystem::path absolute_normalized(
    const std::filesystem::path& path,
    std::string& diagnostics
) {
    if (path.empty()) {
        diagnostics = "Path is empty.";
        return {};
    }

    std::error_code error;
    auto resolved = std::filesystem::absolute(path, error);
    if (error) {
        diagnostics = "Could not resolve path: " + error.message();
        return {};
    }
    diagnostics.clear();
    return resolved.lexically_normal();
}

[[nodiscard]] bool same_window(
    const platform::WindowId event_window,
    const platform::WindowId game_window
) noexcept {
    return event_window == game_window;
}

} // namespace

LaunchPaths staged_launch_paths(
    const std::filesystem::path& executable,
    std::string* const diagnostics
) {
    std::string local_diagnostics;
    const auto resolved_executable = absolute_normalized(executable, local_diagnostics);
    if (resolved_executable.empty()) {
        if (diagnostics != nullptr) *diagnostics = std::move(local_diagnostics);
        return {};
    }

    const auto root = resolved_executable.parent_path();
    if (root.empty()) {
        if (diagnostics != nullptr) *diagnostics = "Could not resolve runtime output directory.";
        return {};
    }

    if (diagnostics != nullptr) diagnostics->clear();
    return LaunchPaths{
        .manifest = root / "vice.runtime.viceproj",
        .cooked_cache_root = root / "content",
    };
}

LaunchPaths explicit_launch_paths(
    const std::filesystem::path& manifest,
    const std::filesystem::path& cooked_cache_root,
    std::string* const diagnostics
) {
    std::string local_diagnostics;
    const auto resolved_manifest = absolute_normalized(manifest, local_diagnostics);
    if (resolved_manifest.empty()) {
        if (diagnostics != nullptr) *diagnostics = std::move(local_diagnostics);
        return {};
    }
    const auto resolved_cache = absolute_normalized(cooked_cache_root, local_diagnostics);
    if (resolved_cache.empty()) {
        if (diagnostics != nullptr) *diagnostics = std::move(local_diagnostics);
        return {};
    }

    if (diagnostics != nullptr) diagnostics->clear();
    return LaunchPaths{
        .manifest = resolved_manifest,
        .cooked_cache_root = resolved_cache,
    };
}

LoadResult load_project(const LaunchPaths& launch) {
    LoadResult result;
    if (launch.manifest.empty()) {
        result.diagnostics = "Runtime project manifest path is empty.";
        return result;
    }
    if (launch.cooked_cache_root.empty()) {
        result.diagnostics = "Runtime cooked-content root is empty.";
        return result;
    }

    const auto loaded_manifest = project::load_manifest(launch.manifest);
    if (!loaded_manifest.manifest.has_value()) {
        result.diagnostics = "Could not open runtime project: " + loaded_manifest.diagnostics;
        return result;
    }

    const auto startup_world = project::resolve_cooked_startup_world(
        launch.cooked_cache_root,
        *loaded_manifest.manifest
    );
    if (startup_world.empty()) {
        result.diagnostics = "Could not resolve the cooked startup World for the runtime project.";
        return result;
    }

    const auto loaded_world = world::load_world_snapshot(startup_world);
    if (!loaded_world.snapshot.has_value()) {
        result.diagnostics =
            "Could not load cooked startup World `" + startup_world.generic_string() + "`: " +
            loaded_world.diagnostics;
        return result;
    }

    auto runtime_world = std::make_unique<world::World>();
    if (!runtime_world->restore(*loaded_world.snapshot)) {
        result.diagnostics =
            "Could not restore cooked startup World `" + startup_world.generic_string() + "`.";
        return result;
    }

    result.project = LoadedProject{
        .manifest = *loaded_manifest.manifest,
        .manifest_path = launch.manifest,
        .cooked_content_root = project::resolve_cooked_root(
            launch.cooked_cache_root,
            *loaded_manifest.manifest
        ),
        .startup_world_path = startup_world,
        .world = std::move(runtime_world),
    };
    return result;
}

world::PersistentId current_developer_vehicle_carrier(const world::World& world,
    const std::optional<module::DeveloperVehicleTelemetry>& packet,bool local_focused) noexcept {
    if(!local_focused||!packet||!valid_developer_vehicle_packet(*packet)||packet->world_ticks!=world.world_clock().ticks)return {};
    const auto to_id=[](module::EntityId id) {world::PersistentId::Bytes bytes{};std::copy(std::begin(id.bytes),std::end(id.bytes),bytes.begin());return world::PersistentId{bytes};};
    const auto a=world.find(to_id(packet->actor));
    const auto carrier=to_id(packet->carrier);
    const auto c=world.find(carrier);
    if(!a||!c||!world.vehicle(*c))return {};
    const auto attachment=world.character_attachment(*a);
    return attachment&&attachment->carrier==carrier?carrier:world::PersistentId{};
}

std::optional<DeveloperVehicleHudSample> read_developer_vehicle_hud(const world::World& world,
    const rigid_body::AuthoredSimulation* physics,const std::optional<module::DeveloperVehicleTelemetry>& packet,bool local_focused) noexcept {
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
    const auto carrier=current_developer_vehicle_carrier(world,packet,local_focused);
    if(carrier.is_nil()||!physics)return {};
    const auto observed=physics->vehicle(carrier);
    if(!observed)return {};
    DeveloperVehicleHudSample sample;
    // Actual post-step readback. The module cannot supply these fields.
    sample.speed_mps=observed->forward_speed;
    sample.throttle=observed->state.throttle;sample.brake=observed->state.brake;sample.steering=observed->state.steering;
    float wheel_sum=0.F;bool wheels_finite=true;
    for(const auto& wheel:observed->wheels){wheels_finite=wheels_finite&&std::isfinite(wheel.longitudinal_force);wheel_sum+=wheel.longitudinal_force;}
    if(wheels_finite&&std::isfinite(wheel_sum))sample.realized_force_n=wheel_sum;
    if(packet->flags&module::developer_vehicle_rpm)sample.modeled_rpm=packet->modeled_rpm;
    if(packet->flags&module::developer_vehicle_gear)sample.modeled_gear=packet->modeled_gear;
    if(packet->flags&module::developer_vehicle_force)sample.requested_force_n=packet->requested_force_n;
    return sample;
#else
    (void)world;(void)physics;(void)packet;(void)local_focused;return {};
#endif
}

GameModuleLifecycle::GameModuleLifecycle(GameModule& module, GameContext context) noexcept
    : module_{&module}, context_{context} { context_.local_first_person_request=nullptr; context_.local_gamepad_update=false; context_.visual_joint_update=false; context_.presentation_proxy_admit=context_.presentation_proxy_update=false; context_.developer_vehicle_hud_update=false; if(context_.developer_vehicle_hud)context_.developer_vehicle_hud->reset(); }

GameModuleLifecycle::~GameModuleLifecycle() {
    stop();
}

bool GameModuleLifecycle::start() {
    if (started_ || stopped_ || module_ == nullptr) return false;
    if (!context_.world.begin_causal_recording()) return false;
    if(module_->wants_visual_joint_offsets())context_.world.clear_visual_rotations();
    context_.presentation_proxy_admit=module_->wants_presentation_proxies()&&context_.presentation_proxy_session;
    const bool accepted=module_->on_start(context_);
    context_.presentation_proxy_admit=false;
    if(!accepted){if(context_.presentation_proxy_session)context_.presentation_proxy_session->clear();return false;}
    started_ = true;
    return true;
}

void GameModuleLifecycle::event(const platform::Event& event) {
    if (!started_ || stopped_ || module_ == nullptr) return;
    if(module_->wants_visual_joint_offsets()||module_->wants_presentation_proxies())if(const auto* focus=std::get_if<platform::WindowFocusChanged>(&event.payload)){
        visual_joint_focused_=focus->focused;
        if(!visual_joint_focused_&&module_->wants_visual_joint_offsets())context_.world.clear_visual_rotations();
    }
    if(context_.developer_vehicle_hud)if(const auto* focus=std::get_if<platform::WindowFocusChanged>(&event.payload);focus&&!focus->focused)context_.developer_vehicle_hud->reset();
    module_->on_event(context_, event);
}

void GameModuleLifecycle::update(const double delta_seconds) {
    local_first_person_request_.reset();
    if(context_.developer_vehicle_hud)context_.developer_vehicle_hud->reset();
    if (!started_ || stopped_ || module_ == nullptr) return;
    context_.developer_vehicle_hud_update=context_.developer_vehicle_hud&&context_.offline_focus&&context_.offline_focus->available()&&std::isfinite(delta_seconds)&&delta_seconds>0;
    context_.local_first_person_request=&local_first_person_request_;
    context_.local_gamepad_update=true;
    if(module_->wants_visual_joint_offsets()){
        context_.world.begin_visual_rotation_epoch();
        context_.visual_joint_update=visual_joint_focused_&&std::isfinite(delta_seconds)&&delta_seconds>0;
    }
    context_.presentation_proxy_update=module_->wants_presentation_proxies()&&context_.presentation_proxy_session&&visual_joint_focused_&&std::isfinite(delta_seconds)&&delta_seconds>0;
    struct EndUpdate {
        GameContext& context;
        ~EndUpdate() { context.local_first_person_request=nullptr; context.local_gamepad_update=false; context.visual_joint_update=false; context.presentation_proxy_update=false; context.developer_vehicle_hud_update=false; }
    } end_update{context_};
    module_->on_update(context_, delta_seconds);
}

std::optional<LocalFirstPersonView> GameModuleLifecycle::resolve_local_view() const noexcept {
    if (!started_ || stopped_ || !module_ || !local_first_person_request_) return std::nullopt;
    return resolve_local_first_person(context_.world,*local_first_person_request_);
}

void GameModuleLifecycle::frame(render::Color& clear_color) {
    if (!started_ || stopped_ || module_ == nullptr) return;
    module_->on_frame(context_, clear_color);
}

void GameModuleLifecycle::stop() {
    if (stopped_) return;
    context_.local_first_person_request=nullptr;
    local_first_person_request_.reset();
    context_.visual_joint_update=false;
    context_.developer_vehicle_hud_update=false;
    if(context_.developer_vehicle_hud)context_.developer_vehicle_hud->reset();
    if(module_&&module_->wants_visual_joint_offsets())context_.world.clear_visual_rotations();
    if (started_ && module_ != nullptr) module_->on_stop(context_);
    context_.presentation_proxy_update=context_.presentation_proxy_admit=false;
    if(context_.presentation_proxy_session)context_.presentation_proxy_session->clear();
    if (context_.offline_focus) context_.offline_focus->request(false, 0);
    stopped_ = true;
}

EventDecision classify_event(
    const platform::Event& event,
    const platform::WindowId game_window
) noexcept {
    EventDecision decision;
    std::visit(
        [&](const auto& payload) {
            using Payload = std::decay_t<decltype(payload)>;
            if constexpr (std::is_same_v<Payload, platform::QuitRequested>) {
                decision.quit = true;
            } else if constexpr (std::is_same_v<Payload, platform::WindowCloseRequested>) {
                decision.quit = same_window(payload.window, game_window);
            } else if constexpr (std::is_same_v<Payload, platform::WindowMetricsChanged>) {
                if (same_window(payload.window, game_window)) decision.resize = payload.metrics;
            } else if constexpr (std::is_same_v<Payload, platform::KeyEvent>) {
                decision.quit = same_window(payload.window, game_window) && payload.pressed &&
                    payload.key == platform::Key::escape;
            }
        },
        event.payload
    );
    return decision;
}

bool requires_authored_physics(const world::World& world) {
    const auto snapshot = world.snapshot();
    return std::any_of(snapshot.entities.begin(), snapshot.entities.end(), [](const auto& entity) {
        return entity.rigid_box || entity.character ||
            std::any_of(entity.resource_references.begin(), entity.resource_references.end(), [](const auto& ref) {
                return ref.role == world::ResourceRole::static_collision_mesh;
            });
    });
}

bool reset_project_physics(world::World& world, const std::filesystem::path& cooked_content_root,
                           jobs::Scheduler& jobs, rigid_body::AuthoredSimulation& physics,
                           std::string& diagnostics) {
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
    detail::CollisionMeshIndex catalog;
    bool has_catalog = false;
    const auto load_mesh = [&](const world::ResourceId id) -> std::optional<rigid_body::TriangleMeshShapeDesc> {
        if (!has_catalog) {
            has_catalog = catalog.load(cooked_content_root);
            if (!has_catalog) return std::nullopt;
        }
        return catalog.load_shape(id);
    };
    const bool ok = physics.reset(world, jobs, &diagnostics, load_mesh);
    if (!ok && !catalog.diagnostics().empty()) diagnostics += " " + catalog.diagnostics();
    return ok;
#else
    (void)world;
    (void)cooked_content_root;
    (void)jobs;
    (void)physics;
    diagnostics = "This Runtime was built without the optional authored Rigid3D capability.";
    return false;
#endif
}
std::optional<ApplicationConfig::ReviewProfile> parse_review_profile(std::string_view name) noexcept {
    using Profile = ApplicationConfig::ReviewProfile;
    if (name == "standard") return Profile::standard;
    if (name == "quarter") return Profile::quarter;
    if (name == "interleaved") return Profile::interleaved;
    if (name == "balanced") return Profile::balanced;
    if (name == "probes") return Profile::probes;
    return std::nullopt;
}

std::string_view review_profile_name(ApplicationConfig::ReviewProfile profile) noexcept {
    using Profile = ApplicationConfig::ReviewProfile;
    switch (profile) {
    case Profile::standard: return "standard";
    case Profile::quarter: return "quarter";
    case Profile::interleaved: return "interleaved";
    case Profile::balanced: return "balanced";
    case Profile::probes: return "probes";
    }
    return "unknown";
}

bool configure_gameplay_renderer(RuntimeSceneRenderer& renderer, const ApplicationConfig& config,
                                 std::string* diagnostics) {
    using Profile = ApplicationConfig::ReviewProfile;
    // The dense preset raises caps only. Allocation follows the resident scene.
    // Use the same limits for native gameplay and reference capture.
    if (const char* mode = std::getenv("VICE_GAMEPLAY_RESIDENCY"); mode && std::string_view{mode} == "dense") {
        constexpr std::uint64_t mib = 1024ULL * 1024ULL;
        if (!renderer.set_resource_budgets(
                {.geometry_bytes = 1024ULL * mib, .texture_bytes = 3072ULL * mib}, diagnostics)) {
            return false;
        }
    }
    if (!renderer.set_astronomy_settings(config.astronomy, diagnostics)) return false;
    renderer.set_adaptive_exposure(config.adapt_exposure);
    if (!renderer.set_exposure(config.exposure, diagnostics)) return false;

    const auto capabilities = renderer.device_capabilities();
    const bool allow_software_ray_tracing = experimental_software_ray_tracing_enabled();
    const bool ray_tracing_permitted = capabilities.hardware_ray_tracing ||
        (allow_software_ray_tracing && capabilities.ray_tracing);

    if (config.review_profile == Profile::balanced || config.review_profile == Profile::probes) {
        const bool ray_indirect =
            config.review_profile == Profile::balanced && ray_tracing_permitted;
        return renderer.set_gameplay_review_profile(ray_indirect, diagnostics);
    }

    const bool alternating = config.review_profile == Profile::interleaved;
    const bool quarter = config.review_profile == Profile::quarter;
    if (config.review_profile_explicit && (alternating || quarter ||
            config.review_profile == Profile::standard)) {
        // Explicit full-fidelity review profiles must not silently select
        // software ray tracing on devices without hardware acceleration.
        if (!ray_tracing_permitted) {
            return apply_render_quality_tier(renderer, RenderQualityTier::medium, diagnostics);
        }
        renderer.set_directional_shadow_mode(RuntimeDirectionalShadowMode::automatic);
        renderer.set_render_diagnostics(RuntimeRenderDiagnostics{
            .interleaved_occlusion = alternating, .quarter_occlusion = quarter});
        auto gi = renderer.ray_diffuse_gi_settings();
        gi.enabled = true;
        gi.interleaved_sampling = alternating;
        gi.quarter_sampling = quarter;
        return renderer.set_ray_diffuse_gi_settings(gi, diagnostics);
    }

    const auto tier = resolve_render_quality_tier(
        config.quality_tier,
        capabilities,
        allow_software_ray_tracing
    );
    return apply_render_quality_tier(renderer, tier, diagnostics);
}

int run_native_game(
    LoadedProject& runtime_project,
    GameModule& module,
    const ApplicationConfig& config,
    RuntimeObserver* const observer
) {
    using core::LogLevel;
    using core::log;

    if (runtime_project.world == nullptr) {
        log(LogLevel::error, "VICE Runtime has no authoritative World.");
        return 1;
    }
    const bool has_authored_bodies = requires_authored_physics(*runtime_project.world);
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
    std::unique_ptr<jobs::Scheduler> physics_jobs;
    std::unique_ptr<rigid_body::AuthoredSimulation> physics;
    if (has_authored_bodies) {
        physics_jobs = std::make_unique<jobs::Scheduler>();
        physics = std::make_unique<rigid_body::AuthoredSimulation>();
        std::string physics_diagnostics;
        if (!reset_project_physics(*runtime_project.world, runtime_project.cooked_content_root,
                                   *physics_jobs, *physics, physics_diagnostics)) {
            log(LogLevel::error, "Could not initialize authored physics: " + physics_diagnostics);
            return 1;
        }
    }
#else
    if (has_authored_bodies) {
        log(LogLevel::error, "This Runtime was built without the optional authored Rigid3D capability.");
        return 1;
    }
#endif
    if (core::current_platform() == core::Platform::Unsupported) {
        log(LogLevel::fatal, "This platform is not a VICE runtime target.");
        return 1;
    }

    auto platform_services = platform::PlatformServices::create();
    if (!platform_services) {
        log(LogLevel::error, "VICE Runtime could not initialize platform services.");
        return 1;
    }

    platform::WindowDesc window_desc;
    window_desc.title = runtime_project.manifest.game_name;
    window_desc.size_in_pixels = config.size_in_pixels;
    window_desc.width = config.width;
    window_desc.height = config.height;
    window_desc.resizable = config.resizable;
    auto window = platform_services->create_window(window_desc);
    if (!window) {
        log(LogLevel::error, "VICE Runtime could not create the game window.");
        return 1;
    }

    auto base_render_device = render::Device::create();
    if (!base_render_device) {
        log(LogLevel::error, "VICE Runtime could not create a render device.");
        return 1;
    }
    auto render_device = render::instrument_device(std::move(base_render_device));
    if (!render_device || !render_device->valid()) {
        log(LogLevel::error, "VICE Runtime could not instrument the render device.");
        return 1;
    }
    auto swapchain = render_device->create_swapchain(*window);
    if (!swapchain) {
        log(LogLevel::error, "VICE Runtime could not create the game swapchain.");
        return 1;
    }

    // This player alone opts in: the terminal gameplay tone-map writes
    // piecewise sRGB into BGRA8 UNORM. Other window clients (Lab/editor)
    // retain their native default until they choose their own contract.
    const auto refresh_sdr_tag = [&] {
        return swapchain->color_format() == render::TextureFormat::bgra8_unorm &&
            swapchain->tag_sdr_srgb_presentation();
    };
    bool tagged_sdr = refresh_sdr_tag();
    const auto report_sdr_tag = [&] {
        if (tagged_sdr) log(LogLevel::info, "Presentation color: explicitly tagged SDR sRGB (BGRA8 UNORM).");
        else log(LogLevel::warning, "Presentation color: explicit SDR sRGB tag unavailable; retaining platform presentation.");
    };
    report_sdr_tag();

    RuntimeSceneRenderer scene_renderer;
    PlanetaryTerrainBenchmarkScene planetary_terrain_benchmark;
    std::string scene_diagnostics;
    if (!scene_renderer.initialize(
            *render_device,
            swapchain->color_format(),
            runtime_project.cooked_content_root,
            &scene_diagnostics
        )) {
        log(LogLevel::error, "VICE Runtime could not initialize the scene: " + scene_diagnostics);
        return 1;
    }
    auto renderer_config = config;
    if (runtime_project.manifest.astronomy) {
        renderer_config.astronomy = RuntimeAstronomySettings{
            .epoch_unix_seconds = runtime_project.manifest.astronomy->epoch_unix_seconds,
            .observer_latitude_degrees = runtime_project.manifest.astronomy->observer_latitude_degrees,
            .observer_longitude_degrees = runtime_project.manifest.astronomy->observer_longitude_degrees,
            .planetary_radius_m = runtime_project.manifest.astronomy->planetary_radius_m,
            .atmospheric_scale_height_m = runtime_project.manifest.astronomy->atmospheric_scale_height_m,
            .rotation_period_seconds = runtime_project.manifest.astronomy->rotation_period_seconds,
            .axial_tilt_degrees = runtime_project.manifest.astronomy->axial_tilt_degrees,
            .prime_meridian_degrees_at_j2000 = runtime_project.manifest.astronomy->prime_meridian_degrees_at_j2000,
        };
    }
    if (!configure_gameplay_renderer(scene_renderer, renderer_config, &scene_diagnostics)) {
        log(LogLevel::error, "VICE Runtime could not configure gameplay rendering: " + scene_diagnostics);
        return 1;
    }
    if (is_planetary_terrain_benchmark_project(runtime_project.manifest) &&
        !planetary_terrain_benchmark.initialize(*render_device, scene_renderer, &scene_diagnostics)) {
        log(LogLevel::error, "VICE Runtime could not initialize the planetary terrain benchmark: " + scene_diagnostics);
        return 1;
    }
    log(LogLevel::info, "Presentation profile: " + std::string{review_profile_name(config.review_profile)});
    if (!config.review_profile_explicit) {
        log(
            LogLevel::info,
            "Quality tier: " + std::string{render_quality_tier_name(
                resolve_render_quality_tier(
                    config.quality_tier,
                    scene_renderer.device_capabilities(),
                    experimental_software_ray_tracing_enabled()
                )
            )}
        );
    }

    log(
        LogLevel::info,
        "Game: " + runtime_project.manifest.game_name +
            " | Target: " + runtime_project.manifest.game_target
    );
    log(LogLevel::info, "Render backend: " + std::string{render::backend_name(render_device->backend())});
    log(LogLevel::info, "Startup World: " + runtime_project.startup_world_path.generic_string());
    log(
        LogLevel::info,
        "World: " + std::to_string(runtime_project.world->entity_count()) + " entities, " +
            std::to_string(runtime_project.world->resource_count()) + " resources"
    );

    presentation::System presentation_service;
    std::string presentation_diagnostics;
    if(!presentation_service.reset(*runtime_project.world,runtime_project.cooked_content_root,&presentation_diagnostics)) {
        log(LogLevel::error,"Could not initialize presentation: "+presentation_diagnostics);return 1;
    }
    bool audio_start_attempted=false;
    OfflineFocus ui_focus{config.session_authority};
    // No hardware is opened by old modules or noninteractive capture/simulation hosts.
    auto gamepad=module.wants_local_gamepad() ? platform::GamepadDevice::create() : nullptr;
    GamepadInput gamepad_input;
    module::GamepadSnapshot gamepad_snapshot;
    if (gamepad) {
        gamepad_input.set_focus(window->focused());
        gamepad_snapshot=gamepad_input.held_only();
    }
    PresentationProxySession presentation_proxies{scene_renderer.presentation_proxy_mesh_catalogue(),&presentation_service};
    if(module.wants_presentation_proxies()&&config.session_authority==SessionAuthority::offline_local&&
       !presentation_proxies.capture_authored_pool(*runtime_project.world)){
        log(LogLevel::error,"Authored cosmetic presentation pool unavailable.");return 1;
    }
    const bool hud=developer_hud_enabled(config.development_debug_hud,std::getenv("VICE_RUNTIME_HUD"));
    const RuntimeAstronomySettings effective_astronomy = runtime_project.manifest.astronomy
        ? RuntimeAstronomySettings{
              .epoch_unix_seconds = runtime_project.manifest.astronomy->epoch_unix_seconds,
              .observer_latitude_degrees = runtime_project.manifest.astronomy->observer_latitude_degrees,
              .observer_longitude_degrees = runtime_project.manifest.astronomy->observer_longitude_degrees,
              .planetary_radius_m = runtime_project.manifest.astronomy->planetary_radius_m,
              .atmospheric_scale_height_m = runtime_project.manifest.astronomy->atmospheric_scale_height_m,
              .rotation_period_seconds = runtime_project.manifest.astronomy->rotation_period_seconds,
              .axial_tilt_degrees = runtime_project.manifest.astronomy->axial_tilt_degrees,
              .prime_meridian_degrees_at_j2000 = runtime_project.manifest.astronomy->prime_meridian_degrees_at_j2000,
          }
        : config.astronomy;
    RuntimeEnvironmentDebugController environment_debug{effective_astronomy};
    if constexpr (runtime_environment_debug_compiled) {
        if (hud) {
            std::string env_debug_diag;
            if (!environment_debug.load_from_environment(effective_astronomy, &env_debug_diag) &&
                !env_debug_diag.empty()) {
                log(LogLevel::warning, "VICE Runtime environment debug env ignored: " + env_debug_diag);
            }
            scene_renderer.set_environment_debug(&environment_debug);
        }
    }
    std::optional<module::DeveloperVehicleTelemetry> developer_vehicle_packet;
    GameContext context{
        .project = runtime_project.manifest,
        .world = *runtime_project.world,
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
        .physics = physics.get(),
#endif
        .presentation = &presentation_service,
        .offline_focus = &ui_focus,
        .local_gamepad = gamepad ? &gamepad_snapshot : nullptr,
        .presentation_proxy_session = module.wants_presentation_proxies()&&config.session_authority==SessionAuthority::offline_local?&presentation_proxies:nullptr,
        .developer_vehicle_hud = hud&&config.session_authority==SessionAuthority::offline_local?&developer_vehicle_packet:nullptr,
    };
    GameModuleLifecycle lifecycle{module, context};
    if (!lifecycle.start()) {
        log(LogLevel::error, "VICE Runtime game module rejected startup.");
        return 1;
    }

    bool running = true;
    auto metrics = window->metrics();
    auto selected_render_resolution = config.render_resolution;
    bool drawable = metrics.drawable_width > 0U && metrics.drawable_height > 0U;
    if (drawable && !scene_renderer.resize(
            runtime_render_extent(metrics, selected_render_resolution), &scene_diagnostics)) {
        log(LogLevel::error, "VICE Runtime could not size the scene: " + scene_diagnostics);
        return 1;
    }

    std::uint64_t frame_index = 0U;
    double last_frame_seconds = 0.0;
    double last_update_seconds = 0.0;
    double last_render_seconds = 0.0;
    const auto observe = [&](
        const RuntimeExecutionState execution_state,
        const double frame_seconds,
        const double update_seconds,
        const double render_seconds
    ) {
        if (observer == nullptr) return;
        observer->on_runtime_observation(RuntimeFrameObservation{
            .execution_state = execution_state,
            .frame_index = frame_index,
            .frame_seconds = frame_seconds,
            .update_seconds = update_seconds,
            .render_seconds = render_seconds,
            .backend = render_device->backend(),
            .device_capabilities = render_device->capabilities(),
            .device_stats = render_device->stats(),
            .metrics = metrics,
            .scene_renderer = &scene_renderer,
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
            .physics = physics.get(),
#endif
            .presentation = &presentation_service,
            .environment_debug = (runtime_environment_debug_compiled && hud) ? &environment_debug : nullptr,
        });
    };
    observe(RuntimeExecutionState::starting, 0.0, 0.0, 0.0);

    DeveloperHudState developer_hud{hud};
    DeveloperHudSnapshot hud_snapshot{};
    bool hud_redraw=true;
    std::string hud_resolution_status;
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
    world::PersistentId hud_carrier;
    const auto packet_carrier=[&] {
        return current_developer_vehicle_carrier(*runtime_project.world,developer_vehicle_packet,hud&&window->focused()&&ui_focus.available());
    };
#endif
    const auto refresh_hud=[&] {
        if(!hud)return;
        hud_snapshot.profile=review_profile_name(config.review_profile);
        hud_snapshot.presentation=metrics;
        hud_snapshot.scene=runtime_render_extent(metrics,selected_render_resolution);
        if (drawable) {
            if (const auto* actual = scene_renderer.raw_scene_color()) {
                hud_snapshot.scene.drawable_width = actual->width();
                hud_snapshot.scene.drawable_height = actual->height();
            }
        }
        hud_snapshot.resolution=selected_render_resolution;
        hud_snapshot.status=hud_resolution_status;
        const auto resident=platform_services->process_resident_memory_bytes();
        hud_snapshot.process_resident_bytes=resident?std::optional{resident}:std::nullopt;
        hud_snapshot.vehicle.reset();
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
        hud_snapshot.vehicle=read_developer_vehicle_hud(*runtime_project.world,physics.get(),developer_vehicle_packet,hud&&window->focused()&&ui_focus.available());
        hud_carrier=packet_carrier();
#endif
        if constexpr (runtime_environment_debug_compiled) {
            const auto wx_source = scene_renderer.last_weather_source();
            hud_snapshot.environment = environment_debug.evaluate(
                effective_astronomy,
                runtime_project.world->world_clock().ticks,
                scene_renderer.weather_state(),
                0.0F,
                scene_renderer.weather_sim_settings(),
                wx_source,
                wx_source == RuntimeWeatherSource::simulation
            ).snapshot;
        }
                window->set_debug_overlay(developer_hud_label(hud_snapshot,developer_hud.menu_open()));
        hud_redraw=false;
    };
    refresh_hud();
    RuntimeProfileHistory history;
    std::ofstream trace;
    if (const char* path = std::getenv("VICE_RUNTIME_TRACE"); path && *path) {
        trace.open(path, std::ios::out | std::ios::noreplace);
        if (!trace) log(LogLevel::error, "Cannot create a new runtime trace file.");
        else trace << "frame,profile,width,height,wall_ms,sim_ms,update_ms,render_wall_ms,gpu_ms,device_bytes,fixed_ticks,discarded_ms,clock_ms,render_width,render_height,resolution\n";
    }
    double hud_elapsed = 0;
    auto previous_end = core::monotonic_now();
    bool continuous = false;
    core::FrameClock clock;
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
    GameplayClock gameplay_clock;
    GameplayInput gameplay_input;
    const auto deliver = [&](const platform::Event& input) { lifecycle.event(input); };
#endif
    int exit_code = 0;

    while (running) {
        platform::Event event{platform::QuitRequested{}};
        while (platform_services->poll_event(event)) {
            const auto developer_action=developer_hud.handle(event,window->id());
            hud_redraw=hud_redraw||developer_action.redraw;
            if (developer_action.resolution) {
                const auto requested = *developer_action.resolution;
                if (requested != selected_render_resolution) {
                    const auto previous_scene = runtime_render_extent(metrics, selected_render_resolution);
                    const auto next_scene = runtime_render_extent(metrics, requested);
                    const bool scene_changes = previous_scene.drawable_width != next_scene.drawable_width ||
                        previous_scene.drawable_height != next_scene.drawable_height;
                    if (!drawable || !scene_changes) {
                        // No GPU work or swapchain reallocation for the same pixel extent.
                        selected_render_resolution = requested;
                        hud_resolution_status.clear();
                    } else {
                        continuous = false;
                        history.clear();
                        hud_elapsed = 0.0;
                        if (!render_device->wait_idle()) {
                            log(LogLevel::error, "VICE Runtime could not synchronize before changing scene resolution.");
                            running = false;
                            exit_code = 1;
                            break;
                        }
                        if (scene_renderer.resize(next_scene, &scene_diagnostics)) {
                            selected_render_resolution = requested;
                            hud_resolution_status.clear();
                        } else {
                            // Allocation can fail on a large native preset. Do not
                            // publish a selection that wasn't applied; reset and
                            // recreate the previous scene to restore all constants
                            // and temporal resources if possible.
                            const auto failed = scene_diagnostics;
                            if (!scene_renderer.resize(platform::WindowMetrics{}, &scene_diagnostics) ||
                                !scene_renderer.resize(previous_scene, &scene_diagnostics)) {
                                log(LogLevel::error, "VICE Runtime could not restore the previous scene resolution: " +
                                    scene_diagnostics);
                                running = false;
                                exit_code = 1;
                                break;
                            }
                            hud_resolution_status = "Could not select " +
                                std::string{render_resolution_name(requested)} + "; kept " +
                                std::string{render_resolution_name(selected_render_resolution)};
                            log(LogLevel::error, hud_resolution_status + ": " + failed);
                        }
                    }
                } else {
                    hud_resolution_status.clear();
                }
                hud_redraw = true;
            }
            if constexpr (runtime_environment_debug_compiled) {
                if (developer_action.env_hotkey) {
                    switch (*developer_action.env_hotkey) {
                    case DeveloperEnvHotkey::toggle_pause: environment_debug.toggle_paused(); break;
                    case DeveloperEnvHotkey::cycle_time_scale: environment_debug.cycle_time_scale_preset(); break;
                    case DeveloperEnvHotkey::step_back: (void)environment_debug.step_seconds(-3600.0); break;
                    case DeveloperEnvHotkey::step_forward: (void)environment_debug.step_seconds(3600.0); break;
                    case DeveloperEnvHotkey::step_back_fine: (void)environment_debug.step_seconds(-900.0); break;
                    case DeveloperEnvHotkey::step_forward_fine: (void)environment_debug.step_seconds(900.0); break;
                    case DeveloperEnvHotkey::cycle_weather: environment_debug.cycle_weather_preset(); break;
                    case DeveloperEnvHotkey::toggle_weather_cycle: environment_debug.toggle_weather_cycle(); break;
                    case DeveloperEnvHotkey::step_moon_phase: environment_debug.step_moon_phase_preset(); break;
                    case DeveloperEnvHotkey::reset_env: environment_debug.reset(effective_astronomy); break;
                    }
                    hud_redraw = true;
                }
            }
            if(developer_action.consumed)continue;
            const auto decision = classify_event(event, window->id());
            if (const auto* focus = std::get_if<platform::WindowFocusChanged>(&event.payload);
                focus && same_window(focus->window, window->id())) {
                ui_focus.window_focused(focus->focused);
                if (gamepad) {
                    gamepad_input.set_focus(focus->focused);
                    gamepad_snapshot=gamepad_input.held_only();
                }
            }
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
            if (physics) {
                gameplay_input.push(event);
                if (decision.quit) gameplay_input.deliver_through(core::TimePoint::max(), deliver);
            } else
#endif
            {
                lifecycle.event(event);
            }
            if (decision.quit) running = false;
            if (decision.resize.has_value()) {
                continuous = false;
                history.clear();
                hud_elapsed = 0.0;
                metrics = *decision.resize;
                drawable = metrics.drawable_width > 0U && metrics.drawable_height > 0U;
                if (drawable && (!render_device->wait_idle() || !swapchain->resize(metrics) ||
                    !scene_renderer.resize(runtime_render_extent(metrics, selected_render_resolution),
                        &scene_diagnostics))) {
                    log(
                        LogLevel::error,
                        scene_diagnostics.empty()
                            ? "VICE Runtime could not resize the game scene."
                            : "VICE Runtime could not resize the game scene: " + scene_diagnostics
                    );
                    running = false;
                    exit_code = 1;
                }
                if (drawable && running) {
                    // A real native resize/back-buffer recreation can occur
                    // on a different display. Scene-only resolution toggles
                    // do not touch the swapchain or its color contract.
                    const bool refreshed = refresh_sdr_tag();
                    if (refreshed != tagged_sdr) {
                        tagged_sdr = refreshed;
                        report_sdr_tag();
                    }
                }
            }
        }
        if (!running) break;
        if(hud&&drawable&&(hud_redraw||metrics!=hud_snapshot.presentation)) {
            if(!continuous){hud_snapshot.fps.reset();hud_snapshot.frame_ms.reset();hud_snapshot.p95_ms.reset();hud_snapshot.update_ms.reset();hud_snapshot.render_wall_ms.reset();hud_snapshot.gpu_completed_ms.reset();hud_snapshot.device_allocated_bytes.reset();}
            refresh_hud();
        }

        platform::RawGamepad pad;
        if (gamepad) {
            gamepad_input.set_focus(window->focused());
            if (gamepad_input.focused()) {
                pad=gamepad->sample();
                // Never publish a sample captured across a focus transition.
                gamepad_input.set_focus(window->focused());
            }
            gamepad_snapshot=gamepad_input.held_only();
        }
        const auto poll_time = core::monotonic_now();
        if (gamepad && gamepad_input.focused()) {
            (void)gamepad_input.push(poll_time,pad);
            gamepad_snapshot=gamepad_input.held_only();
        }
        clock.tick(poll_time);
        const double delta_seconds = std::min(clock.delta_seconds(), 0.25);
        if constexpr (runtime_environment_debug_compiled) {
            if (hud && environment_debug.active()) {
                environment_debug.advance(delta_seconds);
            }
        }
        last_frame_seconds = clock.delta_seconds();

        const auto update_begin = std::chrono::steady_clock::now();
        unsigned ticks = 1;
        double step_seconds = delta_seconds;
        bool fixed = false;
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
        if (physics) {
            fixed = true;
            ticks = gameplay_clock.consume(std::chrono::duration_cast<std::chrono::nanoseconds>(clock.delta()));
            step_seconds = GameplayClock::seconds_per_tick;
        }
#endif
        // Match the gameplay capture order. A slow render must never advance
        // animation and vehicle controls farther than the physics simulation.
        unsigned simulated_ticks = 0;
        double simulated_seconds = 0;
        for (unsigned tick = 0; tick < ticks; ++tick) {
            auto input_boundary=poll_time;
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
            if (fixed) {
                const auto age = gameplay_clock.tick_age(ticks - tick - 1U);
                input_boundary = poll_time - std::chrono::duration_cast<core::TimeDuration>(age);
                gameplay_input.deliver_through(input_boundary, deliver);
            }
#endif
            if (gamepad) {
                gamepad_input.deliver_through(input_boundary);
                gamepad_snapshot=gamepad_input.held_only();
            }
            // Deliver input at every wall tick, even when the solver is slowed.
            // The mixer is also wall-clocked so the radio remains uninterrupted.
            if (fixed && !ui_focus.consume_fixed_wall_tick()) {
                if (!presentation_service.advance_timed(0., step_seconds, &presentation_diagnostics)) {
                    log(LogLevel::error, "Presentation update failed: " + presentation_diagnostics);
                    exit_code = 1;
                    break;
                }
                continue;
            }
            const double game_step = !fixed && ui_focus.active() ? step_seconds * 0.25 : step_seconds;
            ++simulated_ticks;
            simulated_seconds += game_step;
            if (!runtime_project.world->advance_world_clock(game_step)) {
                log(LogLevel::error, "World clock advance failed.");
                exit_code = 1;
                break;
            }
            if (gamepad) gamepad_snapshot=gamepad_input.take_for_update();
            lifecycle.update(game_step);
            if (gamepad) gamepad_snapshot=gamepad_input.held_only();
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
            if (physics) {
                std::string physics_diagnostics;
                if (!physics->step(&physics_diagnostics)) {
                    log(LogLevel::error, "Authored physics update failed: " + physics_diagnostics);
                    exit_code = 1;
                    break;
                }
            }
#endif
            if (!presentation_service.advance_timed(game_step, step_seconds, &presentation_diagnostics)) {
                log(LogLevel::error, "Presentation update failed: " + presentation_diagnostics);
                exit_code = 1;
                break;
            }
        }
        if (exit_code != 0) break;
        // Never wait for the half-second performance refresh after a carrier
        // swap, detach, stale publication or focus loss.
#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
        if(hud&&drawable&&packet_carrier()!=hud_carrier)refresh_hud();
#endif
        render::Color clear_color = config.clear_color;
        lifecycle.frame(clear_color);
        scene_renderer.set_background_blur_pixels(ui_focus.blur_pixels());
        const auto render_begin = std::chrono::steady_clock::now();
        last_update_seconds = std::chrono::duration<double>(render_begin - update_begin).count();

        const bool instrument = hud || trace.is_open();
        const double gpu_start = instrument ? render_device->submitted_gpu_seconds() : 0;
        const auto render_frame=[&] {
            if (planetary_terrain_benchmark.active() &&
                !planetary_terrain_benchmark.update(*runtime_project.world, metrics.drawable_height, &scene_diagnostics)) {
                return false;
            }
            const auto view=lifecycle.resolve_local_view();
            const ScopedLocalFirstPerson presented(*runtime_project.world,view);
            const ScopedPresentationProxySession cosmetics(*runtime_project.world,context.presentation_proxy_session);
            return scene_renderer.render(*runtime_project.world,*swapchain,metrics,
                selected_render_resolution,clear_color,&scene_diagnostics);
        };
        if (drawable && !render_frame()) {
            log(LogLevel::error, "VICE Runtime could not render the game frame: " + scene_diagnostics);
            running = false;
            exit_code = 1;
        }
        if(drawable&&running&&!audio_start_attempted){
            audio_start_attempted=true;
            if (presentation_service.enabled()) {
                const auto* setting = std::getenv("VICE_GAMEPLAY_AUDIO_SYNC");
                const bool sync = fixed && setting && setting[0] == '1' && setting[1] == '\0';
                const bool started = presentation_service.start_audio(sync);
                align_playback_clock(clock, sync, started, core::monotonic_now());
                if (!started) log(LogLevel::info,"Native audio output is inactive; World presentation continues.");
            }
        }
        const auto render_end = std::chrono::steady_clock::now();
        last_render_seconds = std::chrono::duration<double>(render_end - render_begin).count();

        ++frame_index;
        if (instrument && drawable && running) {
            const auto end = core::monotonic_now();
            const double interval = std::chrono::duration<double>(end - previous_end).count();
            previous_end = end;
            const double gpu_ms = 1000 * (render_device->submitted_gpu_seconds() - gpu_start);
            const auto bytes = render_device->allocated_memory_bytes();
            const auto profile = review_profile_name(config.review_profile);
            // Completion-to-completion intervals include event handling, sleep and stalls.
            // The first frame after startup or resize has no comparable predecessor.
            if (continuous) {
                history.push({frame_index, interval, last_update_seconds, last_render_seconds});
                hud_elapsed += interval;
                if (trace.is_open()) {
                    trace << frame_index << ',' << profile << ',' << metrics.drawable_width << ','
                          << metrics.drawable_height << ',' << interval * 1000 << ',' << simulated_seconds * 1000
                          << ',' << last_update_seconds * 1000 << ',' << last_render_seconds * 1000
                          << ',' << gpu_ms << ',' << bytes << ',' << (fixed ? simulated_ticks : 0)
                          << ',' << (last_frame_seconds - delta_seconds) * 1000
                          << ',' << last_frame_seconds * 1000;
                    const auto* rendered = scene_renderer.raw_scene_color();
                    trace << ',' << (rendered ? rendered->width() : 0U)
                          << ',' << (rendered ? rendered->height() : 0U)
                          << ',' << render_resolution_name(selected_render_resolution) << '\n';
                }
                if (hud_elapsed >= 0.5) {
                    hud_elapsed = 0;
                    if (trace.is_open()) trace.flush();
                    if (hud) {
                        const auto cadence = measure_cadence(history.snapshot());
                        hud_snapshot.fps=cadence.frames_per_second;
                        hud_snapshot.frame_ms=interval*1000;
                        hud_snapshot.p95_ms=cadence.p95_seconds*1000;
                        hud_snapshot.update_ms=last_update_seconds*1000;
                        hud_snapshot.render_wall_ms=last_render_seconds*1000;
                        hud_snapshot.gpu_completed_ms=gpu_ms>0?std::optional{gpu_ms}:std::nullopt;
                        hud_snapshot.device_allocated_bytes=bytes?std::optional{bytes}:std::nullopt;
                        refresh_hud();
                    }
                }
            }
        }
        continuous = drawable && running;
        observe(
            RuntimeExecutionState::running,
            last_frame_seconds,
            last_update_seconds,
            last_render_seconds
        );
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }

    observe(
        RuntimeExecutionState::stopping,
        last_frame_seconds,
        last_update_seconds,
        last_render_seconds
    );
    (void)render_device->wait_idle();
    planetary_terrain_benchmark.shutdown();
    lifecycle.stop();
    return exit_code;
}

} // namespace vice::runtime
