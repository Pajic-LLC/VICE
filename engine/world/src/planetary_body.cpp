#include <vice/world/planetary_body.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace vice::world {
namespace {

constexpr double pi = std::numbers::pi_v<double>;
constexpr double degrees_to_radians = pi / 180.0;
constexpr double radians_to_degrees = 180.0 / pi;
constexpr double two_pi = 2.0 * pi;

[[nodiscard]] bool is_finite(const GlobalVector value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] bool is_finite(const BodyFixedPosition value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] PlanetaryQuaternion normalized(PlanetaryQuaternion value) noexcept {
    const double length = std::sqrt(
        value.x * value.x + value.y * value.y +
        value.z * value.z + value.w * value.w
    );
    if (!std::isfinite(length) || length <= 0.0) return {};
    const double inverse = 1.0 / length;
    return {value.x * inverse, value.y * inverse, value.z * inverse, value.w * inverse};
}

[[nodiscard]] PlanetaryQuaternion conjugate(PlanetaryQuaternion value) noexcept {
    return {-value.x, -value.y, -value.z, value.w};
}

[[nodiscard]] PlanetaryQuaternion multiply(
    const PlanetaryQuaternion left,
    const PlanetaryQuaternion right
) noexcept {
    return {
        left.w * right.x + left.x * right.w + left.y * right.z - left.z * right.y,
        left.w * right.y - left.x * right.z + left.y * right.w + left.z * right.x,
        left.w * right.z + left.x * right.y - left.y * right.x + left.z * right.w,
        left.w * right.w - left.x * right.x - left.y * right.y - left.z * right.z,
    };
}

[[nodiscard]] GlobalVector cross(
    const GlobalVector left,
    const GlobalVector right
) noexcept {
    return {
        left.y * right.z - left.z * right.y,
        left.z * right.x - left.x * right.z,
        left.x * right.y - left.y * right.x,
    };
}

[[nodiscard]] GlobalVector rotate(
    const PlanetaryQuaternion orientation,
    const GlobalVector value
) noexcept {
    const GlobalVector q{orientation.x, orientation.y, orientation.z};
    const GlobalVector twice_cross = cross(q, value);
    const GlobalVector second_cross = cross(q, twice_cross);
    return {
        value.x + 2.0 * (orientation.w * twice_cross.x + second_cross.x),
        value.y + 2.0 * (orientation.w * twice_cross.y + second_cross.y),
        value.z + 2.0 * (orientation.w * twice_cross.z + second_cross.z),
    };
}

[[nodiscard]] bool valid_pose(const PlanetaryBodyDesc& body, const PlanetaryBodyPose& pose) noexcept {
    if (pose.body_id != body.id || !vice::world::finite(pose.center) ||
        pose.center != body.center ||
        !planetary_quaternion_valid(pose.body_to_global) ||
        !planetary_quaternion_valid(pose.global_to_body)) {
        return false;
    }
    const PlanetaryQuaternion expected_inverse = conjugate(pose.body_to_global);
    constexpr double tolerance = 1.0e-6;
    return std::abs(expected_inverse.x - pose.global_to_body.x) <= tolerance &&
        std::abs(expected_inverse.y - pose.global_to_body.y) <= tolerance &&
        std::abs(expected_inverse.z - pose.global_to_body.z) <= tolerance &&
        std::abs(expected_inverse.w - pose.global_to_body.w) <= tolerance;
}

[[nodiscard]] double wrap_radians(const double value) noexcept {
    const double wrapped = std::remainder(value, two_pi);
    return std::isfinite(wrapped) ? wrapped : 0.0;
}

} // namespace

bool planetary_quaternion_valid(const PlanetaryQuaternion value) noexcept {
    if (!std::isfinite(value.x) || !std::isfinite(value.y) ||
        !std::isfinite(value.z) || !std::isfinite(value.w)) {
        return false;
    }
    const double length_squared =
        value.x * value.x + value.y * value.y +
        value.z * value.z + value.w * value.w;
    return std::abs(length_squared - 1.0) <= 0.001;
}

bool planetary_body_desc_valid(const PlanetaryBodyDesc& body) noexcept {
    return !body.id.is_nil() &&
        vice::world::finite(body.center) &&
        std::isfinite(body.equatorial_radius_m) &&
        std::isfinite(body.polar_radius_m) &&
        body.equatorial_radius_m >= 1.0 &&
        body.equatorial_radius_m <= 1.0e12 &&
        body.polar_radius_m >= 1.0 &&
        body.polar_radius_m <= body.equatorial_radius_m &&
        planetary_quaternion_valid(body.equatorial_to_global_at_epoch) &&
        std::isfinite(body.prime_meridian_degrees_at_epoch) &&
        std::isfinite(body.rotation_epoch_unix_seconds) &&
        std::abs(body.rotation_epoch_unix_seconds) <= 1.0e15 &&
        std::isfinite(body.rotation_period_seconds) &&
        std::abs(body.rotation_period_seconds) >= 1.0 &&
        std::abs(body.rotation_period_seconds) <= 1.0e12 &&
        std::isfinite(body.gravitational_parameter_m3_s2) &&
        body.gravitational_parameter_m3_s2 > 0.0 &&
        body.gravitational_parameter_m3_s2 <= 1.0e40;
}

