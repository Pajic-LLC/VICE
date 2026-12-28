#pragma once

#include <cstdint>

namespace vice::runtime {

// Portable quality tiers. Medium is the non-RT outdoor default, including
// Apple M2 class devices that have no hardware ray tracing.
enum class RuntimeVisualQualityTier : std::uint8_t {
    low = 0,
    medium = 1,
    high = 2,
};

struct RuntimeVisualQualitySettings {
    RuntimeVisualQualityTier tier = RuntimeVisualQualityTier::medium;
    bool screen_space_ambient_occlusion = true;
    bool prefer_ray_ambient_occlusion = false;
    bool specular_occlusion = true;
    std::uint32_t ssao_slice_count = 3U;
    std::uint32_t ssao_step_count = 4U;
    float ssao_radius_meters = 0.85F;
    float ssao_intensity = 1.15F;
};

[[nodiscard]] RuntimeVisualQualitySettings runtime_visual_quality_settings(
    RuntimeVisualQualityTier tier
) noexcept;

[[nodiscard]] RuntimeVisualQualityTier runtime_default_visual_quality_tier(
    bool ray_tracing_supported
) noexcept;

} // namespace vice::runtime
