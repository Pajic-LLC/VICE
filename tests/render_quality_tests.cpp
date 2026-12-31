#include <vice/render/rhi.hpp>
#include <vice/runtime/directional_shadow.hpp>
#include <vice/runtime/render_quality.hpp>
#include <vice/runtime/scene.hpp>

#include <cassert>
#include <cstdlib>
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

    const auto set_ssr_environment = [](const char* value) {
#if defined(_WIN32)
        assert(_putenv_s("VICE_SCREEN_SPACE_REFLECTIONS", value != nullptr ? value : "") == 0);
#else
        if (value != nullptr) {
            assert(setenv("VICE_SCREEN_SPACE_REFLECTIONS", value, 1) == 0);
        } else {
            assert(unsetenv("VICE_SCREEN_SPACE_REFLECTIONS") == 0);
        }
#endif
    };
    const char* original_ssr_environment = std::getenv("VICE_SCREEN_SPACE_REFLECTIONS");
    const bool had_ssr_environment = original_ssr_environment != nullptr;
    const std::string saved_ssr_environment = had_ssr_environment ? original_ssr_environment : "";
    set_ssr_environment(nullptr);

    const auto set_environment = [](const char* value) {
#if defined(_WIN32)
        assert(_putenv_s("VICE_SCREEN_SPACE_DIFFUSE_GI", value != nullptr ? value : "") == 0);
#else
        if (value != nullptr) {
            assert(setenv("VICE_SCREEN_SPACE_DIFFUSE_GI", value, 1) == 0);
        } else {
            assert(unsetenv("VICE_SCREEN_SPACE_DIFFUSE_GI") == 0);
        }
#endif
    };
    const char* original_environment = std::getenv("VICE_SCREEN_SPACE_DIFFUSE_GI");
    const bool had_environment = original_environment != nullptr;
    const std::string saved_environment = had_environment ? original_environment : "";
    set_environment(nullptr);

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
    assert(renderer.render_diagnostics().screen_space_reflections);
    assert(renderer.render_diagnostics().screen_space_diffuse_gi);
    assert(renderer.visual_quality().screen_space_reflections);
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
    assert(renderer.render_diagnostics().screen_space_reflections);

    for (const auto tier : {RenderQualityTier::low, RenderQualityTier::medium,
             RenderQualityTier::high, RenderQualityTier::ultra, RenderQualityTier::automatic}) {
        set_environment(nullptr);
        assert(apply_render_quality_tier(renderer, tier, &diagnostics));
        assert(renderer.render_diagnostics().screen_space_diffuse_gi ==
            (tier != RenderQualityTier::low));
        assert(renderer.render_diagnostics().screen_space_reflections ==
            (tier != RenderQualityTier::low));
        assert(renderer.visual_quality().screen_space_reflections ==
            (tier != RenderQualityTier::low));

        for (const char* value : {"0", "false", "off"}) {
            set_ssr_environment(value);
            assert(apply_render_quality_tier(renderer, tier, &diagnostics));
            assert(!renderer.render_diagnostics().screen_space_reflections);
        }
        for (const char* value : {"1", "true", "on"}) {
            set_ssr_environment(value);
            assert(apply_render_quality_tier(renderer, tier, &diagnostics));
            assert(renderer.render_diagnostics().screen_space_reflections);
        }
        set_ssr_environment(nullptr);
        assert(apply_render_quality_tier(renderer, tier, &diagnostics));
        assert(renderer.render_diagnostics().screen_space_reflections ==
            (tier != RenderQualityTier::low));
        assert(renderer.dynamic_resolution_settings().upscaler == vice::render::UpscalerKind::automatic);

        for (const char* value : {"0", "false", "off"}) {
            set_environment(value);
            assert(apply_render_quality_tier(renderer, tier, &diagnostics));
            assert(!renderer.render_diagnostics().screen_space_diffuse_gi);
        }
        for (const char* value : {"1", "true", "on"}) {
            set_environment(value);
            assert(apply_render_quality_tier(renderer, tier, &diagnostics));
            assert(renderer.render_diagnostics().screen_space_diffuse_gi);
        }
    }
    // Effective telemetry reflects env overrides even under the probes review profile.
    {
        set_ssr_environment(nullptr);
        set_environment(nullptr);
        assert(renderer.set_gameplay_review_profile(false, &diagnostics));
        assert(!renderer.render_diagnostics().screen_space_reflections);
        assert(!renderer.effective_screen_space_reflections_enabled());
        assert(!renderer.effective_screen_space_diffuse_gi_enabled());

        set_ssr_environment("1");
        assert(!renderer.render_diagnostics().screen_space_reflections);
        assert(renderer.effective_screen_space_reflections_enabled());

        set_environment("1");
        assert(!renderer.render_diagnostics().screen_space_diffuse_gi);
        assert(renderer.effective_screen_space_diffuse_gi_enabled());
    }

    set_environment(had_environment ? saved_environment.c_str() : nullptr);
    set_ssr_environment(had_ssr_environment ? saved_ssr_environment.c_str() : nullptr);
    return 0;
}
