#include <cstdlib>
#include <vice/runtime/dade.hpp>
#include <vice/runtime/debug.hpp>
#include <vice/runtime/checkpoint.hpp>
#include <vice/runtime/debug_session.hpp>
#include <vice/runtime/environment_debug.hpp>
#include <vice/runtime/dev_session.hpp>
#include <vice/runtime/module_loader.hpp>
#include <vice/runtime/package_metadata.hpp>
#include <vice/runtime/profile.hpp>
#include <vice/runtime/runtime.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/runtime/status.hpp>

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace {

class DefaultGameModule final : public vice::runtime::GameModule {};

class DevelopmentStatusObserver final : public vice::runtime::RuntimeObserver {
public:
    DevelopmentStatusObserver(
        vice::runtime::LoadedProject& project,
        vice::runtime::RuntimeDevSession session
    )
        : project_{&project}, session_{std::move(session)} {
        const auto latest = vice::runtime::read_latest_runtime_dev_snapshot(session_);
        if (latest) generation_ = latest.generation;
    }

    void on_runtime_observation(
        const vice::runtime::RuntimeFrameObservation& observation
    ) noexcept override {
        try {
            publish_observation(observation);
        } catch (...) {
            if (!publication_error_reported_) {
                std::cerr << "VICE Runtime development snapshot publication failed unexpectedly.\n";
                publication_error_reported_ = true;
            }
        }
    }

private:
    static constexpr double publish_interval_seconds = 0.10;

    void service_debug_request(const vice::rigid_body::AuthoredSimulation *physics,
                               const vice::presentation::System *presentation,
                               const vice::runtime::RuntimeSceneRenderer *renderer,
                               vice::runtime::RuntimeEnvironmentDebugController *environment_debug) {
        const auto request = vice::runtime::read_runtime_debug_request(session_);
        if (!request || request.request_id == last_debug_request_id_) return;

        std::string diagnostics;
        std::string payload;
        if (request.kind == vice::runtime::RuntimeDebugRequestKind::world_checkpoint) {
            payload = vice::runtime::publish_runtime_world_checkpoint(
                session_, project_->world->snapshot(), &diagnostics);
            if (!diagnostics.empty()) std::cerr << "VICE checkpoint: " << diagnostics << '\n';
        } else if (request.kind == vice::runtime::RuntimeDebugRequestKind::environment_debug) {
            if (environment_debug == nullptr) {
                payload = "{\"ok\":false,\"error\":\"Environment debug controller is unavailable in this runtime session.\"}";
            } else {
                vice::runtime::RuntimeAstronomySettings base_astro{};
                if (project_->manifest.astronomy) {
                    base_astro.epoch_unix_seconds = project_->manifest.astronomy->epoch_unix_seconds;
                    base_astro.observer_latitude_degrees = project_->manifest.astronomy->observer_latitude_degrees;
                    base_astro.observer_longitude_degrees = project_->manifest.astronomy->observer_longitude_degrees;
                    base_astro.planetary_radius_m = project_->manifest.astronomy->planetary_radius_m;
                    base_astro.atmospheric_scale_height_m = project_->manifest.astronomy->atmospheric_scale_height_m;
                    base_astro.rotation_period_seconds = project_->manifest.astronomy->rotation_period_seconds;
                    base_astro.axial_tilt_degrees = project_->manifest.astronomy->axial_tilt_degrees;
                    base_astro.prime_meridian_degrees_at_j2000 = project_->manifest.astronomy->prime_meridian_degrees_at_j2000;
                }
                std::string env_diag;
                const bool applied = environment_debug->apply_command_json(
                    request.environment_payload, base_astro, &env_diag
                );
                const auto eval = environment_debug->evaluate(
                    base_astro,
                    project_->world->world_clock().ticks,
                    renderer != nullptr ? renderer->weather_state()
                                        : vice::runtime::runtime_weather_preset(vice::runtime::RuntimeWeatherPreset::partly_cloudy)
                );
                const auto snap_json = vice::runtime::serialize_environment_debug_snapshot_json(eval.snapshot);
                if (applied) {
                    payload = "{\"ok\":true,\"state\":" + snap_json + "}";
                } else {
                    payload = "{\"ok\":false,\"error\":\"" + env_diag + "\",\"state\":" + snap_json + "}";
                }
            }
        } else {
            const auto snapshot = vice::runtime::sample_runtime_debug_entity(
                *project_->world, request.entity_id, physics, presentation, renderer);
            payload = vice::runtime::serialize_runtime_debug_entity_snapshot(snapshot, session_.id);
        }
        if (vice::runtime::publish_runtime_debug_response(
                session_,
                request.request_id,
                payload,
                &diagnostics
            )) {
            last_debug_request_id_ = request.request_id;
            debug_error_reported_ = false;
            return;
        }

        if (!debug_error_reported_) {
            std::cerr << "VICE Runtime debug response publication failed: "
                      << diagnostics << '\n';
            debug_error_reported_ = true;
        }
    }

    void publish_observation(const vice::runtime::RuntimeFrameObservation& observation) {
        if (project_ == nullptr || project_->world == nullptr || generation_ ==
            std::numeric_limits<std::uint64_t>::max()) {
            return;
        }

        if (observation.execution_state == vice::runtime::RuntimeExecutionState::running) {
            profile_history_.push(vice::runtime::RuntimeFrameProfileSample{
                .frame_index = observation.frame_index,
                .frame_seconds = observation.frame_seconds,
                .update_seconds = observation.update_seconds,
                .render_seconds = observation.render_seconds,
            });
            elapsed_seconds_ += observation.frame_seconds;
            if (observation.frame_index != 1U && elapsed_seconds_ < publish_interval_seconds) {
                return;
            }
            elapsed_seconds_ = 0.0;
        }

        auto snapshot = vice::runtime::make_runtime_status_snapshot(
            project_->manifest.id.to_string(),
            project_->manifest.game_target,
            project_->manifest.startup_world.generic_string(),
            observation.execution_state,
            observation.frame_index,
            observation.frame_seconds,
            observation.backend,
            observation.device_capabilities,
            observation.device_stats,
            observation.metrics,
            *project_->world,
            observation.scene_renderer
        );
        snapshot.profile = profile_history_.snapshot();
        const auto payload = vice::runtime::serialize_runtime_status_snapshot(snapshot, session_.id);
        const auto next_generation = generation_ + 1U;
        std::string diagnostics;
        if (vice::runtime::publish_runtime_dev_snapshot(
                session_,
                next_generation,
                payload,
                &diagnostics
            )) {
            generation_ = next_generation;
            publication_error_reported_ = false;
            service_debug_request(observation.physics, observation.presentation,
                                  observation.scene_renderer, observation.environment_debug);
            return;
        }

        if (!publication_error_reported_) {
            std::cerr << "VICE Runtime development snapshot publication failed: "
                      << diagnostics << '\n';
            publication_error_reported_ = true;
        }
    }

    vice::runtime::LoadedProject* project_ = nullptr;
    vice::runtime::RuntimeDevSession session_{};
    vice::runtime::RuntimeProfileHistory profile_history_{};
    std::uint64_t generation_ = 0U;
    double elapsed_seconds_ = 0.0;
    std::string last_debug_request_id_;
    bool publication_error_reported_ = false;
    bool debug_error_reported_ = false;
};

[[nodiscard]] constexpr std::string_view dade_platform() noexcept {
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__linux__)
    return "linux";
#else
    return "unknown";
#endif
}

} // namespace

