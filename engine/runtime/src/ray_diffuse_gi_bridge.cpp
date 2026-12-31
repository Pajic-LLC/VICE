#include "builtin_shader_paths.hpp"
#include "ray_diffuse_gi_pipeline.hpp"
#include "reflection_surface_guide_bridge.hpp"

#include <vice/runtime/screen_space_diffuse_gi.hpp>

#include <vice/core/log.hpp>

#include <cstdlib>
#include <string_view>
#include <limits>
#include <memory>
#include <string>

namespace vice::runtime::detail {
namespace {

struct RuntimeRayDiffuseGiSceneState final {
    const RuntimeSceneRenderer* owner = nullptr;
    render::Device* device = nullptr;
    std::unique_ptr<RuntimeRayDiffuseGiPipeline> pipeline;
    std::unique_ptr<RuntimeScreenSpaceDiffuseGiPass> screen_space_pipeline;
    RuntimeRayDiffuseGiTelemetry telemetry{};
    std::uint64_t screen_space_frame_index = 0U;
    bool screen_space_active = false;
    bool screen_space_disabled_for_session = false;
};

struct RuntimeScreenSpaceDiffuseGiFrameNotes final {
    std::uint64_t scene_frame_index = 0U;
    std::uint64_t lit_history_scene_frame_index = 0U;
    bool lit_history_recorded = false;
    bool previous_lit_color_written = false;
};

thread_local RuntimeScreenSpaceDiffuseGiFrameNotes runtime_screen_space_diffuse_gi_frame_notes;

thread_local RuntimeRayDiffuseGiSceneState runtime_ray_diffuse_gi_scene_state;

void clear_diagnostics(std::string* const diagnostics) noexcept {
    if (diagnostics != nullptr) diagnostics->clear();
}

void set_diagnostics(std::string* const diagnostics, const char* const message) {
    if (diagnostics != nullptr) *diagnostics = message;
}

void prepare_runtime_ray_diffuse_gi_scene_state(
    const RuntimeSceneRenderer* const owner,
    render::Device& device
) {
    auto& state = runtime_ray_diffuse_gi_scene_state;
    if (state.owner == owner && state.device == &device) return;
    state = {};
    state.owner = owner;
    state.device = &device;
}

[[nodiscard]] RuntimeRayDiffuseGiPipelineManifests runtime_ray_diffuse_gi_manifests() {
    RuntimeRayDiffuseGiPipelineManifests manifests{};
#ifdef VICE_RUNTIME_RAY_DIFFUSE_GI_MANIFEST
    manifests.trace = ::vice::runtime::detail::builtin_shader_manifest(VICE_RUNTIME_RAY_DIFFUSE_GI_MANIFEST);
#endif
#ifdef VICE_RUNTIME_RAY_DIFFUSE_GI_HISTORY_MANIFEST
    manifests.hit_history = ::vice::runtime::detail::builtin_shader_manifest(VICE_RUNTIME_RAY_DIFFUSE_GI_HISTORY_MANIFEST);
#endif
#ifdef VICE_RUNTIME_RAY_DIFFUSE_GI_DENOISE_MANIFEST
    manifests.denoise = ::vice::runtime::detail::builtin_shader_manifest(VICE_RUNTIME_RAY_DIFFUSE_GI_DENOISE_MANIFEST);
#endif
#ifdef VICE_RUNTIME_RAY_DIFFUSE_GI_TEMPORAL_MANIFEST
    manifests.temporal = ::vice::runtime::detail::builtin_shader_manifest(VICE_RUNTIME_RAY_DIFFUSE_GI_TEMPORAL_MANIFEST);
#endif
#if defined(VICE_WORLD_TRACE_MANIFEST) && defined(VICE_WORLD_HISTORY_MANIFEST)
    const char* option = std::getenv("VICE_WORLD_RADIANCE");
    if (option && std::string_view(option) == "1") {
        manifests.trace = builtin_shader_manifest(VICE_WORLD_TRACE_MANIFEST);
        manifests.hit_history = builtin_shader_manifest(VICE_WORLD_HISTORY_MANIFEST);
    }
#endif
    return manifests;
}

[[nodiscard]] bool ensure_runtime_ray_diffuse_gi_pipeline(
    render::Device& device,
    std::string* const diagnostics
) {
    auto& state = runtime_ray_diffuse_gi_scene_state;
    if (state.pipeline != nullptr) {
        clear_diagnostics(diagnostics);
        return true;
    }

    state.pipeline = std::make_unique<RuntimeRayDiffuseGiPipeline>();
    if (!state.pipeline->initialize(device, runtime_ray_diffuse_gi_manifests(), diagnostics)) {
        state.pipeline.reset();
        return false;
    }
    clear_diagnostics(diagnostics);
    return true;
}

} // namespace

bool runtime_screen_space_diffuse_gi_needed_for(
    const RuntimeSceneRenderer& renderer
) noexcept {
    const char* const requested = std::getenv("VICE_SCREEN_SPACE_DIFFUSE_GI");
    const bool environment_enabled = requested != nullptr &&
        (std::string_view{requested} == "1" || std::string_view{requested} == "true" ||
         std::string_view{requested} == "on");
    const bool requested_enabled = requested != nullptr
        ? environment_enabled
        : renderer.render_diagnostics().screen_space_diffuse_gi;
    const auto& state = runtime_ray_diffuse_gi_scene_state;
    const bool disabled_for_session = state.owner == &renderer &&
        state.screen_space_disabled_for_session;
    return requested_enabled && !disabled_for_session &&
        renderer.visual_quality().screen_space_diffuse_gi_rays > 0U &&
        !renderer.device_capabilities().hardware_ray_tracing;
}

void runtime_screen_space_diffuse_gi_note_scene_frame(
    const std::uint64_t scene_frame_index
) noexcept {
    runtime_screen_space_diffuse_gi_frame_notes.scene_frame_index = scene_frame_index;
}

void runtime_screen_space_diffuse_gi_note_lit_history_written(
    const bool written
) noexcept {
    auto& notes = runtime_screen_space_diffuse_gi_frame_notes;
    notes.lit_history_scene_frame_index = notes.scene_frame_index;
    notes.lit_history_recorded = true;
    notes.previous_lit_color_written = written;
}

[[nodiscard]] bool runtime_screen_space_diffuse_gi_previous_lit_color_written() noexcept {
    const auto& notes = runtime_screen_space_diffuse_gi_frame_notes;
    return notes.lit_history_recorded && notes.scene_frame_index > 0U &&
        notes.lit_history_scene_frame_index == notes.scene_frame_index - 1U &&
        notes.previous_lit_color_written;
}

RuntimeRayDiffuseGiTelemetry runtime_ray_diffuse_gi_telemetry_snapshot(
    const RuntimeSceneRenderer* const owner
) noexcept {
    const auto& state = runtime_ray_diffuse_gi_scene_state;
    if (owner != nullptr && state.owner == owner) return state.telemetry;

    RuntimeRayDiffuseGiTelemetry telemetry{};
    if (owner != nullptr) telemetry.settings = owner->ray_diffuse_gi_settings();
    return telemetry;
}

bool runtime_ray_diffuse_gi_after_surface_guide(
    const RuntimeSceneRenderer* const owner,
    const bool has_gpu_pbr_receivers,
    render::Device& device,
    render::CommandList& commands,
    render::Texture* const current_depth,
    render::Texture* const previous_depth,
    render::Texture* const motion_vectors,
    render::Texture* const surface_guide,
    render::Texture* const previous_scene_color,
    RuntimeRayTracingSceneExecutor* const ray_scene,
    const RuntimeCameraView& camera,
    const float jitter_x_ndc,
    const float jitter_y_ndc,
    const RuntimeTemporalFrameState& temporal,
    const platform::WindowMetrics metrics,
    const RuntimeEnvironmentBinding environment,
    std::string* const diagnostics
) noexcept {
    if (owner == nullptr) {
        clear_diagnostics(diagnostics);
        return true;
    }

    prepare_runtime_ray_diffuse_gi_scene_state(owner, device);
    auto& state = runtime_ray_diffuse_gi_scene_state;
    const RuntimeRayDiffuseGiSettings settings = owner->ray_diffuse_gi_settings();
    const bool screen_space_requested = runtime_screen_space_diffuse_gi_needed_for(*owner);
    const bool contiguous_history = temporal.history_valid && state.telemetry.active &&
        temporal.frame_index > 0U && state.telemetry.frame_index == temporal.frame_index - 1U;
    state.telemetry = RuntimeRayDiffuseGiTelemetry{
        .settings = settings,
        .fallback_reason = RuntimeRayDiffuseGiFallbackReason::not_rendered,
        .frame_index = temporal.frame_index,
        .ray_tracing_supported = device.capabilities().ray_tracing,
        .pipeline_available = state.pipeline != nullptr && state.pipeline->available(),
        .scene_available = false,
        .history_valid = contiguous_history,
        .active = false,
    };

    if (!is_valid(settings)) {
        state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::invalid_settings;
        set_diagnostics(diagnostics, "Runtime diffuse-GI settings are invalid at render time.");
        return false;
    }

    if (screen_space_requested) {
        const auto quality = owner->visual_quality();
        const auto reset_screen_space_history = [&]() {
            state.screen_space_active = false;
            if (state.screen_space_pipeline != nullptr) {
                state.screen_space_pipeline->reset_history();
            }
        };
        if (!has_gpu_pbr_receivers) {
            reset_screen_space_history();
            state.telemetry.fallback_reason =
                RuntimeRayDiffuseGiFallbackReason::no_material_receivers;
            clear_diagnostics(diagnostics);
            return true;
        }
        if (quality.screen_space_diffuse_gi_rays == 0U) {
            reset_screen_space_history();
            state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::disabled;
            clear_diagnostics(diagnostics);
            return true;
        }
        if (current_depth == nullptr || previous_scene_color == nullptr ||
            motion_vectors == nullptr || metrics.drawable_width == 0U ||
            metrics.drawable_height == 0U) {
            reset_screen_space_history();
            state.telemetry.fallback_reason =
                RuntimeRayDiffuseGiFallbackReason::frame_inputs_unavailable;
            clear_diagnostics(diagnostics);
            return true;
        }
        const auto disable_screen_space_for_session = [&](const char* const reason) {
            reset_screen_space_history();
            state.screen_space_pipeline.reset();
            state.screen_space_disabled_for_session = true;
            state.telemetry.fallback_reason =
                RuntimeRayDiffuseGiFallbackReason::pipeline_failure;
            core::log(
                core::LogLevel::warning,
                std::string{"VICE Runtime disabled screen-space diffuse GI for this session: "} +
                    reason + " Sky and probe lighting stay in charge."
            );
            clear_diagnostics(diagnostics);
        };
        if (!environment.available || environment.irradiance == nullptr ||
            environment.sampler == nullptr) {
            reset_screen_space_history();
            state.telemetry.fallback_reason =
                RuntimeRayDiffuseGiFallbackReason::environment_unavailable;
            clear_diagnostics(diagnostics);
            return true;
        }
        if (state.screen_space_pipeline == nullptr) {
            state.screen_space_pipeline =
                std::make_unique<RuntimeScreenSpaceDiffuseGiPass>();
            if (!state.screen_space_pipeline->initialize(device, diagnostics)) {
                disable_screen_space_for_session(
                    diagnostics != nullptr && !diagnostics->empty()
                        ? diagnostics->c_str()
                        : "pipeline initialization failed."
                );
                return true;
            }
        }
        if (!state.screen_space_pipeline->available() ||
            !state.screen_space_pipeline->resize(
                metrics.drawable_width,
                metrics.drawable_height,
                quality.screen_space_diffuse_gi_half_resolution,
                diagnostics
            )) {
            disable_screen_space_for_session("target allocation failed.");
            return true;
        }

        // A temporal upscaler that replaces TAA commits temporal history but
        // never writes the lit color history, so the previous lit color would
        // be stale. Treat that history as invalid.
        const bool previous_lit_color_written =
            runtime_screen_space_diffuse_gi_previous_lit_color_written();
        const std::uint64_t scene_frame_index =
            runtime_screen_space_diffuse_gi_frame_notes.scene_frame_index;
        const bool history_contiguous = previous_lit_color_written &&
            runtime_screen_space_diffuse_gi_history_is_contiguous(
                state.screen_space_active,
                temporal.history_valid,
                state.screen_space_frame_index,
                scene_frame_index,
                !state.screen_space_pipeline->history_valid(),
                !temporal.history_valid
            );
        if (!history_contiguous) state.screen_space_pipeline->reset_history();

        const RuntimeRayReflectionsCamera ssgi_camera{
            .position = {},
            .forward = camera.forward,
            .up = camera.up,
            .vertical_fov_radians = camera.camera.vertical_fov_radians,
            .aspect_ratio = camera.aspect_ratio,
            .near_plane = camera.camera.near_plane,
            .far_plane = camera.camera.far_plane,
            .jitter_x_ndc = jitter_x_ndc,
            .jitter_y_ndc = jitter_y_ndc,
        };
        const auto ssgi_constants = make_runtime_screen_space_diffuse_gi_constants(
            ssgi_camera,
            metrics.drawable_width,
            metrics.drawable_height,
            quality,
            scene_frame_index,
            history_contiguous,
            surface_guide != nullptr,
            environment.intensity,
            environment.rotation_radians
        );
        if (!ssgi_constants.has_value()) {
            reset_screen_space_history();
            state.telemetry.fallback_reason =
                RuntimeRayDiffuseGiFallbackReason::invalid_settings;
            clear_diagnostics(diagnostics);
            return true;
        }
        if (!state.screen_space_pipeline->dispatch(
                commands,
                *current_depth,
                *previous_scene_color,
                surface_guide,
                motion_vectors,
                previous_depth,
                *ssgi_constants,
                scene_frame_index,
                environment.irradiance,
                environment.sampler,
                diagnostics
            )) {
            disable_screen_space_for_session("dispatch failed.");
            return true;
        }
        auto* const screen_space_radiance =
            state.screen_space_pipeline->radiance();
        if (screen_space_radiance == nullptr) {
            // The pass skipped this frame (slot mismatch). Fall back quietly.
            reset_screen_space_history();
            state.telemetry.fallback_reason =
                RuntimeRayDiffuseGiFallbackReason::frame_inputs_unavailable;
            clear_diagnostics(diagnostics);
            return true;
        }

        runtime_ray_diffuse_gi_publish_gpu_pbr(owner, screen_space_radiance);
        state.screen_space_active = true;
        state.screen_space_frame_index = scene_frame_index;
        state.telemetry = RuntimeRayDiffuseGiTelemetry{
            .settings = settings,
            .fallback_reason = RuntimeRayDiffuseGiFallbackReason::none,
            .frame_index = scene_frame_index,
            .ray_tracing_supported = device.capabilities().ray_tracing,
            .pipeline_available = state.screen_space_pipeline->available(),
            .scene_available = false,
            .history_valid = history_contiguous,
            .active = true,
        };
        clear_diagnostics(diagnostics);
        return true;
    }

    state.screen_space_active = false;
    if (state.screen_space_pipeline != nullptr) {
        state.screen_space_pipeline->reset_history();
    }
    if (!settings.enabled) {
        state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::disabled;
        clear_diagnostics(diagnostics);
        return true;
    }
    if (!has_gpu_pbr_receivers) {
        state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::no_material_receivers;
        clear_diagnostics(diagnostics);
        return true;
    }
    if (!state.telemetry.ray_tracing_supported) {
        state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::ray_tracing_unsupported;
        clear_diagnostics(diagnostics);
        return true;
    }

    if (current_depth == nullptr || previous_depth == nullptr || motion_vectors == nullptr ||
        surface_guide == nullptr || previous_scene_color == nullptr || ray_scene == nullptr ||
        metrics.drawable_width == 0U || metrics.drawable_height == 0U) {
        state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::frame_inputs_unavailable;
        clear_diagnostics(diagnostics);
        return true;
    }
    if (!environment.available || environment.specular == nullptr || environment.sampler == nullptr) {
        state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::environment_unavailable;
        clear_diagnostics(diagnostics);
        return true;
    }

    auto* const tlas = ray_scene->active_tlas();
    auto* const scene_index_buffer = ray_scene->active_scene_instance_index_buffer();
    const auto scene_indices = ray_scene->active_scene_instance_indices();
    if (tlas == nullptr || scene_index_buffer == nullptr || scene_indices.empty()) {
        state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::scene_unavailable;
        clear_diagnostics(diagnostics);
        return true;
    }
    if (scene_indices.size() > std::numeric_limits<std::uint32_t>::max()) {
        state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::scene_unavailable;
        set_diagnostics(diagnostics, "Runtime diffuse GI scene-index mapping exceeds the supported range.");
        return false;
    }
    state.telemetry.scene_available = true;

    if (!ensure_runtime_ray_diffuse_gi_pipeline(device, diagnostics)) {
        state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::pipeline_failure;
        return false;
    }
    state.telemetry.pipeline_available = state.pipeline != nullptr && state.pipeline->available();
    if (!state.telemetry.pipeline_available) {
        state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::pipeline_unavailable;
        clear_diagnostics(diagnostics);
        return true;
    }
    if (!state.pipeline->resize(metrics.drawable_width, metrics.drawable_height, diagnostics)) {
        state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::pipeline_failure;
        return false;
    }

    const RuntimeRayDiffuseGiCamera ray_camera{
        .position = {},
        .forward = camera.forward,
        .up = camera.up,
        .vertical_fov_radians = camera.camera.vertical_fov_radians,
        .aspect_ratio = camera.aspect_ratio,
        .near_plane = camera.camera.near_plane,
        .far_plane = camera.camera.far_plane,
        .jitter_x_ndc = jitter_x_ndc,
        .jitter_y_ndc = jitter_y_ndc,
    };
    auto gi_temporal = temporal;
    gi_temporal.history_valid = contiguous_history;
    const RuntimeRayDiffuseGiPipelineInput input{
        .commands = &commands,
        .current_depth = current_depth,
        .previous_depth = previous_depth,
        .motion_vectors = motion_vectors,
        .surface_guide = surface_guide,
        .previous_scene_color = previous_scene_color,
        .scene_tlas = tlas,
        .scene_instance_indices = scene_index_buffer,
        .scene_instance_index_count = static_cast<std::uint32_t>(scene_indices.size()),
        .environment_specular = environment.specular,
        .environment_sampler = environment.sampler,
        .camera = ray_camera,
        .temporal = gi_temporal,
        .settings = settings,
        .environment_intensity = environment.intensity,
        .environment_rotation_radians = environment.rotation_radians,
        .width = metrics.drawable_width,
        .height = metrics.drawable_height,
    };
    if (!state.pipeline->dispatch(input, diagnostics)) {
        state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::pipeline_failure;
        return false;
    }

    auto* const radiance = state.pipeline->radiance();
    if (radiance == nullptr) {
        state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::pipeline_failure;
        set_diagnostics(diagnostics, "Runtime diffuse-GI pipeline produced no temporal output.");
        return false;
    }

    runtime_ray_diffuse_gi_publish_gpu_pbr(owner, radiance);
    state.telemetry.active = true;
    state.telemetry.fallback_reason = RuntimeRayDiffuseGiFallbackReason::none;
    clear_diagnostics(diagnostics);
    return true;
}

} // namespace vice::runtime::detail

namespace vice::runtime {

RuntimeRayDiffuseGiTelemetry runtime_ray_diffuse_gi_telemetry(
    const RuntimeSceneRenderer& renderer
) noexcept {
    return detail::runtime_ray_diffuse_gi_telemetry_snapshot(&renderer);
}

} // namespace vice::runtime
