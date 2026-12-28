#pragma once

#include <vice/render/rhi.hpp>

#include <cstdint>
#include <optional>
#include <string_view>

namespace vice::render {

inline constexpr std::uint32_t max_frames_in_flight = 3U;
inline constexpr float default_dynamic_resolution_min_scale = 0.67F;
inline constexpr float default_dynamic_resolution_max_scale = 1.0F;
inline constexpr float default_dynamic_resolution_target_seconds = 1.0F / 60.0F;

enum class RenderScaleMode : std::uint8_t {
    automatic = 0,
    fixed = 1,
    dynamic = 2,
};

enum class UpscalerKind : std::uint8_t {
    automatic = 0,
    none = 1,
    bilinear = 2,
    spatial = 3,
    temporal = 4,
};

struct DynamicResolutionSettings {
    RenderScaleMode mode = RenderScaleMode::automatic;
    UpscalerKind upscaler = UpscalerKind::automatic;
    float min_scale = default_dynamic_resolution_min_scale;
    float max_scale = default_dynamic_resolution_max_scale;
    float fixed_scale = 1.0F;
    float target_frame_seconds = default_dynamic_resolution_target_seconds;
    bool enabled = false;
};

struct DynamicResolutionState {
    float scale = 1.0F;
    std::uint32_t content_width = 0;
    std::uint32_t content_height = 0;
    std::uint32_t frames_below_target = 0;
    std::uint32_t frames_above_target = 0;
};

[[nodiscard]] constexpr std::string_view render_scale_mode_name(
    const RenderScaleMode mode
) noexcept {
    switch (mode) {
    case RenderScaleMode::automatic: return "automatic";
    case RenderScaleMode::fixed: return "fixed";
    case RenderScaleMode::dynamic: return "dynamic";
    }
    return "unknown";
}

[[nodiscard]] constexpr std::string_view upscaler_kind_name(const UpscalerKind kind) noexcept {
    switch (kind) {
    case UpscalerKind::automatic: return "automatic";
    case UpscalerKind::none: return "none";
    case UpscalerKind::bilinear: return "bilinear";
    case UpscalerKind::spatial: return "spatial";
    case UpscalerKind::temporal: return "temporal";
    }
    return "unknown";
}

[[nodiscard]] std::optional<float> parse_render_scale(std::string_view text) noexcept;
[[nodiscard]] std::optional<RenderScaleMode> parse_render_scale_mode(
    std::string_view text
) noexcept;
[[nodiscard]] std::optional<UpscalerKind> parse_upscaler_kind(std::string_view text) noexcept;

[[nodiscard]] float clamp_render_scale(
    float scale,
    float min_scale,
    float max_scale
) noexcept;

[[nodiscard]] std::uint32_t scaled_extent(std::uint32_t extent, float scale) noexcept;

[[nodiscard]] DynamicResolutionSettings default_dynamic_resolution_settings(
    const DeviceCapabilities& capabilities,
    bool hardware_ray_tracing_quality
) noexcept;

class DynamicResolutionController {
public:
    void configure(const DynamicResolutionSettings& settings) noexcept;
    void reset() noexcept;
    void update(float frame_seconds) noexcept;

    [[nodiscard]] const DynamicResolutionSettings& settings() const noexcept {
        return settings_;
    }
    [[nodiscard]] const DynamicResolutionState& state() const noexcept { return state_; }
    [[nodiscard]] float scale() const noexcept { return state_.scale; }
    [[nodiscard]] std::uint32_t content_width(std::uint32_t max_width) noexcept;
    [[nodiscard]] std::uint32_t content_height(std::uint32_t max_height) noexcept;

private:
    DynamicResolutionSettings settings_{};
    DynamicResolutionState state_{};
};

} // namespace vice::render
