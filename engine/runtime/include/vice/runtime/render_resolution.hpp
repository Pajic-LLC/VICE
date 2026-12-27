#pragma once

#include <vice/platform/types.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string_view>

namespace vice::runtime {

// A scene pixel budget, not a window size, display mode, or quality preset.
// Native preserves the owner's actual drawable and all other render settings.
enum class RenderResolution { native, p720, p1080 };

[[nodiscard]] constexpr std::string_view render_resolution_name(RenderResolution mode) noexcept {
    switch (mode) {
    case RenderResolution::p720: return "720p";
    case RenderResolution::p1080: return "1080p";
    default: return "native";
    }
}

[[nodiscard]] constexpr std::optional<RenderResolution> parse_render_resolution(
    std::string_view name
) noexcept {
    if (name == "720p") return RenderResolution::p720;
    if (name == "1080p") return RenderResolution::p1080;
    if (name == "native") return RenderResolution::native;
    return std::nullopt;
}

// Fit the actual drawable inside the chosen landscape pixel box, never
// supersampling a smaller window. Keep logical dimensions and backing scale
// untouched; only the scene targets use this result. The camera and final
// presentation keep the exact drawable aspect, so rounding does not warp the
// image. One constrained side is exact; the other rounds to the nearest pixel.
// 64-bit products also handle the full WindowMetrics integer domain.
[[nodiscard]] constexpr platform::WindowMetrics runtime_render_extent(
    platform::WindowMetrics output, RenderResolution mode
) noexcept {
    const auto w = output.drawable_width;
    const auto h = output.drawable_height;
    if ((mode != RenderResolution::p720 && mode != RenderResolution::p1080) ||
        w == 0U || h == 0U) return output;

    const auto max_w = mode == RenderResolution::p720 ? 1280U : 1920U;
    const auto max_h = mode == RenderResolution::p720 ? 720U : 1080U;
    if (w <= max_w && h <= max_h) return output;

    const auto rounded_ratio = [](std::uint32_t v, std::uint32_t numerator,
                                  std::uint32_t denominator) constexpr {
        return static_cast<std::uint32_t>(
            (std::uint64_t{v} * numerator + denominator / 2U) / denominator);
    };
    if (std::uint64_t{w} * max_h >= std::uint64_t{h} * max_w) {
        output.drawable_width = max_w;
        output.drawable_height = std::clamp(rounded_ratio(h, max_w, w), 1U, max_h);
    } else {
        output.drawable_width = std::clamp(rounded_ratio(w, max_h, h), 1U, max_w);
        output.drawable_height = max_h;
    }
    return output;
}

} // namespace vice::runtime
