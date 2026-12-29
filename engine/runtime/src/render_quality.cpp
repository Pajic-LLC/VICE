#include <vice/runtime/render_quality.hpp>

#include <vice/render/dynamic_resolution.hpp>
#include <vice/runtime/directional_shadow.hpp>
#include <vice/runtime/scene.hpp>

#include <cstdlib>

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
    options.screen_space_ambient_occlusion = true;
    options.build_ray_scene = full_ray_tracing;
    options.temporal_antialiasing = tier != RenderQualityTier::low;
    options.local_reflection_probes = tier != RenderQualityTier::low;
    options.interleaved_occlusion = false;
    options.quarter_occlusion = false;
    renderer.set_render_diagnostics(options);
    if (!renderer.set_visual_quality_tier(tier, diagnostics)) {
        return false;
    }

    auto gi = renderer.ray_diffuse_gi_settings();
    gi.enabled = full_ray_tracing;
    gi.interleaved_sampling = false;
    gi.quarter_sampling = false;
    if (cascaded_only) {
        gi.enabled = false;
    }
    if (!renderer.set_ray_diffuse_gi_settings(gi, diagnostics)) {
        return false;
    }

    auto scale = render::default_dynamic_resolution_settings(
        renderer.device_capabilities(),
        full_ray_tracing
    );
    if (const char* requested_scale = std::getenv("VICE_RENDER_SCALE")) {
        if (const auto mode = render::parse_render_scale_mode(requested_scale)) {
            scale.mode = *mode;
            scale.enabled = *mode == render::RenderScaleMode::dynamic;
            if (const auto fixed = render::parse_render_scale(requested_scale)) {
                scale.mode = render::RenderScaleMode::fixed;
                scale.enabled = false;
                scale.fixed_scale = *fixed;
            }
        } else if (diagnostics != nullptr) {
            *diagnostics = "VICE_RENDER_SCALE is invalid.";
            return false;
        }
    }
    if (const char* requested_upscaler = std::getenv("VICE_UPSCALER")) {
        const auto parsed = render::parse_upscaler_kind(requested_upscaler);
        if (!parsed.has_value()) {
            if (diagnostics != nullptr) *diagnostics = "VICE_UPSCALER is invalid.";
            return false;
        }
        scale.upscaler = *parsed;
    } else if (!full_ray_tracing) {
        // Medium and low prefer temporal reconstruction when the scene is scaled.
        // High keeps automatic selection, which still prefers temporal if a later
        // override lowers the scene scale.
        scale.upscaler = render::UpscalerKind::temporal;
    }
    renderer.set_dynamic_resolution_settings(scale);
    return true;
}

} // namespace vice::runtime
