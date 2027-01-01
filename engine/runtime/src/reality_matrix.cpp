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

[[nodiscard]] double haversine_distance_km(
    const double latitude_a,
    const double longitude_a,
    const double latitude_b,
    const double longitude_b
) noexcept {
    constexpr double degrees_to_radians = 0.017453292519943295;
    constexpr double radius_km = 6'371.0;
    const double lat_a = latitude_a * degrees_to_radians;
    const double lat_b = latitude_b * degrees_to_radians;
    const double dlat = (latitude_b - latitude_a) * degrees_to_radians;
    double dlon_degrees = std::fmod(longitude_b - longitude_a + 180.0, 360.0);
    if (dlon_degrees < 0.0) dlon_degrees += 360.0;
    const double dlon = (dlon_degrees - 180.0) * degrees_to_radians;
    const double sin_lat = std::sin(dlat * 0.5);
    const double sin_lon = std::sin(dlon * 0.5);
    const double h = std::clamp(
        sin_lat * sin_lat + std::cos(lat_a) * std::cos(lat_b) * sin_lon * sin_lon,
        0.0, 1.0
    );
    return 2.0 * radius_km * std::asin(std::sqrt(h));
}

} // namespace

bool runtime_artificial_light_sources_valid(
    const std::span<const RuntimeArtificialLightSource> sources
) noexcept {
    return sources.size() <= 4'096U &&
        std::all_of(sources.begin(), sources.end(),
            [](const RuntimeArtificialLightSource& source) {
                return std::isfinite(source.latitude_degrees) &&
                    source.latitude_degrees >= -90.0 && source.latitude_degrees <= 90.0 &&
                    std::isfinite(source.longitude_degrees) &&
                    source.longitude_degrees >= -180.0 && source.longitude_degrees <= 180.0 &&
                    std::isfinite(source.zenith_skyglow_nits) &&
                    source.zenith_skyglow_nits >= 0.0F &&
                    source.zenith_skyglow_nits <= 10.0F &&
                    std::isfinite(source.ground_illuminance_lux) &&
                    source.ground_illuminance_lux >= 0.0F &&
                    source.ground_illuminance_lux <= 100'000.0F &&
                    std::isfinite(source.influence_radius_km) &&
                    source.influence_radius_km >= 1.0F &&
                    source.influence_radius_km <= 5'000.0F &&
                    std::isfinite(source.color_r) && source.color_r >= 0.0F && source.color_r <= 4.0F &&
                    std::isfinite(source.color_g) && source.color_g >= 0.0F && source.color_g <= 4.0F &&
                    std::isfinite(source.color_b) && source.color_b >= 0.0F && source.color_b <= 4.0F;
            });
}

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
        input.quality <= RenderQualityTier::ultra &&
        runtime_artificial_light_sources_valid(input.artificial_light_sources) &&
        (!input.weather_state_override ||
            runtime_weather_state_valid(*input.weather_state_override)) &&
        (!input.meteorology_override ||
            (runtime_weather_state_valid(input.meteorology_override->weather) &&
             std::isfinite(input.meteorology_override->temperature_c) &&
             std::isfinite(input.meteorology_override->relative_humidity) &&
             std::isfinite(input.meteorology_override->pressure_hpa) &&
             std::isfinite(input.meteorology_override->wind_speed_m_s) &&
             std::isfinite(input.meteorology_override->wind_direction_deg) &&
             std::isfinite(input.meteorology_override->visibility_m) &&
             std::isfinite(input.meteorology_override->fog_density) &&
             std::isfinite(input.meteorology_override->surface_wetness) &&
             std::isfinite(input.meteorology_override->convective_instability) &&
             std::isfinite(input.meteorology_override->frontal_index) &&
             std::isfinite(input.meteorology_override->effective_coastal_factor))) &&
        (!input.celestial_override ||
            (std::isfinite(input.celestial_override->sun_direction.x) &&
             std::isfinite(input.celestial_override->sun_direction.y) &&
             std::isfinite(input.celestial_override->sun_direction.z) &&
             std::isfinite(input.celestial_override->moon_direction.x) &&
             std::isfinite(input.celestial_override->moon_direction.y) &&
             std::isfinite(input.celestial_override->moon_direction.z)));
}

