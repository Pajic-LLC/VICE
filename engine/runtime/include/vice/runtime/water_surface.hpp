#pragma once

#include <vice/runtime/reality_matrix.hpp>

namespace vice::runtime {

struct RuntimeWaterSurfaceSettings {
    float steepness = 0.62F;
    float depth_m = 250.0F;
    float current_x_m_s = 0.0F;
    float current_z_m_s = 0.0F;
    float phase_scale = 1.0F;
};

struct RuntimeWaterSurfaceSample {
    float height_m = 0.0F;
    // Horizontal orbital displacement of the Gerstner surface parameter point.
    float displacement_x_m = 0.0F;
    float displacement_z_m = 0.0F;
    float normal_x = 0.0F;
    float normal_y = 1.0F;
    float normal_z = 0.0F;
    float velocity_x_m_s = 0.0F;
    float velocity_y_m_s = 0.0F;
    float velocity_z_m_s = 0.0F;
    float foam_potential = 0.0F;
};

[[nodiscard]] bool runtime_water_surface_settings_valid(
    const RuntimeWaterSurfaceSettings& settings
) noexcept;

// Evaluates a Lagrangian/parametric point of the four-band finite-depth
// Gerstner surface driven by the shared wind-wave frame. Input X/Z identify
// the undisplaced parameter location; displacement_x_m/z_m locate the actual
// water point in world space. Coordinates are metres (+X east, +Z south);
// direction is degrees from +X toward +Z; time is WorldClock seconds.
[[nodiscard]] RuntimeWaterSurfaceSample evaluate_runtime_water_surface(
    const RuntimeSurfaceEnvironmentFrame& environment,
    const RuntimeWaterSurfaceSettings& settings,
    double world_x_m,
    double world_z_m,
    double world_seconds
) noexcept;

// Uses the exact published Reality Matrix frame and WorldClock-derived time.
// X/Z remain parametric coordinates; use the world-position helper for an
// Eulerian query at a fixed hull/collision point.
// Invalid frames return a neutral sample rather than stale or wall-clock data.
[[nodiscard]] RuntimeWaterSurfaceSample evaluate_runtime_water_surface(
    const RuntimeRealityMatrixFrame& frame,
    const RuntimeWaterSurfaceSettings& settings,
    double world_x_m,
    double world_z_m
) noexcept;

// Samples the displaced Gerstner surface at an Eulerian world-space X/Z point.
// Internally inverts the horizontal orbital displacement with a bounded fixed-
// point solve, so collision and buoyancy queries agree with rendered vertices.
[[nodiscard]] RuntimeWaterSurfaceSample evaluate_runtime_water_surface_at_world_position(
    const RuntimeRealityMatrixFrame& frame,
    const RuntimeWaterSurfaceSettings& settings,
    double world_x_m,
    double world_z_m
) noexcept;

} // namespace vice::runtime
