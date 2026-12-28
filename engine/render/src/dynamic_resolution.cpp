#include <vice/render/dynamic_resolution.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>

namespace vice::render {
namespace {

[[nodiscard]] std::string lowercase_copy(const std::string_view text) {
    std::string result{text};
    for (char& character : result) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return result;
}

} // namespace

std::optional<float> parse_render_scale(const std::string_view text) noexcept {
    if (text.empty()) return std::nullopt;
    const auto lowered = lowercase_copy(text);
    if (lowered == "dynamic" || lowered == "auto" || lowered == "automatic") {
        return std::nullopt;
    }
    char* end = nullptr;
    const float value = std::strtof(lowered.c_str(), &end);
    if (end == lowered.c_str() || (end != nullptr && *end != '\0') || !std::isfinite(value)) {
        return std::nullopt;
    }
    if (value <= 0.0F || value > 1.0F) return std::nullopt;
    return value;
}

std::optional<RenderScaleMode> parse_render_scale_mode(const std::string_view text) noexcept {
    const auto lowered = lowercase_copy(text);
    if (lowered == "automatic" || lowered == "auto") return RenderScaleMode::automatic;
    if (lowered == "dynamic") return RenderScaleMode::dynamic;
    if (lowered == "fixed" || parse_render_scale(text).has_value()) return RenderScaleMode::fixed;
    return std::nullopt;
}

std::optional<UpscalerKind> parse_upscaler_kind(const std::string_view text) noexcept {
    const auto lowered = lowercase_copy(text);
    if (lowered == "automatic" || lowered == "auto") return UpscalerKind::automatic;
    if (lowered == "none" || lowered == "off") return UpscalerKind::none;
    if (lowered == "bilinear" || lowered == "linear") return UpscalerKind::bilinear;
    if (lowered == "spatial" || lowered == "metalfx" || lowered == "fsr") {
        return UpscalerKind::spatial;
    }
    if (lowered == "temporal" || lowered == "metalfx-temporal") return UpscalerKind::temporal;
    return std::nullopt;
}

float clamp_render_scale(const float scale, const float min_scale, const float max_scale) noexcept {
    const float lo = std::clamp(min_scale, 0.25F, 1.0F);
    const float hi = std::clamp(max_scale, lo, 1.0F);
    if (!std::isfinite(scale)) return hi;
    return std::clamp(scale, lo, hi);
}

std::uint32_t scaled_extent(const std::uint32_t extent, const float scale) noexcept {
    if (extent == 0U) return 0U;
    const float clamped = clamp_render_scale(scale, 0.25F, 1.0F);
    const auto scaled = static_cast<std::uint32_t>(std::lround(static_cast<double>(extent) * clamped));
    return std::max(1U, std::min(extent, scaled));
}

DynamicResolutionSettings default_dynamic_resolution_settings(
    const DeviceCapabilities& capabilities,
    const bool hardware_ray_tracing_quality
) noexcept {
    DynamicResolutionSettings settings{};
    settings.min_scale = default_dynamic_resolution_min_scale;
    settings.max_scale = default_dynamic_resolution_max_scale;
    settings.target_frame_seconds = default_dynamic_resolution_target_seconds;
    settings.upscaler = UpscalerKind::automatic;
    if (!hardware_ray_tracing_quality && !capabilities.hardware_ray_tracing) {
        settings.mode = RenderScaleMode::dynamic;
        settings.enabled = true;
        settings.fixed_scale = 1.0F;
        return settings;
    }
    settings.mode = RenderScaleMode::fixed;
    settings.enabled = false;
    settings.fixed_scale = 1.0F;
    return settings;
}

void DynamicResolutionController::configure(const DynamicResolutionSettings& settings) noexcept {
    settings_ = settings;
    settings_.min_scale = clamp_render_scale(settings.min_scale, 0.25F, 1.0F);
    settings_.max_scale = clamp_render_scale(settings.max_scale, settings_.min_scale, 1.0F);
    settings_.fixed_scale = clamp_render_scale(
        settings.fixed_scale,
        settings_.min_scale,
        settings_.max_scale
    );
    if (settings_.target_frame_seconds <= 0.0F || !std::isfinite(settings_.target_frame_seconds)) {
        settings_.target_frame_seconds = default_dynamic_resolution_target_seconds;
    }
    reset();
}

void DynamicResolutionController::reset() noexcept {
    state_ = {};
    if (settings_.mode == RenderScaleMode::dynamic && settings_.enabled) {
        state_.scale = settings_.max_scale;
    } else {
        state_.scale = settings_.fixed_scale;
    }
}

void DynamicResolutionController::update(const float frame_seconds) noexcept {
    if (settings_.mode != RenderScaleMode::dynamic || !settings_.enabled) {
        state_.scale = settings_.mode == RenderScaleMode::fixed
            ? settings_.fixed_scale
            : settings_.max_scale;
        state_.frames_below_target = 0;
        state_.frames_above_target = 0;
        return;
    }
    if (!std::isfinite(frame_seconds) || frame_seconds <= 0.0F) {
        return;
    }

    constexpr float decrease_ratio = 1.06F;
    constexpr float increase_ratio = 0.92F;
    constexpr std::uint32_t decrease_hysteresis = 2U;
    constexpr std::uint32_t increase_hysteresis = 8U;
    constexpr float scale_step = 0.05F;

    if (frame_seconds > settings_.target_frame_seconds * decrease_ratio) {
        ++state_.frames_above_target;
        state_.frames_below_target = 0;
        if (state_.frames_above_target >= decrease_hysteresis) {
            state_.scale = clamp_render_scale(
                state_.scale - scale_step,
                settings_.min_scale,
                settings_.max_scale
            );
            state_.frames_above_target = 0;
        }
        return;
    }

    if (frame_seconds < settings_.target_frame_seconds * increase_ratio) {
        ++state_.frames_below_target;
        state_.frames_above_target = 0;
        if (state_.frames_below_target >= increase_hysteresis) {
            state_.scale = clamp_render_scale(
                state_.scale + scale_step,
                settings_.min_scale,
                settings_.max_scale
            );
            state_.frames_below_target = 0;
        }
        return;
    }

    state_.frames_below_target = 0;
    state_.frames_above_target = 0;
}

std::uint32_t DynamicResolutionController::content_width(const std::uint32_t max_width) noexcept {
    state_.content_width = scaled_extent(max_width, state_.scale);
    return state_.content_width;
}

std::uint32_t DynamicResolutionController::content_height(
    const std::uint32_t max_height
) noexcept {
    state_.content_height = scaled_extent(max_height, state_.scale);
    return state_.content_height;
}

} // namespace vice::render