void advance_runtime_surface_state(
    RuntimeSurfaceStateIntegrator& integrator,
    const std::uint64_t world_ticks,
    const RuntimeWeatherSimState& meteorology,
    RuntimeSurfaceEnvironmentFrame& surface
) noexcept {
    if (!runtime_weather_state_valid(meteorology.weather) ||
        !std::isfinite(meteorology.temperature_c) ||
        !std::isfinite(meteorology.relative_humidity) ||
        !std::isfinite(meteorology.surface_wetness)) {
        return;
    }

    if (!integrator.initialized) {
        // Seed the integrator from the first published surface sample. Resetting
        // unconditionally here would erase authored/initial wetness before it
        // can participate in the first deterministic integration step.
        const float initial_soil_moisture = std::isfinite(surface.soil_moisture)
            ? std::clamp(surface.soil_moisture, 0.0F, 1.0F) : 0.25F;
        const float initial_canopy_wetness = std::isfinite(surface.canopy_wetness)
            ? std::clamp(surface.canopy_wetness, 0.0F, 1.0F) : 0.0F;
        const float initial_snow_water_equivalent = std::isfinite(surface.snow_water_equivalent_mm)
            ? std::clamp(surface.snow_water_equivalent_mm, 0.0F, 2'000.0F) : 0.0F;
        const float initial_standing_water = std::isfinite(surface.standing_water_mm)
            ? std::clamp(surface.standing_water_mm, 0.0F, 10'000.0F) : 0.0F;
        integrator.reset();
        integrator.initialized = true;
        integrator.last_world_ticks = world_ticks;
        integrator.soil_moisture = initial_soil_moisture;
        integrator.canopy_wetness = initial_canopy_wetness;
        integrator.snow_water_equivalent_mm = initial_snow_water_equivalent;
        integrator.standing_water_mm = initial_standing_water;
    } else if (world_ticks < integrator.last_world_ticks) {
        // A backward seek starts a deterministic replay from clean state.
        integrator.reset();
        integrator.initialized = true;
        integrator.last_world_ticks = world_ticks;
    } else {
        const std::uint64_t delta_ticks = world_ticks - integrator.last_world_ticks;
        const double delta_seconds = static_cast<double>(delta_ticks) /
            static_cast<double>(world::world_ticks_per_second);
        if (delta_seconds > 0.0) {
            const double hours = delta_seconds / 3'600.0;
            const double precipitation = std::max(
                static_cast<double>(meteorology.weather.precipitation_mm_h), 0.0
            );
            const double humidity = std::clamp(
                static_cast<double>(meteorology.relative_humidity), 0.0, 1.0
            );
            const double wetness = std::clamp(
                static_cast<double>(meteorology.surface_wetness), 0.0, 1.0
            );
            const double soil_target = std::clamp(
                0.12 + 0.62 * wetness + 0.18 * humidity, 0.05, 0.98
            );
            const double soil_time_constant_seconds =
                precipitation > 0.1 ? 5'400.0 : 64'800.0;
            const double soil_blend = 1.0 - std::exp(
                -delta_seconds / soil_time_constant_seconds
            );
            integrator.soil_moisture = static_cast<float>(std::clamp(
                std::lerp(static_cast<double>(integrator.soil_moisture),
                    soil_target, soil_blend), 0.0, 1.0
            ));

            const double canopy_target = std::clamp(
                static_cast<double>(surface.canopy_wetness), 0.0, 1.0
            );
            const double canopy_time_constant_seconds =
                canopy_target > integrator.canopy_wetness ? 180.0 : 2'400.0;
            const double canopy_blend = 1.0 - std::exp(
                -delta_seconds / canopy_time_constant_seconds
            );
            integrator.canopy_wetness = static_cast<float>(std::clamp(
                std::lerp(static_cast<double>(integrator.canopy_wetness),
                    canopy_target, canopy_blend), 0.0, 1.0
            ));

            const double temperature = static_cast<double>(meteorology.temperature_c);
            const double snowfall = std::max(
                static_cast<double>(surface.snowfall_mm_h), 0.0
            );
            const double melt_rate = std::max(temperature, 0.0) * 0.12;
            const double snow_delta = (snowfall - melt_rate) * hours;
            integrator.snow_water_equivalent_mm = static_cast<float>(std::clamp(
                static_cast<double>(integrator.snow_water_equivalent_mm) + snow_delta,
                0.0, 2'000.0
            ));

            const double runoff = std::max(
                static_cast<double>(surface.runoff_mm_h), 0.0
            );
            constexpr double standing_water_time_constant_seconds = 10'800.0;
            const double standing_water_decay = std::exp(
                -delta_seconds / standing_water_time_constant_seconds
            );
            const double standing_water_equilibrium =
                runoff * standing_water_time_constant_seconds / 3'600.0;
            integrator.standing_water_mm = static_cast<float>(std::clamp(
                static_cast<double>(integrator.standing_water_mm) *
                    standing_water_decay +
                    standing_water_equilibrium * (1.0 - standing_water_decay),
                0.0, 10'000.0
            ));
            integrator.last_world_ticks = world_ticks;
        }
    }

    const float humidity = std::clamp(meteorology.relative_humidity, 0.0F, 1.0F);
    const float heat_stress = smoothstep(29.0F, 43.0F, meteorology.temperature_c) *
        (1.0F - humidity) * (1.0F - integrator.soil_moisture);
    surface.soil_moisture = integrator.soil_moisture;
    surface.canopy_wetness = integrator.canopy_wetness;
    surface.snow_water_equivalent_mm = integrator.snow_water_equivalent_mm;
    surface.snow_cover_potential = smoothstep(
        2.0F, 50.0F, integrator.snow_water_equivalent_mm
    );
    surface.standing_water_mm = integrator.standing_water_mm;
    surface.vegetation_heat_stress = heat_stress;
    surface.vegetation_moisture = std::clamp(
        0.18F + 0.62F * integrator.soil_moisture +
        0.12F * humidity - 0.22F * heat_stress,
        0.0F, 1.0F
    );
    surface.flood_potential = std::clamp(
        integrator.standing_water_mm / 100.0F +
            0.25F * surface.flood_potential,
        0.0F, 1.0F
    );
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
    frame.celestial = frame.valid && input.celestial_override
        ? *input.celestial_override
        : evaluate_runtime_celestial_frame(input.clock.ticks, astronomy, observer_altitude);
    frame.meteorology = frame.valid && input.meteorology_override
        ? *input.meteorology_override
        : evaluate_runtime_weather_sim(input.clock.ticks, astronomy, weather_settings);
    frame.planets = evaluate_runtime_planets(frame.celestial);

    if (frame.valid && input.weather_state_override) {
        frame.meteorology.weather = *input.weather_state_override;
    }
    const RuntimeWeatherState& resolved_weather = frame.meteorology.weather;
    const RuntimeWeatherTransition steady_weather{
        .from = resolved_weather,
        .to = resolved_weather,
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
    // Equilibrium tide-generating potential from the Moon and Sun. Mean
    // amplitudes are scaled by the local zenith-angle P2 term; coastal
    // resonance and basin hydrodynamics are intentionally left to water worlds.
    const double moon_up = std::clamp(
        static_cast<double>(frame.celestial.moon_direction.y), -1.0, 1.0
    );
    const double sun_up = std::clamp(
        static_cast<double>(frame.celestial.sun_direction.y), -1.0, 1.0
    );
    const double moon_p2 = 0.5 * (3.0 * moon_up * moon_up - 1.0);
    const double sun_p2 = 0.5 * (3.0 * sun_up * sun_up - 1.0);
    frame.surface.astronomical_tide_height_m = static_cast<float>(
        0.36 * moon_p2 + 0.16 * sun_p2
    );

    frame.storm = evaluate_runtime_storm_frame(
        frame.unix_seconds,
        astronomy.observer_latitude_degrees,
        astronomy.observer_longitude_degrees,
        frame.meteorology,
        weather_settings.seed
    );

    // Artificial lighting remains a separate additive night environment. The
    // engine never replaces stars, airglow or Moon illumination with city glow.
    frame.night_environment.astronomical_night_factor = 1.0F - smoothstep(
        -0.14F, 0.04F, frame.celestial.sun_altitude_radians
    );
    double skyglow_sum = 0.0;
    double ground_illuminance_sum = 0.0;
    double color_r_sum = 0.0;
    double color_g_sum = 0.0;
    double color_b_sum = 0.0;
    double color_weight = 0.0;
    double cloud_coverage_sum = 0.0;
    for (const auto& layer : frame.weather.state.layers) {
        cloud_coverage_sum += std::clamp(static_cast<double>(layer.coverage), 0.0, 1.0);
    }
    const double mean_cloud_coverage = cloud_coverage_sum /
        static_cast<double>(frame.weather.state.layers.size());
    frame.night_environment.cloud_skyglow_amplification = static_cast<float>(
        1.0 + 2.5 * mean_cloud_coverage *
            frame.night_environment.astronomical_night_factor
    );
    if (frame.valid) {
        for (const auto& source : input.artificial_light_sources) {
            const double distance_km = haversine_distance_km(
                astronomy.observer_latitude_degrees,
                astronomy.observer_longitude_degrees,
                source.latitude_degrees,
                source.longitude_degrees
            );
            const double radius_km = std::max(
                static_cast<double>(source.influence_radius_km), 1.0
            );
            const double sky_weight = std::exp(-distance_km / radius_km);
            const double ground_weight = std::exp(-distance_km / (radius_km * 0.35));
            const double sky_contribution = source.zenith_skyglow_nits * sky_weight;
            skyglow_sum += sky_contribution;
            ground_illuminance_sum += source.ground_illuminance_lux * ground_weight;
            color_r_sum += sky_contribution * source.color_r;
            color_g_sum += sky_contribution * source.color_g;
            color_b_sum += sky_contribution * source.color_b;
            color_weight += sky_contribution;
        }
    }
    const double night_factor = frame.night_environment.astronomical_night_factor;
    frame.night_environment.artificial_ground_illuminance_lux =
        static_cast<float>(std::clamp(ground_illuminance_sum * night_factor, 0.0, 100'000.0));
    frame.night_environment.artificial_skyglow_zenith_nits =
        static_cast<float>(std::clamp(
            skyglow_sum * frame.night_environment.cloud_skyglow_amplification *
                night_factor,
            0.0, 10.0
        ));
    frame.night_environment.estimated_bortle_class = static_cast<float>(
        std::clamp(
            1.0 + 2.4 * std::log10(
                1.0 + static_cast<double>(
                    frame.night_environment.artificial_skyglow_zenith_nits
                ) / 0.0002
            ),
            1.0, 9.0
        )
    );
    if (color_weight > 1.0e-9) {
        frame.night_environment.skyglow_color_r = static_cast<float>(color_r_sum / color_weight);
        frame.night_environment.skyglow_color_g = static_cast<float>(color_g_sum / color_weight);
        frame.night_environment.skyglow_color_b = static_cast<float>(color_b_sum / color_weight);
    }

    // The atmospheric profile keeps its authored molecular composition while
    // aerosol extinction responds to the same meteorological turbidity.
    frame.atmosphere = atmosphere;
    frame.atmosphere.turbidity = std::clamp(
        atmosphere.turbidity * (1.0F + 1.25F * frame.weather.haze),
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
