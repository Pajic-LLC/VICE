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
