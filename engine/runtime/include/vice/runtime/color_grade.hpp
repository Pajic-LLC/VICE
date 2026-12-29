#pragma once

#include <vice/math/math.hpp>

namespace vice::runtime {

// Engine-owned display grade applied in linear HDR before the filmic curve.
// Temperature is warm-positive. Tint is magenta-positive. A 3D LUT hook is
// reserved: lut_enabled stays false until a cooked LUT binding lands.
struct RuntimeColorGradeSettings {
    float contrast = 1.06F;
    float saturation = 0.94F;
    float temperature = 0.035F;
    float tint = 0.0F;
    math::Vec3 lift{0.0F, 0.0F, 0.0F};
    math::Vec3 gamma{1.0F, 1.0F, 1.0F};
    math::Vec3 gain{1.0F, 1.0F, 1.0F};
    bool lut_enabled = false;
};

inline constexpr float runtime_default_bloom_threshold = 1.35F;
inline constexpr float runtime_default_bloom_soft_knee = 0.40F;
inline constexpr float runtime_default_bloom_strength = 0.05F;
inline constexpr float runtime_default_vignette_intensity = 0.10F;

[[nodiscard]] RuntimeColorGradeSettings default_runtime_color_grade() noexcept;

[[nodiscard]] bool runtime_color_grade_settings_valid(
    const RuntimeColorGradeSettings& settings
) noexcept;

[[nodiscard]] math::Vec3 apply_runtime_color_grade(
    math::Vec3 linear_hdr,
    const RuntimeColorGradeSettings& settings
) noexcept;

// Tuned ACES fitted curve with highlight desaturation. Output is linear
// display referred in [0, 1] and still needs the piecewise sRGB OETF.
[[nodiscard]] math::Vec3 apply_runtime_filmic_tonemap(math::Vec3 linear_hdr) noexcept;

[[nodiscard]] float runtime_linear_to_srgb_channel(float value) noexcept;

} // namespace vice::runtime
