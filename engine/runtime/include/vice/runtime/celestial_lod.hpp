#pragma once

#include <cstdint>

namespace vice::runtime {

enum class RuntimeCelestialBodyKind : std::uint8_t {
    star = 0,
    rocky_planet = 1,
    gas_giant = 2,
    moon = 3,
};

enum class RuntimeCelestialBodyLodMode : std::uint8_t {
    point = 0,
    analytic_sphere = 1,
    near_field_mesh = 2,
    terrain_streaming = 3,
};

struct RuntimeCelestialBodyLodSettings {
    float point_threshold_pixels = 0.75F;
    float mesh_threshold_pixels = 256.0F;
    float mesh_distance_radii = 64.0F;
    float terrain_distance_radii = 8.0F;
};

struct RuntimeCelestialBodyLodInput {
    RuntimeCelestialBodyKind kind = RuntimeCelestialBodyKind::moon;
    double physical_radius_km = 1'737.4;
    double observer_distance_km = 384'400.0;
    float vertical_fov_radians = 1.04719755F;
    std::uint32_t viewport_height_pixels = 1080U;
};

struct RuntimeCelestialBodyLodFrame {
    bool valid = false;
    RuntimeCelestialBodyLodMode mode = RuntimeCelestialBodyLodMode::analytic_sphere;
    float angular_diameter_radians = 0.0F;
    float projected_diameter_pixels = 0.0F;
    float distance_in_body_radii = 0.0F;
};

[[nodiscard]] bool runtime_celestial_body_lod_settings_valid(
    const RuntimeCelestialBodyLodSettings& settings
) noexcept;

[[nodiscard]] RuntimeCelestialBodyLodFrame evaluate_runtime_celestial_body_lod(
    const RuntimeCelestialBodyLodInput& input,
    const RuntimeCelestialBodyLodSettings& settings = {}
) noexcept;

} // namespace vice::runtime
