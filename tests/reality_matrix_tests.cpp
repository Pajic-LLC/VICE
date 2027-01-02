#include <vice/runtime/reality_matrix.hpp>

#include <algorithm>
#include <array>

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>

#define CHECK(c) do { if (!(c)) { std::cerr << "reality_matrix_tests failed line " << __LINE__ << ": " #c << '\n'; return __LINE__; } } while (false)

int main() {
    using namespace vice::runtime;

    RuntimeRealityMatrixInput input{};
    input.clock.ticks = 12'345'000'000ULL;
    input.astronomy.epoch_unix_seconds = 1'752'588'000.0;
    input.astronomy.observer_latitude_degrees = 25.77;
    input.astronomy.observer_longitude_degrees = -80.19;
    input.weather.seed = 0xA11CEULL;
    input.weather.coastal_factor = 0.92F;
    input.observer_altitude_m = 12.0F;
    input.quality = RenderQualityTier::medium;

    CHECK(runtime_reality_matrix_input_valid(input));
    const auto a = evaluate_runtime_reality_matrix(input);
    const auto b = evaluate_runtime_reality_matrix(input);

    CHECK(a.valid && b.valid);
    CHECK(a.world_ticks == input.clock.ticks);
    CHECK(a.unix_seconds == b.unix_seconds);
    CHECK(a.celestial.julian_day == b.celestial.julian_day);
    CHECK(a.celestial.sun_direction.x == b.celestial.sun_direction.x);
    CHECK(a.celestial.sun_direction.y == b.celestial.sun_direction.y);
    CHECK(a.celestial.moon_direction.z == b.celestial.moon_direction.z);
    CHECK(a.meteorology.temperature_c == b.meteorology.temperature_c);
    CHECK(a.meteorology.pressure_hpa == b.meteorology.pressure_hpa);
    CHECK(a.meteorology.weather.turbidity == b.meteorology.weather.turbidity);
    CHECK(a.planets.planets[0].apparent_magnitude == b.planets.planets[0].apparent_magnitude);

    CHECK(runtime_weather_state_valid(a.weather.state));
    CHECK(a.weather.direct_sun_transmittance >= 0.0F &&
        a.weather.direct_sun_transmittance <= 1.0F);
    CHECK(a.weather.sky_ambient_factor >= 0.0F &&
        a.weather.sky_ambient_factor <= 1.0F);
    CHECK(a.weather.haze >= 0.0F && a.weather.haze <= 1.0F);
    CHECK(a.atmosphere.turbidity >= 0.05F && a.atmosphere.turbidity <= 16.0F);
    CHECK(a.quality_plan.cloud_view_steps == 12U);
    CHECK(a.horizon_dip_radians > 0.0F);
    CHECK(a.horizon_dip_radians < 0.01F);
    CHECK(a.moonlight.direction.x == a.celestial.moon_direction.x);
    CHECK(a.surface.soil_moisture >= 0.0F && a.surface.soil_moisture <= 1.0F);
    CHECK(a.surface.canopy_wetness >= 0.0F && a.surface.canopy_wetness <= 1.0F);
    CHECK(a.surface.vegetation_moisture >= 0.0F && a.surface.vegetation_moisture <= 1.0F);
    CHECK(a.surface.vegetation_heat_stress >= 0.0F && a.surface.vegetation_heat_stress <= 1.0F);
    CHECK(a.surface.snowfall_mm_h >= 0.0F);
    CHECK(a.surface.snow_cover_potential >= 0.0F && a.surface.snow_cover_potential <= 1.0F);
    CHECK(a.surface.surface_ice_potential >= 0.0F && a.surface.surface_ice_potential <= 1.0F);
    CHECK(a.surface.runoff_mm_h >= 0.0F);
    CHECK(std::isfinite(a.surface.astronomical_tide_height_m));
    CHECK(std::abs(a.surface.astronomical_tide_height_m) <= 0.53F);
    CHECK(a.surface.flood_potential >= 0.0F && a.surface.flood_potential <= 1.0F);
    CHECK(a.surface.significant_wave_height_m >= 0.0F &&
        a.surface.significant_wave_height_m <= 12.0F);
    CHECK(a.surface.dominant_wave_period_s >= 2.0F &&
        a.surface.dominant_wave_period_s <= 18.0F);
    CHECK(a.surface.wave_direction_degrees == a.meteorology.wind_direction_deg);

    // Persistent hydrology integrates only WorldClock deltas and is replayable
    // when reset before a backward time seek.
    RuntimeSurfaceStateIntegrator surface_integrator{};
    RuntimeSurfaceEnvironmentFrame wet_surface{};
    wet_surface.canopy_wetness = 0.8F;
    wet_surface.snowfall_mm_h = 4.0F;
    wet_surface.runoff_mm_h = 8.0F;
    RuntimeWeatherSimState cold_wet = a.meteorology;
    cold_wet.temperature_c = -8.0F;
    cold_wet.relative_humidity = 0.9F;
    cold_wet.surface_wetness = 0.8F;
    cold_wet.weather.precipitation_mm_h = 4.0F;
    advance_runtime_surface_state(surface_integrator, 0U, cold_wet, wet_surface);
    advance_runtime_surface_state(
        surface_integrator, 3'600ULL * 3ULL * 1'000'000ULL, cold_wet, wet_surface
    );
    CHECK(surface_integrator.initialized);
    CHECK(wet_surface.soil_moisture > 0.25F);
    CHECK(wet_surface.canopy_wetness > 0.7F);
    CHECK(wet_surface.snow_water_equivalent_mm > 10.0F);
    CHECK(wet_surface.snow_cover_potential > 0.0F);
    CHECK(wet_surface.standing_water_mm > 10.0F);
    CHECK(wet_surface.flood_potential > 0.0F);
    const float replay_snow = wet_surface.snow_water_equivalent_mm;
    advance_runtime_surface_state(
        surface_integrator, 3'600ULL * 3ULL * 1'000'000ULL, cold_wet, wet_surface
    );
    CHECK(wet_surface.snow_water_equivalent_mm == replay_snow);
    advance_runtime_surface_state(surface_integrator, 0U, cold_wet, wet_surface);
    CHECK(wet_surface.snow_water_equivalent_mm == 0.0F);
    CHECK(wet_surface.standing_water_mm == 0.0F);

    CHECK(a.storm.valid);
    CHECK(a.storm.convective_intensity >= 0.0F && a.storm.convective_intensity <= 1.0F);
    CHECK(a.storm.updraft_speed_m_s >= 0.0F);
    CHECK(a.storm.downdraft_speed_m_s >= 0.0F);
    CHECK(a.storm.outflow_speed_m_s >= 0.0F);
    CHECK(a.storm.lightning_rate_per_minute >= 0.0F);

    // Geographic artificial-light sources remain separate from the astronomical
    // sky and are attenuated by distance, night state and cloud amplification.
    const std::array<RuntimeArtificialLightSource, 1> miami_lights{{
        RuntimeArtificialLightSource{
            .latitude_degrees = 25.77,
            .longitude_degrees = -80.19,
            .zenith_skyglow_nits = 0.05F,
            .ground_illuminance_lux = 2.0F,
            .influence_radius_km = 100.0F,
            .color_r = 1.0F,
            .color_g = 0.78F,
            .color_b = 0.55F,
        }
    }};
    RuntimeRealityMatrixInput night_input = input;
    night_input.astronomy.epoch_unix_seconds = 1'752'552'000.0;
    night_input.artificial_light_sources = miami_lights;
    night_input.clock.ticks = 0U;
    const auto night = evaluate_runtime_reality_matrix(night_input);
    CHECK(night.valid);
    CHECK(night.night_environment.astronomical_night_factor > 0.9F);
    CHECK(night.night_environment.artificial_skyglow_zenith_nits > 0.0F);
    CHECK(night.night_environment.artificial_ground_illuminance_lux > 0.0F);
    CHECK(night.night_environment.cloud_skyglow_amplification >= 1.0F);
    CHECK(night.night_environment.estimated_bortle_class > 1.0F);
    CHECK(night.night_environment.estimated_bortle_class <= 9.0F);
    CHECK(night.night_environment.skyglow_color_r > night.night_environment.skyglow_color_b);

    RuntimeRealityMatrixInput dark_input = night_input;
    dark_input.artificial_light_sources = {};
    const auto dark = evaluate_runtime_reality_matrix(dark_input);
    CHECK(dark.valid);
    CHECK(dark.night_environment.artificial_skyglow_zenith_nits == 0.0F);
    CHECK(dark.night_environment.artificial_ground_illuminance_lux == 0.0F);

    RuntimeRealityMatrixInput invalid_light_input = night_input;
    const std::array<RuntimeArtificialLightSource, 1> invalid_lights{{
        RuntimeArtificialLightSource{
            .latitude_degrees = std::numeric_limits<double>::quiet_NaN(),
            .longitude_degrees = -80.19,
            .zenith_skyglow_nits = 0.05F,
        }
    }};
    invalid_light_input.artificial_light_sources = invalid_lights;
    const auto invalid_light = evaluate_runtime_reality_matrix(invalid_light_input);
    CHECK(!invalid_light.valid);
    CHECK(invalid_light.night_environment.artificial_skyglow_zenith_nits == 0.0F);

    // The weather and aerosol state are coupled from the same meteorological sample.
    const float expected_turbidity = std::clamp(
        input.atmosphere.turbidity * (1.0F + 1.25F * a.weather.haze),
        0.05F, 16.0F
    );
    CHECK(std::abs(a.atmosphere.turbidity - expected_turbidity) < 1.0e-6F);

    // A different WorldClock tick changes the shared frame, without wall-clock input.
    input.clock.ticks += 3'600ULL * 1'000'000ULL;
    const auto later = evaluate_runtime_reality_matrix(input);
    CHECK(later.valid);
    CHECK(later.unix_seconds > a.unix_seconds);
    CHECK(later.celestial.julian_day > a.celestial.julian_day);

    // Quality changes sampling budgets, never the underlying simulation truth.
    input.quality = RenderQualityTier::ultra;
    const auto ultra = evaluate_runtime_reality_matrix(input);
    CHECK(ultra.valid);
    CHECK(ultra.quality_plan.cloud_view_steps > later.quality_plan.cloud_view_steps);
    CHECK(ultra.celestial.julian_day == later.celestial.julian_day);
    CHECK(ultra.meteorology.temperature_c == later.meteorology.temperature_c);

    // Invalid observer inputs are rejected and produce finite safe fallback data.
    input.observer_altitude_m = std::numeric_limits<float>::quiet_NaN();
    CHECK(!runtime_reality_matrix_input_valid(input));
    const auto fallback = evaluate_runtime_reality_matrix(input);
    CHECK(!fallback.valid);
    CHECK(std::isfinite(fallback.observer_altitude_m));
    CHECK(std::isfinite(fallback.meteorology.temperature_c));
    CHECK(std::isfinite(fallback.celestial.sun_direction.y));

    return 0;
}