int main(const int argc, char** argv) {
    std::string diagnostics;
    vice::runtime::LaunchPaths launch;
    std::optional<vice::runtime::RuntimeDevSession> development_session;

    const bool staged_development_mode =
        argc == 4 && std::string_view{argv[1]} == "--vice-dev-session";
    const bool staged_mode = argc == 1 || staged_development_mode;

    if (staged_mode) {
        launch = vice::runtime::staged_launch_paths(
            std::filesystem::path{argv[0]},
            &diagnostics
        );
        if (staged_development_mode) {
            development_session = vice::runtime::RuntimeDevSession{
                .id = argv[3],
                .root = std::filesystem::path{argv[2]},
            };
            if (!vice::runtime::prepare_runtime_dev_session(*development_session, &diagnostics)) {
                std::cerr << "VICE Runtime could not prepare development session: "
                          << diagnostics << '\n';
                return 2;
            }
        }
    } else if (argc == 3) {
        launch = vice::runtime::explicit_launch_paths(
            std::filesystem::path{argv[1]},
            std::filesystem::path{argv[2]},
            &diagnostics
        );
    } else {
        std::cerr
            << "Usage: staged game target [--vice-dev-session <root> <id>], or "
               "vice_player <project.viceproj> <cooked-cache-root>\n";
        return 2;
    }

    if (launch.manifest.empty() || launch.cooked_cache_root.empty()) {
        std::cerr << "VICE Runtime could not resolve launch paths: " << diagnostics << '\n';
        return 1;
    }

    vice::runtime::DadeRequirement dade_requirement;
    if (staged_mode) {
        const auto package = vice::runtime::load_staged_package_metadata(
            std::filesystem::path{argv[0]}
        );
        if (!package) {
            std::cerr << "VICE Runtime rejected staged package metadata: "
                      << package.diagnostics << '\n';
            return 3;
        }
        dade_requirement.required = package.dade_required;
        dade_requirement.asset_id = package.dade_asset_id;
    } else {
        dade_requirement = vice::runtime::load_dade_requirement(launch.manifest);
        if (!dade_requirement) {
            std::cerr << "VICE Runtime could not read DADE ownership settings: "
                      << dade_requirement.diagnostics << '\n';
            return 3;
        }
    }

    if (dade_requirement.required) {
        const auto provider_path = vice::runtime::staged_dade_provider_path(
            std::filesystem::path{argv[0]}
        );
        auto provider = vice::runtime::load_dade_provider(provider_path);
        if (!provider) {
            std::cerr << "VICE Runtime cannot verify ownership for DADE asset `"
                      << dade_requirement.asset_id
                      << "`: "
                      << provider.diagnostics
                      << '\n';
            return 3;
        }

        const auto decision = provider.provider->verify(
            dade_requirement.asset_id,
            dade_platform(),
            launch.manifest.parent_path()
        );
        if (!decision.allowed) {
            std::cerr << "VICE Runtime denied DADE ownership for `"
                      << dade_requirement.asset_id
                      << "` ["
                      << vice::runtime::dade_decision_code(decision.code)
                      << "]: "
                      << decision.detail
                      << '\n';
            return 3;
        }
    }

    auto loaded = vice::runtime::load_project(launch);
    if (!loaded.project.has_value()) {
        std::cerr << "VICE Runtime could not boot the game project: " << loaded.diagnostics << '\n';
        return 1;
    }

    DefaultGameModule default_game;
    vice::runtime::GameModule* game = &default_game;
    vice::runtime::GameModuleLoadResult project_game;

    if (staged_mode) {
        const auto module_path = vice::runtime::game_module_path(
            launch.manifest.parent_path(),
            loaded.project->manifest.game_target
        );
        std::error_code error;
        const bool module_exists = std::filesystem::is_regular_file(module_path, error);
        if (error && error != std::errc::no_such_file_or_directory) {
            std::cerr
                << "VICE Runtime could not inspect project game module `"
                << module_path.generic_string()
                << "`: "
                << error.message()
                << '\n';
            return 1;
        }
        if (module_exists) {
            project_game = vice::runtime::load_game_module(module_path);
            if (!project_game) {
                std::cerr << "VICE Runtime could not load project game code: "
                          << project_game.diagnostics << '\n';
                return 1;
            }
            game = project_game.module.get();
        }
    }

    std::unique_ptr<DevelopmentStatusObserver> observer;
    if (development_session.has_value()) {
        observer = std::make_unique<DevelopmentStatusObserver>(
            *loaded.project,
            *development_session
        );
    }

    vice::runtime::ApplicationConfig configuration;
    // Only this standalone player owns a single, local, cooked World. Other
    // launchers remain unknown unless they explicitly establish local authority.
    configuration.session_authority = vice::runtime::SessionAuthority::offline_local;
    configuration.development_debug_hud = development_session.has_value();
    if (const char* profile = std::getenv("VICE_GAMEPLAY_RENDER_PROFILE")) {
        const auto requested = vice::runtime::parse_review_profile(profile);
        if (!requested) {
            std::cerr << "Invalid VICE gameplay rendering profile: " << profile << '\n';
            return 1;
        }
        configuration.review_profile = *requested;
        configuration.review_profile_explicit = true;
    }
    if (const char* tier = std::getenv("VICE_GAMEPLAY_QUALITY_TIER")) {
        const auto requested = vice::runtime::parse_render_quality_tier(tier);
        if (!requested) {
            std::cerr << "Invalid VICE gameplay quality tier: " << tier << '\n';
            return 1;
        }
        configuration.quality_tier = *requested;
    }
    if (const char* size = std::getenv("VICE_GAMEPLAY_WINDOW")) {
        if (std::string_view{size} == "1080p") {
            configuration.size_in_pixels = true;
            configuration.width = 1920;
            configuration.height = 1080;
        }
    }
    // Developer previews default to Full HD scene pixels, not a smaller
    // native window. Shipped/ordinary launches retain native resolution.
    const char* resolution_preview_flag = std::getenv("VICE_RUNTIME_HUD");
    if (development_session.has_value() ||
        (resolution_preview_flag && std::string_view{resolution_preview_flag} == "1")) {
        configuration.render_resolution = vice::runtime::RenderResolution::p1080;
    }
    if (const char* resolution = std::getenv("VICE_GAMEPLAY_RENDER_RESOLUTION")) {
        const auto requested = vice::runtime::parse_render_resolution(resolution);
        if (!requested) {
            std::cerr << "Invalid VICE gameplay render resolution: " << resolution << '\n';
            return 1;
        }
        configuration.render_resolution = *requested;
    }
    return vice::runtime::run_native_game(
        *loaded.project,
        *game,
        configuration,
        observer.get()
    );
}
