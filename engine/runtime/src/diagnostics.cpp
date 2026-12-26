#include <vice/runtime/diagnostics.hpp>

#include <vice/runtime/scene.hpp>

#include <cmath>

namespace vice::runtime {

RuntimeWorldDiagnostics summarize_runtime_world(const world::World& world) {
    const auto snapshot = world.snapshot(world::ComponentPayloadSnapshot::render);
    RuntimeWorldDiagnostics result;
    result.entities = snapshot.entities.size();
    result.resources = snapshot.resources.size();
    result.relations = world.relations().size();
    result.regions = snapshot.regions.size();
    for (const auto& region : snapshot.regions) {
        switch (region.fidelity) {
        case world::RegionFidelity::full: ++result.full_regions; break;
        case world::RegionFidelity::reduced: ++result.reduced_regions; break;
        case world::RegionFidelity::inactive: ++result.inactive_regions; break;
        }
    }
    return result;
}

RuntimeRendererDiagnostics runtime_renderer_diagnostics(
    const RuntimeSceneRenderer* scene_renderer
) noexcept {
    RuntimeRendererDiagnostics result;
    if (scene_renderer == nullptr) return result;
    result.directional_shadow = scene_renderer->directional_shadow_telemetry();
    result.ray_tracing = scene_renderer->ray_tracing_telemetry();
    const auto profile = scene_renderer->frame_profile();
    if (profile.completed) {
        result.frame_profile = RuntimeRendererFrameDiagnostics{
            .residency_seconds = profile.residency_seconds,
            .prepare_seconds = profile.prepare_seconds,
            .encode_seconds = profile.encode_seconds,
            .submit_seconds = profile.submit_seconds,
            // Unsupported/default backend timing and absent GPU timestamps
            // must not be presented as a measured zero-duration frame.
            .gpu_seconds = std::isfinite(profile.gpu_seconds) && profile.gpu_seconds > 0.0
                ? std::optional<double>{profile.gpu_seconds} : std::nullopt,
            .geometry_resident_logical_bytes = profile.geometry_bytes,
            .conventional_texture_resident_logical_bytes = profile.texture_bytes,
            .planned_geometry_resources = profile.geometry_resources,
            .planned_texture_resources = profile.texture_resources,
            .resident_instances = profile.resident_instances,
            .virtual_instances = profile.virtual_instances_sampled
                ? std::optional<std::size_t>{profile.virtual_instances} : std::nullopt,
            .cluster_candidates = profile.cluster_candidates,
            .legacy_color_draws = profile.legacy_color_draws,
            .conventional_texture_residency_generation = profile.conventional_texture_residency_generation,
            .material_cache = profile.material_cache,
        };
    }
    return result;
}

RuntimeDiagnosticsSnapshot sample_runtime_diagnostics(
    const double frame_seconds,
    const jobs::Scheduler& jobs,
    const simulation::Coordinator* simulation,
    const render::InstrumentedDevice& render_device,
    const world::World& world,
    const RuntimeSceneRenderer* scene_renderer
) {
    RuntimeDiagnosticsSnapshot result;
    if (std::isfinite(frame_seconds) && frame_seconds > 0.0) {
        result.frame_seconds = frame_seconds;
        result.frames_per_second = 1.0 / frame_seconds;
    }
    result.jobs = jobs.stats();
    if (simulation != nullptr) result.simulation = simulation->stats();
    result.render = render_device.stats();
    result.world = summarize_runtime_world(world);
    result.renderer = runtime_renderer_diagnostics(scene_renderer);
    return result;
}

} // namespace vice::runtime
