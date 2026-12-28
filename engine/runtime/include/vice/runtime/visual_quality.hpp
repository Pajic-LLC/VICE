#pragma once

#include <vice/runtime/render_quality.hpp>

#include <cstdint>

namespace vice::runtime {

// SSAO and contact-occlusion knobs derived from the runtime quality tier.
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
};

[[nodiscard]] RuntimeVisualQualitySettings runtime_visual_quality_settings(
    RenderQualityTier tier
) noexcept;

} // namespace vice::runtime
