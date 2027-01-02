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

// Four-band finite-depth Gerstner surface driven by the shared wind-wave frame.
// The sample includes horizontal orbital displacement and the normal of the
// displaced parametric surface, not merely a vertical height-field slope.
// Coordinates are world metres (X east, Z south); wave direction follows the
// weather driver's angle convention (degrees from +X toward +Z); time is
// WorldClock seconds.
[[nodiscard]] RuntimeWaterSurfaceSample evaluate_runtime_water_surface(
    const RuntimeSurfaceEnvironmentFrame& environment,
    const RuntimeWaterSurfaceSettings& settings,
    double world_x_m,
    double world_z_m,
    double world_seconds
) noexcept;

// Uses the exact published Reality Matrix frame and WorldClock-derived time.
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
