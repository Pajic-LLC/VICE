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

namespace vice::runtime {

// One authoritative, deterministic environment snapshot for all scene
// consumers. It is derived exclusively from WorldClock and explicit world
// inputs; it never reads wall-clock time or renderer state.
struct RuntimeRealityMatrixInput {
    world::WorldClock clock{};
    RuntimeAstronomySettings astronomy{};
    RuntimeWeatherSimSettings weather{};
    PlanetaryAtmosphereProfile atmosphere{};
    RenderQualityTier quality = RenderQualityTier::medium;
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
    float snow_cover_potential = 0.0F;
    float surface_ice_potential = 0.0F;
    float runoff_mm_h = 0.0F;
    float flood_potential = 0.0F;
    float significant_wave_height_m = 0.0F;
    float dominant_wave_period_s = 0.0F;
    float wave_direction_degrees = 0.0F;
};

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
