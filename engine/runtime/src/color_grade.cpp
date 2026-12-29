#include <vice/runtime/color_grade.hpp>

#include <algorithm>
#include <cmath>

namespace vice::runtime {
namespace {

[[nodiscard]] float finite_or(const float value, const float fallback) noexcept {
    return std::isfinite(value) ? value : fallback;
}

[[nodiscard]] math::Vec3 finite_vec(const math::Vec3 value, const math::Vec3 fallback) noexcept {
    return {
        finite_or(value.x, fallback.x),
        finite_or(value.y, fallback.y),
        finite_or(value.z, fallback.z),
    };
}

[[nodiscard]] float luminance(const math::Vec3 value) noexcept {
    return value.x * 0.2126F + value.y * 0.7152F + value.z * 0.0722F;
}

[[nodiscard]] float aces_fitted_channel(const float color) noexcept {
    constexpr float a = 2.51F;
    constexpr float b = 0.03F;
    constexpr float c = 2.43F;
    constexpr float d = 0.59F;
    constexpr float e = 0.14F;
    const float mapped = (color * (a * color + b)) / (color * (c * color + d) + e);
    return std::clamp(mapped, 0.0F, 1.0F);
}

} // namespace

RuntimeColorGradeSettings default_runtime_color_grade() noexcept {
    return {};
}

bool runtime_color_grade_settings_valid(const RuntimeColorGradeSettings& settings) noexcept {
    const auto finite_channel = [](const float value) {
        return std::isfinite(value);
    };
    return finite_channel(settings.contrast) && settings.contrast >= 0.0F &&
        finite_channel(settings.saturation) && settings.saturation >= 0.0F &&
        finite_channel(settings.temperature) && finite_channel(settings.tint) &&
        finite_channel(settings.lift.x) && finite_channel(settings.lift.y) &&
        finite_channel(settings.lift.z) &&
        finite_channel(settings.gamma.x) && settings.gamma.x > 0.0F &&
        finite_channel(settings.gamma.y) && settings.gamma.y > 0.0F &&
        finite_channel(settings.gamma.z) && settings.gamma.z > 0.0F &&
        finite_channel(settings.gain.x) && settings.gain.x >= 0.0F &&
        finite_channel(settings.gain.y) && settings.gain.y >= 0.0F &&
        finite_channel(settings.gain.z) && settings.gain.z >= 0.0F;
}

math::Vec3 apply_runtime_color_grade(
    math::Vec3 linear_hdr,
    const RuntimeColorGradeSettings& settings
) noexcept {
    linear_hdr = {
        std::max(finite_or(linear_hdr.x, 0.0F), 0.0F),
        std::max(finite_or(linear_hdr.y, 0.0F), 0.0F),
        std::max(finite_or(linear_hdr.z, 0.0F), 0.0F),
    };
    const auto grade = runtime_color_grade_settings_valid(settings)
        ? settings
        : default_runtime_color_grade();

    const float temperature = std::clamp(grade.temperature, -1.0F, 1.0F);
    const float tint = std::clamp(grade.tint, -1.0F, 1.0F);
    linear_hdr.x *= 1.0F + temperature * 0.18F + tint * 0.06F;
    linear_hdr.y *= 1.0F - tint * 0.12F;
    linear_hdr.z *= 1.0F - temperature * 0.18F + tint * 0.06F;

    const math::Vec3 lift = finite_vec(grade.lift, {});
    const math::Vec3 gamma = finite_vec(grade.gamma, {1.0F, 1.0F, 1.0F});
    const math::Vec3 gain = finite_vec(grade.gain, {1.0F, 1.0F, 1.0F});
    linear_hdr.x = std::pow(std::max(linear_hdr.x * gain.x + lift.x, 0.0F), 1.0F / gamma.x);
    linear_hdr.y = std::pow(std::max(linear_hdr.y * gain.y + lift.y, 0.0F), 1.0F / gamma.y);
    linear_hdr.z = std::pow(std::max(linear_hdr.z * gain.z + lift.z, 0.0F), 1.0F / gamma.z);

    constexpr float pivot = 0.18F;
    linear_hdr.x = (linear_hdr.x - pivot) * grade.contrast + pivot;
    linear_hdr.y = (linear_hdr.y - pivot) * grade.contrast + pivot;
    linear_hdr.z = (linear_hdr.z - pivot) * grade.contrast + pivot;
    linear_hdr = {
        std::max(linear_hdr.x, 0.0F),
        std::max(linear_hdr.y, 0.0F),
        std::max(linear_hdr.z, 0.0F),
    };

    const float luma = luminance(linear_hdr);
    linear_hdr.x = luma + (linear_hdr.x - luma) * grade.saturation;
    linear_hdr.y = luma + (linear_hdr.y - luma) * grade.saturation;
    linear_hdr.z = luma + (linear_hdr.z - luma) * grade.saturation;
    return {
        std::max(linear_hdr.x, 0.0F),
        std::max(linear_hdr.y, 0.0F),
        std::max(linear_hdr.z, 0.0F),
    };
}

math::Vec3 apply_runtime_filmic_tonemap(math::Vec3 linear_hdr) noexcept {
    linear_hdr = {
        std::max(finite_or(linear_hdr.x, 0.0F), 0.0F),
        std::max(finite_or(linear_hdr.y, 0.0F), 0.0F),
        std::max(finite_or(linear_hdr.z, 0.0F), 0.0F),
    };
    math::Vec3 mapped{
        aces_fitted_channel(linear_hdr.x),
        aces_fitted_channel(linear_hdr.y),
        aces_fitted_channel(linear_hdr.z),
    };
    const float luma = luminance(mapped);
    const float highlight = std::clamp((luma - 0.65F) / 0.35F, 0.0F, 1.0F);
    const float desaturate = highlight * highlight * (3.0F - 2.0F * highlight) * 0.42F;
    mapped.x = luma + (mapped.x - luma) * (1.0F - desaturate);
    mapped.y = luma + (mapped.y - luma) * (1.0F - desaturate);
    mapped.z = luma + (mapped.z - luma) * (1.0F - desaturate);
    return {
        std::clamp(mapped.x, 0.0F, 1.0F),
        std::clamp(mapped.y, 0.0F, 1.0F),
        std::clamp(mapped.z, 0.0F, 1.0F),
    };
}

float runtime_linear_to_srgb_channel(const float value) noexcept {
    const float encoded = std::clamp(finite_or(value, 0.0F), 0.0F, 1.0F);
    return encoded <= 0.0031308F
        ? encoded * 12.92F
        : 1.055F * std::pow(encoded, 1.0F / 2.4F) - 0.055F;
}

} // namespace vice::runtime