std::optional<PlanetaryBodyPose> evaluate_planetary_body_pose(
    const PlanetaryBodyDesc& body,
    const double unix_time_seconds
) noexcept {
    if (!planetary_body_desc_valid(body) || !std::isfinite(unix_time_seconds) ||
        std::abs(unix_time_seconds) > 1.0e15) {
        return std::nullopt;
    }

    const double elapsed = std::remainder(
        unix_time_seconds - body.rotation_epoch_unix_seconds,
        std::abs(body.rotation_period_seconds)
    );
    const double spin_angle = wrap_radians(
        body.prime_meridian_degrees_at_epoch * degrees_to_radians +
        (elapsed / body.rotation_period_seconds) * two_pi
    );
    const PlanetaryQuaternion spin{
        0.0,
        std::sin(spin_angle * 0.5),
        0.0,
        std::cos(spin_angle * 0.5),
    };
    const PlanetaryQuaternion body_to_global = normalized(multiply(
        normalized(body.equatorial_to_global_at_epoch), spin
    ));
    return PlanetaryBodyPose{
        .body_id = body.id,
        .center = body.center,
        .body_to_global = body_to_global,
        .global_to_body = conjugate(body_to_global),
    };
}

std::optional<BodyFixedPosition> geodetic_to_body_fixed(
    const PlanetaryBodyDesc& body,
    const GeodeticPosition position
) noexcept {
    if (!planetary_body_desc_valid(body) ||
        !std::isfinite(position.latitude_degrees) ||
        !std::isfinite(position.longitude_degrees) ||
        !std::isfinite(position.height_m) ||
        position.latitude_degrees < -90.0 || position.latitude_degrees > 90.0 ||
        position.longitude_degrees < -180.0 || position.longitude_degrees > 180.0 ||
        position.height_m <= -body.polar_radius_m + 0.001) {
        return std::nullopt;
    }

    const double latitude = position.latitude_degrees * degrees_to_radians;
    const double longitude = position.longitude_degrees * degrees_to_radians;
    const double sin_latitude = std::sin(latitude);
    const double cos_latitude = std::cos(latitude);
    const double eccentricity_squared = 1.0 -
        (body.polar_radius_m * body.polar_radius_m) /
        (body.equatorial_radius_m * body.equatorial_radius_m);
    const double prime_vertical_radius = body.equatorial_radius_m /
        std::sqrt(1.0 - eccentricity_squared * sin_latitude * sin_latitude);
    const double radial = (prime_vertical_radius + position.height_m) * cos_latitude;

    const BodyFixedPosition result{
        radial * std::cos(longitude),
        (prime_vertical_radius * (1.0 - eccentricity_squared) + position.height_m) *
            sin_latitude,
        -radial * std::sin(longitude),
    };
    return is_finite(result) ? std::optional<BodyFixedPosition>{result} : std::nullopt;
}

std::optional<GeodeticPosition> body_fixed_to_geodetic(
    const PlanetaryBodyDesc& body,
    const BodyFixedPosition position
) noexcept {
    if (!planetary_body_desc_valid(body) || !is_finite(position)) return std::nullopt;

    const double semi_major = body.equatorial_radius_m;
    const double semi_minor = body.polar_radius_m;
    const double radial = std::hypot(position.x, position.z);
    if (radial < 1.0e-9 && std::abs(position.y) < 1.0e-9) return std::nullopt;

    const double eccentricity_squared =
        1.0 - (semi_minor * semi_minor) / (semi_major * semi_major);
    const double second_eccentricity_squared =
        (semi_major * semi_major - semi_minor * semi_minor) /
        (semi_minor * semi_minor);
    const double longitude = radial < 1.0e-9
        ? 0.0 : std::atan2(-position.z, position.x);

    double latitude = 0.0;
    if (radial < 1.0e-9) {
        latitude = std::copysign(pi * 0.5, position.y);
    } else {
        const double theta = std::atan2(position.y * semi_major, radial * semi_minor);
        const double sin_theta = std::sin(theta);
        const double cos_theta = std::cos(theta);
        latitude = std::atan2(
            position.y + second_eccentricity_squared * semi_minor *
                sin_theta * sin_theta * sin_theta,
            radial - eccentricity_squared * semi_major *
                cos_theta * cos_theta * cos_theta
        );
    }

    const double sin_latitude = std::sin(latitude);
    const double cos_latitude = std::cos(latitude);
    const double prime_vertical_radius = semi_major /
        std::sqrt(1.0 - eccentricity_squared * sin_latitude * sin_latitude);
    const double height = std::abs(cos_latitude) > 1.0e-8
        ? radial / cos_latitude - prime_vertical_radius
        : std::abs(position.y) - semi_minor;

    const GeodeticPosition result{
        latitude * radians_to_degrees,
        longitude * radians_to_degrees,
        height,
    };
    if (!std::isfinite(result.latitude_degrees) ||
        !std::isfinite(result.longitude_degrees) ||
        !std::isfinite(result.height_m)) {
        return std::nullopt;
    }
    return result;
}

