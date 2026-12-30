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
        settings.screen_space_diffuse_gi_rays = 0U;
        settings.screen_space_diffuse_gi_steps = 16U;
        settings.screen_space_diffuse_gi_max_distance = 10.0F;
        settings.screen_space_diffuse_gi_history_weight = 0.0F;
        settings.screen_space_diffuse_gi_depth_tolerance = 0.03F;
        settings.screen_space_diffuse_gi_half_resolution = true;
        settings.volumetric_clouds = false;
        settings.cloud_resolution_scale = 1U;
        settings.cloud_view_steps = 0U;
        settings.cloud_light_steps = 0U;
        settings.cloud_history_weight = 0.0F;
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
        settings.screen_space_diffuse_gi_rays = 2U;
        settings.screen_space_diffuse_gi_steps = 32U;
        settings.screen_space_diffuse_gi_max_distance = 20.0F;
        settings.screen_space_diffuse_gi_history_weight = 0.90F;
        settings.screen_space_diffuse_gi_depth_tolerance = 0.03F;
        settings.screen_space_diffuse_gi_half_resolution = true;
        settings.volumetric_clouds = true;
        settings.cloud_resolution_scale = 4U;
        settings.cloud_view_steps = 12U;
        settings.cloud_light_steps = 2U;
        settings.cloud_history_weight = 0.88F;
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
        settings.screen_space_diffuse_gi_rays = 4U;
        settings.screen_space_diffuse_gi_steps = 56U;
        settings.screen_space_diffuse_gi_max_distance = 32.0F;
        settings.screen_space_diffuse_gi_history_weight = 0.94F;
        settings.screen_space_diffuse_gi_depth_tolerance = 0.025F;
        settings.screen_space_diffuse_gi_half_resolution = false;
        settings.volumetric_clouds = true;
        settings.cloud_resolution_scale = 2U;
        settings.cloud_view_steps = 32U;
        settings.cloud_light_steps = 5U;
        settings.cloud_history_weight = 0.92F;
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
        settings.screen_space_diffuse_gi_rays = 8U;
        settings.screen_space_diffuse_gi_steps = 80U;
        settings.screen_space_diffuse_gi_max_distance = 48.0F;
        settings.screen_space_diffuse_gi_history_weight = 0.96F;
        settings.screen_space_diffuse_gi_depth_tolerance = 0.02F;
        settings.screen_space_diffuse_gi_half_resolution = false;
        settings.volumetric_clouds = true;
        settings.cloud_resolution_scale = 1U;
        settings.cloud_view_steps = 48U;
        settings.cloud_light_steps = 8U;
        settings.cloud_history_weight = 0.95F;
        break;
    }
    return settings;
}

} // namespace vice::runtime
