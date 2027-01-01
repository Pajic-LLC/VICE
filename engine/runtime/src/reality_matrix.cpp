#include <vice/runtime/reality_matrix.hpp>

#include <algorithm>
#include <cmath>

namespace vice::runtime {
namespace {

[[nodiscard]] float clamp_finite(
    const float value,
    const float fallback,
    const float minimum,
    const float maximum
) noexcept {
    return std::isfinite(value) ? std::clamp(value, minimum, maximum) : fallback;
}

[[nodiscard]] float smoothstep(
    const float edge0,
    const float edge1,
    const float value
) noexcept {
    const float t = std::clamp((value - edge0) / (edge1 - edge0), 0.0F, 1.0F);
    return t * t * (3.0F - 2.0F * t);
}

} // namespace

bool runtime_reality_matrix_input_valid(
    const RuntimeRealityMatrixInput& input
) noexcept {
    return world::valid(input.clock) &&
        runtime_astronomy_settings_valid(input.astronomy) &&
        runtime_weather_sim_settings_valid(input.weather) &&
        planetary_atmosphere_profile_valid(input.atmosphere) &&
        std::isfinite(input.observer_altitude_m) &&
        input.observer_altitude_m >= -1'000.0F &&
        input.observer_altitude_m <= 1.0e7F &&
        input.quality <= RenderQualityTier::ultra;
}

RuntimeRealityMatrixFrame evaluate_runtime_reality_matrix(
    const RuntimeRealityMatrixInput& input
) noexcept {
    RuntimeRealityMatrixFrame frame{};
    frame.valid = runtime_reality_matrix_input_valid(input);

    const RuntimeAstronomySettings astronomy =
        runtime_astronomy_settings_valid(input.astronomy)
            ? input.astronomy : RuntimeAstronomySettings{};
    const RuntimeWeatherSimSettings weather_settings =
        runtime_weather_sim_settings_valid(input.weather)
            ? input.weather : RuntimeWeatherSimSettings{};
    const PlanetaryAtmosphereProfile atmosphere =
        planetary_atmosphere_profile_valid(input.atmosphere)
            ? input.atmosphere : PlanetaryAtmosphereProfile{};
    const RenderQualityTier quality =
        input.quality <= RenderQualityTier::ultra
            ? input.quality : RenderQualityTier::medium;
    const float observer_altitude = clamp_finite(
        input.observer_altitude_m, 0.0F, -1'000.0F, 1.0e7F
    );

    frame.world_ticks = input.clock.ticks;
    frame.unix_seconds = astronomy.epoch_unix_seconds +
        static_cast<double>(input.clock.ticks) /
            static_cast<double>(world::world_ticks_per_second);
    frame.observer_altitude_m = observer_altitude;

    // Astronomy, meteorology and all downstream derived quantities share the
    // exact same clock tick and observer settings.
    frame.celestial = evaluate_runtime_celestial_frame(
        input.clock.ticks, astronomy, observer_altitude
    );
    frame.meteorology = evaluate_runtime_weather_sim(
        input.clock.ticks, astronomy, weather_settings
    );
    frame.planets = evaluate_runtime_planets(frame.celestial);

    const RuntimeWeatherTransition steady_weather{
        .from = frame.meteorology.weather,
        .to = frame.meteorology.weather,
        .start_ticks = input.clock.ticks,
        .duration_ticks = 0U,
        .enabled = false,
    };
    frame.weather = make_runtime_weather_frame(steady_weather, input.clock);

    // Surface response is derived from the same meteorological sample. Water
    // systems can apply the wave estimate only where their water mask exists;
    // terrain and vegetation consume the moisture, snow, ice and runoff terms.
    const float temperature = frame.meteorology.temperature_c;
    const float humidity = std::clamp(frame.meteorology.relative_humidity, 0.0F, 1.0F);
    const float precipitation = std::max(frame.meteorology.weather.precipitation_mm_h, 0.0F);
    const float wetness = std::clamp(frame.meteorology.surface_wetness, 0.0F, 1.0F);
    const float freezing_fraction = 1.0F - smoothstep(-2.0F, 3.0F, temperature);
    frame.surface.snowfall_mm_h = precipitation * freezing_fraction;
    frame.surface.snow_cover_potential = smoothstep(
        0.15F, 4.0F, frame.surface.snowfall_mm_h
    ) * freezing_fraction;
    frame.surface.surface_ice_potential = (1.0F - smoothstep(-5.0F, 1.5F, temperature)) *
        (0.35F + 0.65F * wetness);
    frame.surface.soil_moisture = std::clamp(
        0.16F + 0.64F * wetness + 0.12F * humidity,
        0.0F, 1.0F
    );
    frame.surface.canopy_wetness = std::clamp(
        0.58F * wetness + 0.22F * humidity +
        0.20F * smoothstep(0.1F, 3.0F, precipitation),
        0.0F, 1.0F
    );
    frame.surface.vegetation_heat_stress = smoothstep(29.0F, 43.0F, temperature) *
        (1.0F - humidity) * (1.0F - frame.surface.soil_moisture);
    frame.surface.vegetation_moisture = std::clamp(
        0.18F + 0.62F * frame.surface.soil_moisture +
        0.12F * humidity - 0.22F * frame.surface.vegetation_heat_stress,
        0.0F, 1.0F
    );
    frame.surface.runoff_mm_h = precipitation *
        smoothstep(0.52F, 0.92F, frame.surface.soil_moisture);
    frame.surface.flood_potential = std::clamp(
        frame.surface.runoff_mm_h / 24.0F + 0.34F * wetness +
        0.18F * smoothstep(8.0F, 55.0F, precipitation),
        0.0F, 1.0F
    );
    const float wind_speed = std::max(frame.meteorology.wind_speed_m_s, 0.0F);
    const float fetch_factor = 0.35F + 0.65F *
        std::clamp(frame.meteorology.effective_coastal_factor, 0.0F, 1.0F);
    frame.surface.significant_wave_height_m = std::clamp(
        0.008F * wind_speed * wind_speed * fetch_factor,
        0.0F, 12.0F
    );
    frame.surface.dominant_wave_period_s = std::clamp(
        2.5F + 0.08F * wind_speed +
            1.6F * std::sqrt(frame.surface.significant_wave_height_m),
        2.0F, 18.0F
    );
    frame.surface.wave_direction_degrees = frame.meteorology.wind_direction_deg;

    frame.storm = evaluate_runtime_storm_frame(
        frame.unix_seconds,
        astronomy.observer_latitude_degrees,
        astronomy.observer_longitude_degrees,
        frame.meteorology,
        weather_settings.seed
    );

    // The atmospheric profile keeps its authored molecular composition while
    // aerosol extinction responds to the same meteorological turbidity.
    frame.atmosphere = atmosphere;
    frame.atmosphere.turbidity = std::clamp(
        atmosphere.turbidity * (0.75F + 1.5F * frame.weather.haze),
        0.05F,
        16.0F
    );

    const double planet_radius_m = std::max(astronomy.planetary_radius_m, 1'000.0);
    const double observer_radius_m = planet_radius_m + std::max(
        static_cast<double>(observer_altitude), 0.0
    );
    const float horizon_dip = static_cast<float>(std::acos(std::clamp(
        planet_radius_m / observer_radius_m, 0.0, 1.0
    )));
    frame.horizon_dip_radians = horizon_dip;
    frame.moonlight = evaluate_runtime_moonlight(
        frame.celestial,
        horizon_dip,
        frame.weather.direct_sun_transmittance,
        frame.weather.sky_ambient_factor
    );
    frame.quality_plan = planetary_atmosphere_tier_plan(quality);
    return frame;
}

} // namespace vice::runtime
