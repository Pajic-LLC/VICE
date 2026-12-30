#pragma once

#include <vice/runtime/render_quality.hpp>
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

// Engine-level weather input for the analytic cloud layer. The same values
// drive the visible sky clouds and their ground shadows. A later volumetric
// weather system is expected to feed this struct, with the analytic field
// remaining the low-cost fallback.
struct RuntimeCloudWeatherSettings {
    // 0 = clear sky, 1 = fully overcast.
    float coverage = 0.52F;
    // Optical thickness of the cloud layer. 1 = near-total sun occlusion.
    float density = 0.45F;
    float altitude_m = 1'800.0F;
    // World size of one base noise cell.
    float feature_size_m = 2'400.0F;
    float wind_speed_m_s = 11.5F;
    // Wind direction in the world XZ plane. Normalized when applied.
    float wind_direction_x = 0.8192319205190405F;
    float wind_direction_z = 0.5734623443633283F;
};

// The cloud noise hash repeats every 32 cells.
inline constexpr float runtime_cloud_noise_period_cells = 32.0F;

struct RuntimeCloudShadowFrame {
    float coverage = 0.0F;
    // Atmosphere fade times cloud density. Used directly as cloud opacity.
    float fade = 0.0F;
    float cloud_height_m = 1'800.0F;
    float noise_scale_per_metre = 1.0F / 2'400.0F;
    float wind_offset_x_m = 0.0F;
    float wind_offset_z_m = 0.0F;
    bool visible = false;
};

[[nodiscard]] constexpr RuntimeSunShadowQualitySettings runtime_sun_shadow_quality_settings(
    const RenderQualityTier tier
) noexcept {
    switch (tier) {
    case RenderQualityTier::low:
        return {0U, 9U, 1.5F, 0.0F, false};
    case RenderQualityTier::automatic:
    case RenderQualityTier::medium:
        return {4U, 4U, 2.0F, 8.0F, true};
    case RenderQualityTier::high:
        return {8U, 12U, 3.0F, 14.0F, true};
    case RenderQualityTier::ultra:
        return {12U, 16U, 4.0F, 20.0F, true};
    }
    return {};
}

// Blocker search radius in cascade texels. It must cover the widest penumbra
// the tier allows, otherwise outer penumbra pixels find no blocker and leak light.
[[nodiscard]] constexpr float runtime_sun_shadow_blocker_search_radius_texels(
    const RuntimeSunShadowQualitySettings& settings
) noexcept {
    return std::max(settings.blocker_search_radius_texels, settings.maximum_penumbra_radius_texels);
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

[[nodiscard]] inline bool runtime_cloud_weather_settings_valid(
    const RuntimeCloudWeatherSettings& settings
) noexcept {
    return std::isfinite(settings.coverage) && settings.coverage >= 0.0F &&
        settings.coverage <= 1.0F &&
        std::isfinite(settings.density) && settings.density >= 0.0F &&
        settings.density <= 1.0F &&
        std::isfinite(settings.altitude_m) &&
        std::isfinite(settings.feature_size_m) && settings.feature_size_m > 0.0F &&
        std::isfinite(settings.wind_speed_m_s) &&
        std::isfinite(settings.wind_direction_x) &&
        std::isfinite(settings.wind_direction_z);
}

namespace detail {

[[nodiscard]] inline float runtime_cloud_smoothstep(
    const float edge0,
    const float edge1,
    const float value
) noexcept {
    const float t = std::clamp((value - edge0) / (edge1 - edge0), 0.0F, 1.0F);
    return t * t * (3.0F - 2.0F * t);
}

} // namespace detail

// Mirrors vice_cloud_density coverage shaping in the sky and GPU PBR shaders.
// coverage 0 puts the threshold above the noise maximum (clear), coverage 1
// puts it below the noise minimum (overcast).
[[nodiscard]] inline float runtime_cloud_coverage_threshold(const float coverage) noexcept {
    const float shaped = std::pow(std::clamp(coverage, 0.0F, 1.0F), 1.6F);
    return 1.0F - shaped;
}

[[nodiscard]] inline float runtime_cloud_density_from_noise(
    const float noise,
    const float coverage
) noexcept {
    const float threshold = runtime_cloud_coverage_threshold(coverage);
    return detail::runtime_cloud_smoothstep(threshold - 0.05F, threshold + 0.05F, noise);
}

[[nodiscard]] inline RuntimeCloudShadowFrame make_runtime_cloud_shadow_frame(
    const world::WorldClock clock,
    const float atmospheric_fade,
    const RuntimeCloudWeatherSettings& weather,
    const bool tier_clouds_enabled
) noexcept {
    constexpr double ticks_per_second =
        static_cast<double>(world::world_ticks_per_second);
    const RuntimeCloudWeatherSettings defaults{};

    const float feature_size = std::isfinite(weather.feature_size_m) && weather.feature_size_m > 0.0F
        ? weather.feature_size_m : defaults.feature_size_m;
    const double wrap_distance_metres =
        static_cast<double>(runtime_cloud_noise_period_cells) * static_cast<double>(feature_size);
    const double wind_speed = std::isfinite(weather.wind_speed_m_s)
        ? static_cast<double>(weather.wind_speed_m_s) : 0.0;
    double wind_x = std::isfinite(weather.wind_direction_x)
        ? static_cast<double>(weather.wind_direction_x) : 0.0;
    double wind_z = std::isfinite(weather.wind_direction_z)
        ? static_cast<double>(weather.wind_direction_z) : 0.0;
    const double wind_length = std::sqrt(wind_x * wind_x + wind_z * wind_z);
    if (wind_length > 1.0e-6) {
        wind_x /= wind_length;
        wind_z /= wind_length;
    } else {
        wind_x = 0.0;
        wind_z = 0.0;
    }

    const double simulation_seconds = static_cast<double>(clock.ticks) / ticks_per_second;
    double travelled = std::fmod(simulation_seconds * wind_speed, wrap_distance_metres);
    if (travelled < 0.0) travelled += wrap_distance_metres;

    const float safe_coverage = std::clamp(
        std::isfinite(weather.coverage) ? weather.coverage : 0.0F, 0.0F, 1.0F
    );
    const float safe_density = std::clamp(
        std::isfinite(weather.density) ? weather.density : 0.0F, 0.0F, 1.0F
    );
    const float safe_fade = std::clamp(
        std::isfinite(atmospheric_fade) ? atmospheric_fade : 0.0F, 0.0F, 1.0F
    );
    const float altitude = std::isfinite(weather.altitude_m)
        ? weather.altitude_m : defaults.altitude_m;
    const float opacity = safe_density * safe_fade;
    return RuntimeCloudShadowFrame{
        .coverage = safe_coverage,
        .fade = tier_clouds_enabled ? opacity : 0.0F,
        .cloud_height_m = altitude,
        .noise_scale_per_metre = 1.0F / feature_size,
        .wind_offset_x_m = static_cast<float>(travelled * wind_x),
        .wind_offset_z_m = static_cast<float>(travelled * wind_z),
        .visible = tier_clouds_enabled && opacity > 0.001F && safe_coverage > 0.0F,
    };
}

} // namespace vice::runtime
