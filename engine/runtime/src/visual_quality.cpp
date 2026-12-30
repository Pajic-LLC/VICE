#include <vice/runtime/visual_quality.hpp>

namespace vice::runtime {

RuntimeVisualQualitySettings runtime_visual_quality_settings(
    const RenderQualityTier tier
) noexcept {
    RuntimeVisualQualitySettings settings;
    settings.tier = tier == RenderQualityTier::automatic
        ? RenderQualityTier::medium
        : tier;
    switch (settings.tier) {
    case RenderQualityTier::low:
        settings.screen_space_ambient_occlusion = true;
        settings.prefer_ray_ambient_occlusion = false;
        settings.specular_occlusion = true;
        settings.ssao_slice_count = 2U;
        settings.ssao_step_count = 3U;
        settings.ssao_radius_meters = 0.70F;
        settings.ssao_intensity = 1.05F;
        settings.screen_space_reflections = false;
        settings.ssr_half_resolution = false;
        settings.ssr_step_count = 8U;
        settings.ssr_max_roughness = 0.28F;
        break;
    case RenderQualityTier::automatic:
    case RenderQualityTier::medium:
        settings.screen_space_ambient_occlusion = true;
        settings.prefer_ray_ambient_occlusion = false;
        settings.specular_occlusion = true;
        settings.ssao_slice_count = 3U;
        settings.ssao_step_count = 4U;
        settings.ssao_radius_meters = 0.85F;
        settings.ssao_intensity = 1.15F;
        settings.screen_space_reflections = false;
        settings.ssr_half_resolution = true;
        settings.ssr_step_count = 128U;
        settings.ssr_max_roughness = 0.42F;
        break;
    case RenderQualityTier::high:
        settings.screen_space_ambient_occlusion = true;
        settings.prefer_ray_ambient_occlusion = true;
        settings.specular_occlusion = true;
        settings.ssao_slice_count = 4U;
        settings.ssao_step_count = 6U;
        settings.ssao_radius_meters = 0.95F;
        settings.ssao_intensity = 1.10F;
        settings.screen_space_reflections = false;
        settings.ssr_half_resolution = false;
        settings.ssr_step_count = 160U;
        settings.ssr_max_roughness = 0.38F;
        break;
    case RenderQualityTier::ultra:
        settings.screen_space_ambient_occlusion = true;
        settings.prefer_ray_ambient_occlusion = true;
        settings.specular_occlusion = true;
        settings.ssao_slice_count = 4U;
        settings.ssao_step_count = 8U;
        settings.ssao_radius_meters = 1.05F;
        settings.ssao_intensity = 1.10F;
        settings.screen_space_reflections = false;
        settings.ssr_half_resolution = false;
        settings.ssr_step_count = 192U;
        settings.ssr_max_roughness = 0.36F;
        break;
    }
    return settings;
}

} // namespace vice::runtime
