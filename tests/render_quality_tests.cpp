#include <vice/render/rhi.hpp>
#include <vice/runtime/directional_shadow.hpp>
#include <vice/runtime/render_quality.hpp>
#include <vice/runtime/scene.hpp>

#include <cassert>
#include <string>

int main() {
    using namespace vice::runtime;
    using vice::render::DeviceCapabilities;

    assert(parse_render_quality_tier("auto") == RenderQualityTier::automatic);
    assert(parse_render_quality_tier("automatic") == RenderQualityTier::automatic);
    assert(parse_render_quality_tier("low") == RenderQualityTier::low);
    assert(parse_render_quality_tier("medium") == RenderQualityTier::medium);
    assert(parse_render_quality_tier("high") == RenderQualityTier::high);
    assert(parse_render_quality_tier("ultra") == RenderQualityTier::ultra);
    assert(!parse_render_quality_tier("standard").has_value());
    assert(render_quality_tier_name(RenderQualityTier::medium) == "medium");

    DeviceCapabilities software_rt{};
    software_rt.ray_tracing = true;
    software_rt.hardware_ray_tracing = false;
    assert(select_default_render_quality_tier(software_rt) == RenderQualityTier::medium);
    assert(resolve_render_quality_tier(RenderQualityTier::automatic, software_rt) ==
        RenderQualityTier::medium);
    assert(resolve_render_quality_tier(RenderQualityTier::high, software_rt) ==
        RenderQualityTier::medium);
    assert(resolve_render_quality_tier(RenderQualityTier::ultra, software_rt) ==
        RenderQualityTier::medium);
    assert(resolve_render_quality_tier(RenderQualityTier::high, software_rt, true) ==
        RenderQualityTier::high);
    assert(resolve_render_quality_tier(RenderQualityTier::ultra, software_rt, true) ==
        RenderQualityTier::ultra);
    assert(resolve_render_quality_tier(RenderQualityTier::automatic, software_rt, true) ==
        RenderQualityTier::medium);

    DeviceCapabilities hardware_rt{};
    hardware_rt.ray_tracing = true;
    hardware_rt.hardware_ray_tracing = true;
    assert(select_default_render_quality_tier(hardware_rt) == RenderQualityTier::high);

    DeviceCapabilities no_rt{};
    assert(select_default_render_quality_tier(no_rt) == RenderQualityTier::medium);
    assert(resolve_render_quality_tier(RenderQualityTier::high, no_rt, true) ==
        RenderQualityTier::medium);
    assert(resolve_render_quality_tier(RenderQualityTier::ultra, hardware_rt) ==
        RenderQualityTier::ultra);

    RuntimeSceneRenderer renderer;
    std::string diagnostics;
    assert(apply_render_quality_tier(renderer, RenderQualityTier::medium, &diagnostics));
    assert(renderer.directional_shadow_mode() == RuntimeDirectionalShadowMode::cascaded);
    assert(!renderer.render_diagnostics().ray_reflections);
    assert(!renderer.render_diagnostics().ray_ambient_occlusion);
    assert(renderer.render_diagnostics().screen_space_ambient_occlusion);
    assert(!renderer.visual_quality().prefer_ray_ambient_occlusion);
    assert(renderer.visual_quality().screen_space_ambient_occlusion);
    assert(!renderer.render_diagnostics().build_ray_scene);
    assert(!renderer.ray_diffuse_gi_settings().enabled);
    assert(renderer.render_diagnostics().temporal_antialiasing);
    assert(!renderer.render_diagnostics().screen_space_reflections);
    assert(!renderer.render_diagnostics().screen_space_diffuse_gi);
    assert(!renderer.visual_quality().screen_space_reflections);
    auto diagnostics_settings = renderer.render_diagnostics();
    diagnostics_settings.screen_space_diffuse_gi = true;
    renderer.set_render_diagnostics(diagnostics_settings);
    assert(renderer.render_diagnostics().screen_space_diffuse_gi);
    diagnostics_settings.screen_space_diffuse_gi = false;
    renderer.set_render_diagnostics(diagnostics_settings);
    assert(!renderer.render_diagnostics().screen_space_diffuse_gi);
    assert(renderer.dynamic_resolution_settings().upscaler == vice::render::UpscalerKind::automatic);

    assert(apply_render_quality_tier(renderer, RenderQualityTier::low, &diagnostics));
    assert(!renderer.render_diagnostics().temporal_antialiasing);
    assert(!renderer.render_diagnostics().local_reflection_probes);
    assert(!renderer.render_diagnostics().screen_space_reflections);
    assert(!renderer.visual_quality().screen_space_reflections);

    assert(apply_render_quality_tier(renderer, RenderQualityTier::high, &diagnostics));
    // An uninitialized renderer has no hardware-RT capability, so an
    // explicit High request safely resolves to Medium.
    assert(renderer.directional_shadow_mode() == RuntimeDirectionalShadowMode::cascaded);
    assert(!renderer.render_diagnostics().ray_reflections);
    assert(!renderer.render_diagnostics().ray_ambient_occlusion);
    assert(!renderer.visual_quality().prefer_ray_ambient_occlusion);
    assert(!renderer.render_diagnostics().build_ray_scene);
    assert(!renderer.ray_diffuse_gi_settings().enabled);
    assert(!renderer.render_diagnostics().screen_space_reflections);

    return 0;
}
