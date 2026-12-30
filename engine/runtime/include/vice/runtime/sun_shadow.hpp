#pragma once

#include <vice/runtime/render_quality.hpp>
#include <vice/render/constant_ring.hpp>
#include <vice/world/clock.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vice::runtime {

struct RuntimeSunShadowQualitySettings {
    std::uint32_t blocker_search_samples = 0U;
    std::uint32_t filter_samples = 9U;
    float blocker_search_radius_texels = 1.5F;
    float maximum_penumbra_radius_texels = 0.0F;
    bool cloud_shadows = false;
};

struct RuntimeCloudShadowFrame {
    float coverage = 0.0F;
    float fade = 0.0F;
    float cloud_height_m = 1'800.0F;
    float noise_scale_per_metre = 1.0F / 2'400.0F;
    float wind_offset_x_m = 0.0F;
    float wind_offset_z_m = 0.0F;
};

[[nodiscard]] constexpr RuntimeSunShadowQualitySettings runtime_sun_shadow_quality_settings(
    const RenderQualityTier tier
) noexcept {
    switch (tier) {
    case RenderQualityTier::low:
        return {0U, 9U, 1.5F, 0.0F, false};
    case RenderQualityTier::automatic:
    case RenderQualityTier::medium:
        return {4U, 6U, 2.0F, 8.0F, true};
    case RenderQualityTier::high:
        return {8U, 12U, 3.0F, 14.0F, true};
    case RenderQualityTier::ultra:
        return {12U, 16U, 4.0F, 20.0F, true};
    }
    return {};
}

[[nodiscard]] inline float runtime_sun_shadow_penumbra_radius_metres(
    const float blocker_receiver_distance_metres,
    const float sun_angular_radius_radians
) noexcept {
    if (!std::isfinite(blocker_receiver_distance_metres) ||
        !std::isfinite(sun_angular_radius_radians) ||
        blocker_receiver_distance_metres <= 0.0F ||
        sun_angular_radius_radians <= 0.0F ||
        sun_angular_radius_radians >= 1.55F) {
        return 0.0F;
    }
    return blocker_receiver_distance_metres * std::tan(sun_angular_radius_radians);
}

[[nodiscard]] inline float runtime_sun_shadow_penumbra_radius_texels(
    const float blocker_receiver_distance_metres,
    const float sun_angular_radius_radians,
    const float shadow_texel_size_metres
) noexcept {
    if (!std::isfinite(shadow_texel_size_metres) || shadow_texel_size_metres <= 0.0F) {
        return 0.0F;
    }
    return runtime_sun_shadow_penumbra_radius_metres(
        blocker_receiver_distance_metres, sun_angular_radius_radians
    ) / shadow_texel_size_metres;
}

[[nodiscard]] inline RuntimeCloudShadowFrame make_runtime_cloud_shadow_frame(
    const world::WorldClock clock,
    const float atmospheric_fade,
    const float coverage = 0.52F
) noexcept {
    constexpr double ticks_per_second =
        static_cast<double>(world::world_ticks_per_second);
    constexpr double wind_speed_metres_per_second = 11.5;
    constexpr double wind_x = 0.8192319205190405;
    constexpr double wind_z = 0.5734623443633283;
    constexpr double wrap_distance_metres = 65'536.0;

    const double simulation_seconds = static_cast<double>(clock.ticks) / ticks_per_second;
    const double travelled = std::fmod(
        simulation_seconds * wind_speed_metres_per_second,
        wrap_distance_metres
    );
    const float safe_coverage = std::clamp(
        std::isfinite(coverage) ? coverage : 0.0F, 0.0F, 1.0F
    );
    const float safe_fade = std::clamp(
        std::isfinite(atmospheric_fade) ? atmospheric_fade : 0.0F, 0.0F, 1.0F
    );
    return RuntimeCloudShadowFrame{
        .coverage = safe_coverage,
        .fade = safe_coverage * safe_fade,
        .cloud_height_m = 1'800.0F,
        .noise_scale_per_metre = 1.0F / 2'400.0F,
        .wind_offset_x_m = static_cast<float>(travelled * wind_x),
        .wind_offset_z_m = static_cast<float>(travelled * wind_z),
    };
}

[[nodiscard]] inline bool runtime_sun_shadow_ring_slot_matches(
    const std::uint64_t frame_index,
    const std::uint32_t slot
) noexcept {
    return slot < render::max_frames_in_flight &&
        slot == render::frame_upload_slot_for_index(frame_index);
}

} // namespace vice::runtime