std::optional<GlobalPosition> body_fixed_to_global(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    const BodyFixedPosition position
) noexcept {
    if (!planetary_body_desc_valid(body) || !valid_pose(body, pose) || !is_finite(position)) {
        return std::nullopt;
    }
    const GlobalVector offset = rotate(
        pose.body_to_global, {position.x, position.y, position.z}
    );
    const GlobalPosition result{
        pose.center.x + offset.x,
        pose.center.y + offset.y,
        pose.center.z + offset.z,
    };
    return vice::world::finite(result) ? std::optional<GlobalPosition>{result} : std::nullopt;
}

std::optional<BodyFixedPosition> global_to_body_fixed(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    const GlobalPosition position
) noexcept {
    if (!planetary_body_desc_valid(body) || !valid_pose(body, pose) || !vice::world::finite(position)) {
        return std::nullopt;
    }
    const GlobalVector delta{
        position.x - pose.center.x,
        position.y - pose.center.y,
        position.z - pose.center.z,
    };
    const GlobalVector local = rotate(pose.global_to_body, delta);
    const BodyFixedPosition result{local.x, local.y, local.z};
    return is_finite(result) ? std::optional<BodyFixedPosition>{result} : std::nullopt;
}

std::optional<GlobalPosition> geodetic_to_global(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    const GeodeticPosition position
) noexcept {
    const auto body_fixed = geodetic_to_body_fixed(body, position);
    if (!body_fixed.has_value()) return std::nullopt;
    return body_fixed_to_global(body, pose, *body_fixed);
}

std::optional<GeodeticPosition> global_to_geodetic(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    const GlobalPosition position
) noexcept {
    const auto body_fixed = global_to_body_fixed(body, pose, position);
    if (!body_fixed.has_value()) return std::nullopt;
    return body_fixed_to_geodetic(body, *body_fixed);
}

std::optional<GlobalVector> planetary_surface_normal_global(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    const double latitude_degrees,
    const double longitude_degrees
) noexcept {
    if (!planetary_body_desc_valid(body) || !valid_pose(body, pose) ||
        !std::isfinite(latitude_degrees) || !std::isfinite(longitude_degrees) ||
        latitude_degrees < -90.0 || latitude_degrees > 90.0 ||
        longitude_degrees < -180.0 || longitude_degrees > 180.0) {
        return std::nullopt;
    }
    const double latitude = latitude_degrees * degrees_to_radians;
    const double longitude = longitude_degrees * degrees_to_radians;
    const GlobalVector body_normal{
        std::cos(latitude) * std::cos(longitude),
        std::sin(latitude),
        -std::cos(latitude) * std::sin(longitude),
    };
    const GlobalVector world_normal = rotate(pose.body_to_global, body_normal);
    const double length = std::hypot(
        std::hypot(world_normal.x, world_normal.y), world_normal.z
    );
    if (!std::isfinite(length) || length <= 0.0) return std::nullopt;
    return GlobalVector{
        world_normal.x / length,
        world_normal.y / length,
        world_normal.z / length,
    };
}

std::optional<GlobalVector> planetary_gravity_acceleration(
    const PlanetaryBodyDesc& body,
    const GlobalPosition position
) noexcept {
    if (!planetary_body_desc_valid(body) || !vice::world::finite(position)) return std::nullopt;
    const GlobalVector relative{
        position.x - body.center.x,
        position.y - body.center.y,
        position.z - body.center.z,
    };
    const double radius = std::hypot(std::hypot(relative.x, relative.y), relative.z);
    if (!std::isfinite(radius) || radius < 1.0e-6) return std::nullopt;
    const double scale = -body.gravitational_parameter_m3_s2 / (radius * radius * radius);
    const GlobalVector result{
        relative.x * scale,
        relative.y * scale,
        relative.z * scale,
    };
    return is_finite(result) ? std::optional<GlobalVector>{result} : std::nullopt;
}

} // namespace vice::world
