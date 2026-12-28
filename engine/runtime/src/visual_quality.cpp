#include <vice/runtime/visual_quality.hpp>

namespace vice::runtime {

RuntimeVisualQualitySettings runtime_visual_quality_settings(
    const RuntimeVisualQualityTier tier
) noexcept {
    RuntimeVisualQualitySettings settings;
    settings.tier = tier;
    switch (tier) {
    case RuntimeVisualQualityTier::low:
        settings.screen_space_ambient_occlusion = true;
        settings.prefer_ray_ambient_occlusion = false;
        settings.specular_occlusion = true;
        settings.ssao_slice_count = 2U;
        settings.ssao_step_count = 3U;
        settings.ssao_radius_meters = 0.70F;
        settings.ssao_intensity = 1.05F;
        break;
    case RuntimeVisualQualityTier::medium:
        settings.screen_space_ambient_occlusion = true;
        settings.prefer_ray_ambient_occlusion = false;
        settings.specular_occlusion = true;
        settings.ssao_slice_count = 3U;
        settings.ssao_step_count = 4U;
        settings.ssao_radius_meters = 0.85F;
        settings.ssao_intensity = 1.15F;
        break;
    case RuntimeVisualQualityTier::high:
        settings.screen_space_ambient_occlusion = true;
        settings.prefer_ray_ambient_occlusion = true;
        settings.specular_occlusion = true;
        settings.ssao_slice_count = 4U;
        settings.ssao_step_count = 6U;
        settings.ssao_radius_meters = 0.95F;
        settings.ssao_intensity = 1.10F;
        break;
    }
    return settings;
}

RuntimeVisualQualityTier runtime_default_visual_quality_tier(
    const bool ray_tracing_supported
) noexcept {
    return ray_tracing_supported
        ? RuntimeVisualQualityTier::high
        : RuntimeVisualQualityTier::medium;
}

} // namespace vice::runtime
