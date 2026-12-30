#pragma once

#include <vice/runtime/render_quality.hpp>

#include <cstdint>

namespace vice::runtime {

// Screen-space AO, reflections, and diffuse-GI budgets derived from the runtime quality tier.
// Tier identity stays on RenderQualityTier from ADR 0041.
struct RuntimeVisualQualitySettings {
    RenderQualityTier tier = RenderQualityTier::medium;
    bool screen_space_ambient_occlusion = true;
    bool prefer_ray_ambient_occlusion = false;
    bool specular_occlusion = true;
    std::uint32_t ssao_slice_count = 3U;
    std::uint32_t ssao_step_count = 4U;
    float ssao_radius_meters = 0.85F;
    float ssao_intensity = 1.15F;
    bool screen_space_reflections = false;
    bool ssr_half_resolution = false;
    std::uint32_t ssr_step_count = 16U;
    float ssr_max_roughness = 0.42F;
    std::uint32_t screen_space_diffuse_gi_rays = 2U;
    std::uint32_t screen_space_diffuse_gi_steps = 32U;
    float screen_space_diffuse_gi_max_distance = 20.0F;
    float screen_space_diffuse_gi_history_weight = 0.90F;
    float screen_space_diffuse_gi_depth_tolerance = 0.03F;
    bool screen_space_diffuse_gi_half_resolution = true;
    bool volumetric_clouds = true;
    std::uint32_t cloud_resolution_scale = 4U;
    std::uint32_t cloud_view_steps = 16U;
    std::uint32_t cloud_light_steps = 3U;
    float cloud_history_weight = 0.88F;
};

[[nodiscard]] RuntimeVisualQualitySettings runtime_visual_quality_settings(
    RenderQualityTier tier
) noexcept;

} // namespace vice::runtime
