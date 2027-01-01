#pragma once

#include <vice/math/math.hpp>
#include <vice/runtime/water_surface.hpp>
#include <vice/world/spatial.hpp>

#include <string>

namespace vice::runtime {

struct RuntimeWaterBuoyancyBodyDesc {
    // Hydrostatic displacement and a coarse vertical hull envelope.
    float displaced_volume_m3 = 1.0F;
    float half_height_m = 0.5F;
    float drag_area_m2 = 1.0F;
    float drag_coefficient = 0.9F;
    // Horizontal offset of the center of buoyancy in body-local coordinates.
    math::Vec3 center_of_buoyancy_local{};
    RuntimeWaterSurfaceSettings waves{};
};

struct RuntimeWaterBuoyancySettings {
    float water_density_kg_m3 = 1'025.0F;
    float gravity_m_s2 = 9.80665F;
    float maximum_upward_acceleration_m_s2 = 30.0F;
    float maximum_drag_acceleration_m_s2 = 18.0F;
    float maximum_impulse_n_s = 250'000.0F;
};

struct RuntimeWaterBuoyancyBodySnapshot {
    world::GlobalPosition world_position{};
    math::Quat orientation{};
    math::Vec3 linear_velocity_m_s{};
    float mass_kg = 0.0F;
};

struct RuntimeWaterBuoyancyResult {
    bool valid = false;
    float submerged_fraction = 0.0F;
    float surface_height_world_m = 0.0F;
    float buoyancy_force_newtons = 0.0F;
    math::Vec3 impulse_newton_seconds{};
    world::GlobalPosition application_point_world{};
    std::string diagnostics;
};

// Computes a deterministic hydrostatic + quadratic-drag impulse from one
// published Reality Matrix frame. water_datum_y_m is the world Y of the
// simulation island's local water datum; tide and waves are relative to it.
[[nodiscard]] bool runtime_water_buoyancy_settings_valid(
    const RuntimeWaterBuoyancyBodyDesc& body,
    const RuntimeWaterBuoyancySettings& settings
) noexcept;

[[nodiscard]] RuntimeWaterBuoyancyResult evaluate_runtime_water_buoyancy(
    const RuntimeWaterBuoyancyBodySnapshot& body_state,
    const RuntimeWaterBuoyancyBodyDesc& body,
    const RuntimeWaterBuoyancySettings& settings,
    const RuntimeRealityMatrixFrame& reality,
    double water_datum_y_m,
    float delta_seconds
) noexcept;

} // namespace vice::runtime
