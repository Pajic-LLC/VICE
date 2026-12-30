#pragma once

#include <vice/world/persistent_id.hpp>
#include <vice/world/spatial.hpp>

#include <cstdint>
#include <optional>

namespace vice::world {

struct GlobalVector {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    friend bool operator==(const GlobalVector&, const GlobalVector&) = default;
};

struct BodyFixedPosition {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    friend bool operator==(const BodyFixedPosition&, const BodyFixedPosition&) = default;
};

struct PlanetaryQuaternion {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double w = 1.0;

    friend bool operator==(const PlanetaryQuaternion&, const PlanetaryQuaternion&) = default;
};

// A body-local right-handed frame: +Y is north, +X is the prime-meridian
// equatorial direction, and +Z is west. Positive east longitude points toward
// -Z. A positive rotation period is prograde (eastward) spin.
struct PlanetaryBodyDesc {
    PersistentId id{};
    GlobalPosition center{};
    double equatorial_radius_m = 6'378'137.0;
    double polar_radius_m = 6'356'752.314245;
    PlanetaryQuaternion equatorial_to_global_at_epoch{};
    double prime_meridian_degrees_at_epoch = 0.0;
    double rotation_epoch_unix_seconds = 946'728'000.0;
    double rotation_period_seconds = 86'164.0905;
    double gravitational_parameter_m3_s2 = 3.986004418e14;
};

struct PlanetaryBodyPose {
    PersistentId body_id{};
    GlobalPosition center{};
    PlanetaryQuaternion body_to_global{};
    PlanetaryQuaternion global_to_body{};
};

struct GeodeticPosition {
    double latitude_degrees = 0.0;
    double longitude_degrees = 0.0;
    double height_m = 0.0;
};

[[nodiscard]] bool planetary_quaternion_valid(PlanetaryQuaternion value) noexcept;
[[nodiscard]] bool planetary_body_desc_valid(const PlanetaryBodyDesc& body) noexcept;

[[nodiscard]] std::optional<PlanetaryBodyPose> evaluate_planetary_body_pose(
    const PlanetaryBodyDesc& body,
    double unix_time_seconds
) noexcept;

[[nodiscard]] std::optional<BodyFixedPosition> geodetic_to_body_fixed(
    const PlanetaryBodyDesc& body,
    GeodeticPosition position
) noexcept;

[[nodiscard]] std::optional<GeodeticPosition> body_fixed_to_geodetic(
    const PlanetaryBodyDesc& body,
    BodyFixedPosition position
) noexcept;

[[nodiscard]] std::optional<GlobalPosition> body_fixed_to_global(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    BodyFixedPosition position
) noexcept;

[[nodiscard]] std::optional<BodyFixedPosition> global_to_body_fixed(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    GlobalPosition position
) noexcept;

[[nodiscard]] std::optional<GlobalPosition> geodetic_to_global(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    GeodeticPosition position
) noexcept;

[[nodiscard]] std::optional<GeodeticPosition> global_to_geodetic(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    GlobalPosition position
) noexcept;

[[nodiscard]] std::optional<GlobalVector> planetary_surface_normal_global(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    double latitude_degrees,
    double longitude_degrees
) noexcept;

// Newtonian point-mass acceleration about the body's global centre. This is a
// query contract; it is not yet wired into the rigid-body solver or J2 gravity.
[[nodiscard]] std::optional<GlobalVector> planetary_gravity_acceleration(
    const PlanetaryBodyDesc& body,
    GlobalPosition position
) noexcept;

} // namespace vice::world
