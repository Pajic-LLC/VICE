#pragma once

#include <vice/math/math.hpp>

#include <cstdint>

namespace vice::runtime {

// The simulation epoch is deliberately independent of wall-clock time. The
// same WorldClock snapshot and settings always produce the same sky.
struct RuntimeAstronomySettings {
    double epoch_unix_seconds = 1'735'732'800.0; // 2025-01-01 12:00:00 UTC
    double observer_latitude_degrees = 0.0;
    double observer_longitude_degrees = 0.0;
    // Reference planet and exponential atmospheric density profile.
    double planetary_radius_m = 6'371'000.0;
    double atmospheric_scale_height_m = 8'500.0;
    // Signed sidereal period supports retrograde rotation.
    double rotation_period_seconds = 86'164.0905;
    double axial_tilt_degrees = 23.439291;
    // Body-fixed prime meridian orientation at J2000 (2000-01-01 12:00 UTC).
    double prime_meridian_degrees_at_j2000 = 280.46061837;
};

struct RuntimeCelestialFrame {
    // Local tangent frame mapped to the right-handed VICE world axes: +X east, +Y up, +Z south.
    math::Vec3 sun_direction{0.0F, 1.0F, 0.0F};
    math::Vec3 moon_direction{0.0F, 1.0F, 0.0F};
    float sun_altitude_radians = 0.0F;
    float moon_illumination = 0.5F;
    float moon_angular_radius_radians = 0.0045F;
    float star_visibility = 0.0F;

    // Parameters for transforming a world-space view ray back into the
    // inertial equatorial frame, where the procedural star catalogue lives.
    float sin_latitude = 0.0F;
    float cos_latitude = 1.0F;
    float sin_local_sidereal = 0.0F;
    float cos_local_sidereal = 1.0F;
    double julian_day = 2'460'000.0;
};

[[nodiscard]] bool runtime_astronomy_settings_valid(
    const RuntimeAstronomySettings& settings
) noexcept;

[[nodiscard]] RuntimeCelestialFrame evaluate_runtime_celestial_frame(
    std::uint64_t world_ticks,
    const RuntimeAstronomySettings& settings = {},
    float camera_altitude_m = 0.0F
) noexcept;

} // namespace vice::runtime
