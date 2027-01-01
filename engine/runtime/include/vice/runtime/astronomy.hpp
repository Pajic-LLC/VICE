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
    // Geocentric directions remain available for phase/reference calculations;
    // rendered directions above include the observer's topocentric parallax.
    math::Vec3 geocentric_sun_direction{0.0F, 1.0F, 0.0F};
    math::Vec3 geocentric_moon_direction{0.0F, 1.0F, 0.0F};
    double sun_distance_km = 149597870.7;
    double moon_distance_km = 384400.0;
    double geocentric_moon_distance_km = 384400.0;
    float sun_angular_radius_radians = 0.00465F;
    float sun_altitude_radians = 0.0F;
    float moon_altitude_radians = 0.0F;
    // Synodic phase in [0, 1): 0 = new moon, 0.25 = first quarter, 0.5 = full moon, 0.75 = last quarter.
    float moon_phase = 0.0F;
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

    // Physical lunar disc (ADR 0064).
    // Optical libration of the Moon in selenographic longitude and latitude
    // (Meeus, Astronomical Algorithms, ch. 53). Positive longitude exposes the
    // Mare Crisium limb, positive latitude the north pole.
    float moon_libration_longitude_degrees = 0.0F;
    float moon_libration_latitude_degrees = 0.0F;
    // Direction of the Moon's north pole of rotation in the local tangent frame.
    math::Vec3 moon_north_pole_direction{0.0F, 0.0F, -1.0F};
    // Geocentric ecliptic coordinates of the Moon and Sun (radians), used for
    // the position angle of the bright limb.
    float moon_ecliptic_longitude_radians = 0.0F;
    float moon_ecliptic_latitude_radians = 0.0F;
    float sun_ecliptic_longitude_radians = 0.0F;
    // Position angle of the Moon's axis of rotation (celestial north toward east).
    float moon_axis_position_angle_degrees = 0.0F;
};

// Apparent orientation of the lunar disc for an observer.
struct RuntimeMoonDiscFrame {
    float libration_longitude_degrees = 0.0F;
    float libration_latitude_degrees = 0.0F;
    // Position angle of the midpoint of the bright limb, degrees from the
    // north celestial pole toward east (Meeus ch. 48).
    float bright_limb_position_angle_degrees = 0.0F;
    // Position angle of the Moon's rotation axis, same convention.
    float axis_position_angle_degrees = 0.0F;
    // Illuminated fraction of the Earth as seen from the Moon, 1 at new moon.
    float earthshine_factor = 1.0F;
    // Disc basis in the local tangent frame. disc_east points toward increasing
    // position angle (celestial east); disc_north toward the north celestial pole.
    math::Vec3 disc_east{1.0F, 0.0F, 0.0F};
    math::Vec3 disc_north{0.0F, 0.0F, -1.0F};
    // Selenographic basis: prime-meridian equator point, +90 deg east point, north pole.
    math::Vec3 selenographic_x{1.0F, 0.0F, 0.0F};
    math::Vec3 selenographic_y{0.0F, 1.0F, 0.0F};
    math::Vec3 selenographic_z{0.0F, 0.0F, 1.0F};
};

// Physically plausible moonlight lighting inputs derived from celestial state
// and weather attenuation. Exposed as plain data so both the main scene pass
// and downstream atmospheric/cloud/particle shading can consume consistent inputs.
struct RuntimeMoonlightFrame {
    math::Vec3 direction{0.0F, 1.0F, 0.0F};
    math::Vec3 color{0.76F, 0.84F, 1.0F};
    float phase = 0.0F;
    float illumination = 0.0F;
    float direct_intensity = 0.0F;
    float ambient_intensity = 0.0F;
    bool active = false;
};

[[nodiscard]] bool runtime_astronomy_settings_valid(
    const RuntimeAstronomySettings& settings
) noexcept;

// Maps elevation [-90, +90] and azimuth [0, 360) degrees into VICE's local
// tangent frame (+X east, +Y up, +Z south), where azimuth 0 = north (-Z),
// 90 = east (+X), 180 = south (+Z), 270 = west (-X).
[[nodiscard]] math::Vec3 runtime_direction_from_elevation_azimuth_degrees(
    float elevation_degrees,
    float azimuth_degrees
) noexcept;

[[nodiscard]] float runtime_moon_illumination_from_phase(
    float phase
) noexcept;

[[nodiscard]] RuntimeCelestialFrame evaluate_runtime_celestial_frame(
    std::uint64_t world_ticks,
    const RuntimeAstronomySettings& settings = {},
    float camera_altitude_m = 0.0F
) noexcept;

[[nodiscard]] RuntimeMoonlightFrame evaluate_runtime_moonlight(
    const RuntimeCelestialFrame& celestial,
    float horizon_dip_radians = 0.0F,
    float direct_transmittance = 1.0F,
    float sky_ambient_factor = 1.0F
) noexcept;

// Orientation of the lunar disc from the celestial frame. Uses the frame's
// current sun and moon directions, so debug direction overrides are respected.
[[nodiscard]] RuntimeMoonDiscFrame evaluate_runtime_moon_disc(
    const RuntimeCelestialFrame& celestial
) noexcept;

} // namespace vice::runtime
