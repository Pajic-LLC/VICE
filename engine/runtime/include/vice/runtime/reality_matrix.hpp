#pragma once

#include <vice/runtime/astronomy.hpp>
#include <vice/runtime/planetary_atmosphere.hpp>
#include <vice/runtime/planets.hpp>
#include <vice/runtime/render_quality.hpp>
#include <vice/runtime/weather.hpp>
#include <vice/runtime/weather_events.hpp>
#include <vice/runtime/weather_sim.hpp>
#include <vice/world/clock.hpp>

#include <cstdint>
#include <optional>
#include <span>

namespace vice::runtime {

// One authoritative, deterministic environment snapshot for all scene
// consumers. It is derived exclusively from WorldClock and explicit world
// inputs; it never reads wall-clock time or renderer state.
// Geographically anchored artificial-light input supplied by a world/content
// light-pollution atlas (for example, a VIIRS-derived regional tile).
struct RuntimeArtificialLightSource {
    double latitude_degrees = 0.0;
    double longitude_degrees = 0.0;
    float zenith_skyglow_nits = 0.0F;
    float ground_illuminance_lux = 0.0F;
    float influence_radius_km = 25.0F;
    float color_r = 1.0F;
    float color_g = 0.82F;
    float color_b = 0.62F;
};

[[nodiscard]] bool runtime_artificial_light_sources_valid(
    std::span<const RuntimeArtificialLightSource> sources
) noexcept;

struct RuntimeNightEnvironmentFrame {
    float astronomical_night_factor = 0.0F;
    float cloud_skyglow_amplification = 1.0F;
    float artificial_ground_illuminance_lux = 0.0F;
    float artificial_skyglow_zenith_nits = 0.0F;
    float estimated_bortle_class = 1.0F;
    float skyglow_color_r = 1.0F;
    float skyglow_color_g = 0.82F;
    float skyglow_color_b = 0.62F;
};

struct RuntimeRealityMatrixInput {
    world::WorldClock clock{};
    RuntimeAstronomySettings astronomy{};
    RuntimeWeatherSimSettings weather{};
    PlanetaryAtmosphereProfile atmosphere{};
    RenderQualityTier quality = RenderQualityTier::medium;
    std::span<const RuntimeArtificialLightSource> artificial_light_sources{};
    // Optional already-resolved inputs allow renderer/debug weather precedence
    // to feed the same shared frame without recomputing an independent state.
    std::optional<RuntimeCelestialFrame> celestial_override{};
    std::optional<RuntimeWeatherSimState> meteorology_override{};
    std::optional<RuntimeWeatherState> weather_state_override{};
    // Observer altitude above the active planetary reference surface.
    float observer_altitude_m = 0.0F;
};

// Derived surface response from the shared meteorological sample. These are
// bounded environmental drivers for water, terrain and vegetation systems;
// they are not a replacement for persistent hydrology or a wave solver.
struct RuntimeSurfaceEnvironmentFrame {
    float soil_moisture = 0.35F;
    float canopy_wetness = 0.0F;
    float vegetation_moisture = 0.35F;
    float vegetation_heat_stress = 0.0F;
    float snowfall_mm_h = 0.0F;
    float snow_water_equivalent_mm = 0.0F;
    float snow_cover_potential = 0.0F;
    float surface_ice_potential = 0.0F;
    float runoff_mm_h = 0.0F;
    float standing_water_mm = 0.0F;
    float flood_potential = 0.0F;
    float astronomical_tide_height_m = 0.0F;
    float significant_wave_height_m = 0.0F;
    float dominant_wave_period_s = 0.0F;
    float wave_direction_degrees = 0.0F;
};

// Persistent deterministic surface state. Advance once for each published
// WorldClock frame; call reset() before replaying from an earlier tick.
struct RuntimeSurfaceStateIntegrator {
    bool initialized = false;
    std::uint64_t last_world_ticks = 0U;
    float soil_moisture = 0.25F;
    float canopy_wetness = 0.0F;
    float snow_water_equivalent_mm = 0.0F;
    float standing_water_mm = 0.0F;

    void reset() noexcept {
        initialized = false;
        last_world_ticks = 0U;
        soil_moisture = 0.25F;
        canopy_wetness = 0.0F;
        snow_water_equivalent_mm = 0.0F;
        standing_water_mm = 0.0F;
    }
};

void advance_runtime_surface_state(
    RuntimeSurfaceStateIntegrator& integrator,
    std::uint64_t world_ticks,
    const RuntimeWeatherSimState& meteorology,
    RuntimeSurfaceEnvironmentFrame& surface
) noexcept;

struct RuntimeRealityMatrixFrame {
    bool valid = false;
    std::uint64_t world_ticks = 0U;
    double unix_seconds = 0.0;
    float observer_altitude_m = 0.0F;
    float horizon_dip_radians = 0.0F;

    RuntimeCelestialFrame celestial{};
    RuntimePlanetsFrame planets{};
    RuntimeMoonlightFrame moonlight{};

    RuntimeWeatherSimState meteorology{};
    RuntimeWeatherFrame weather{};
    RuntimeSurfaceEnvironmentFrame surface{};
    RuntimeStormFrame storm{};
    RuntimeNightEnvironmentFrame night_environment{};
    PlanetaryAtmosphereProfile atmosphere{};
    PlanetaryAtmosphereTierPlan quality_plan{};
};

// Validation is separate so callers can reject bad authored inputs before
// publishing a frame. Evaluation still returns finite fallback values if an
// invalid input reaches a runtime build.
[[nodiscard]] bool runtime_reality_matrix_input_valid(
    const RuntimeRealityMatrixInput& input
) noexcept;

// Evaluates the complete shared state once per WorldClock snapshot. Scene,
// cloud, terrain, water, vegetation, artificial-light and sky systems should
// consume this same frame rather than independently evaluating time/weather.
[[nodiscard]] RuntimeRealityMatrixFrame evaluate_runtime_reality_matrix(
    const RuntimeRealityMatrixInput& input
) noexcept;

} // namespace vice::runtime
