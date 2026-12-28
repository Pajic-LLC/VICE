#include <vice/runtime/render_quality.hpp>

#include <vice/runtime/directional_shadow.hpp>
#include <vice/runtime/scene.hpp>

namespace vice::runtime {

std::optional<RenderQualityTier> parse_render_quality_tier(
    const std::string_view name
) noexcept {
    if (name == "automatic" || name == "auto") return RenderQualityTier::automatic;
    if (name == "low") return RenderQualityTier::low;
    if (name == "medium") return RenderQualityTier::medium;
    if (name == "high") return RenderQualityTier::high;
    if (name == "ultra") return RenderQualityTier::ultra;
    return std::nullopt;
}

RenderQualityTier select_default_render_quality_tier(
    const render::DeviceCapabilities& capabilities
) noexcept {
    if (capabilities.hardware_ray_tracing) {
        return RenderQualityTier::high;
    }
    return RenderQualityTier::medium;
}

RenderQualityTier resolve_render_quality_tier(
    const RenderQualityTier requested,
    const render::DeviceCapabilities& capabilities
) noexcept {
    if (requested == RenderQualityTier::automatic) {
        return select_default_render_quality_tier(capabilities);
    }
    return requested;
}

bool apply_render_quality_tier(
    RuntimeSceneRenderer& renderer,
    const RenderQualityTier tier,
    std::string* const diagnostics
) {
    const bool full_ray_tracing =
        tier == RenderQualityTier::high || tier == RenderQualityTier::ultra;
    const bool cascaded_only =
        tier == RenderQualityTier::low || tier == RenderQualityTier::medium;

    renderer.set_directional_shadow_mode(
        full_ray_tracing ? RuntimeDirectionalShadowMode::automatic
                         : RuntimeDirectionalShadowMode::cascaded
    );

    RuntimeRenderDiagnostics options = renderer.render_diagnostics();
    options.ray_reflections = full_ray_tracing;
    options.ray_ambient_occlusion = full_ray_tracing;
    options.build_ray_scene = full_ray_tracing;
    options.temporal_antialiasing = tier != RenderQualityTier::low;
    options.local_reflection_probes = tier != RenderQualityTier::low;
    options.interleaved_occlusion = false;
    options.quarter_occlusion = false;
    renderer.set_render_diagnostics(options);

    auto gi = renderer.ray_diffuse_gi_settings();
    gi.enabled = full_ray_tracing;
    gi.interleaved_sampling = false;
    gi.quarter_sampling = false;
    if (cascaded_only) {
        gi.enabled = false;
    }
    return renderer.set_ray_diffuse_gi_settings(gi, diagnostics);
}

} // namespace vice::runtime
