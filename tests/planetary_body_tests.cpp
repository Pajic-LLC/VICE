#include <vice/world/planetary_body.hpp>

#include <cassert>
#include <cmath>
#include <iostream>
#include <numbers>

namespace {

bool near(const double left, const double right, const double tolerance = 1.0e-7) {
    return std::abs(left - right) <= tolerance;
}

double length(const vice::world::GlobalVector value) {
    return std::hypot(std::hypot(value.x, value.y), value.z);
}

} // namespace

int main() {
    using namespace vice::world;

    constexpr double epoch = 946'728'000.0;
    constexpr double pi = 3.14159265358979323846;
    PlanetaryBodyDesc earth;
    PersistentId::Bytes body_id_bytes{};
    body_id_bytes[15] = 1U;
    earth.id = PersistentId{body_id_bytes};
    earth.center = {1.0e9, 2.0e6, -2.0e9};

    assert(planetary_body_desc_valid(earth));
    assert(!planetary_body_desc_valid(PlanetaryBodyDesc{}));

    const auto initial_pose = evaluate_planetary_body_pose(earth, epoch);
    assert(initial_pose.has_value());
    assert(near(initial_pose->body_to_global.x, 0.0));
    assert(near(initial_pose->body_to_global.y, 0.0));
    assert(near(initial_pose->body_to_global.z, 0.0));
    assert(near(initial_pose->body_to_global.w, 1.0));

    auto mismatched_pose = *initial_pose;
    mismatched_pose.body_id = PersistentId{};
    assert(!body_fixed_to_global(earth, mismatched_pose, {1.0, 0.0, 0.0}).has_value());
    mismatched_pose = *initial_pose;
    mismatched_pose.global_to_body.w = 0.0;
    assert(!body_fixed_to_global(earth, mismatched_pose, {1.0, 0.0, 0.0}).has_value());

    const auto equator = geodetic_to_body_fixed(earth, {0.0, 0.0, 0.0});
    const auto east_quarter = geodetic_to_body_fixed(earth, {0.0, 90.0, 0.0});
    const auto north_pole = geodetic_to_body_fixed(earth, {90.0, 0.0, 0.0});
    assert(equator.has_value() && east_quarter.has_value() && north_pole.has_value());
    assert(near(equator->x, earth.equatorial_radius_m, 1.0e-6));
    assert(near(equator->y, 0.0));
    assert(near(east_quarter->x, 0.0, 1.0e-7));
    assert(near(east_quarter->z, -earth.equatorial_radius_m, 1.0e-6));
    assert(near(north_pole->y, earth.polar_radius_m, 1.0e-6));

    const GeodeticPosition south_florida{25.86, -80.28, 5.0};
    const auto geodetic_body = geodetic_to_body_fixed(earth, south_florida);
    assert(geodetic_body.has_value());
    const auto geodetic_round_trip = body_fixed_to_geodetic(earth, *geodetic_body);
    assert(geodetic_round_trip.has_value());
    assert(near(geodetic_round_trip->latitude_degrees, south_florida.latitude_degrees, 1.0e-8));
    assert(near(geodetic_round_trip->longitude_degrees, south_florida.longitude_degrees, 1.0e-8));
    assert(near(geodetic_round_trip->height_m, south_florida.height_m, 0.01));

    const auto world_position = geodetic_to_global(earth, *initial_pose, south_florida);
    assert(world_position.has_value());
    const auto global_round_trip = global_to_geodetic(earth, *initial_pose, *world_position);
    assert(global_round_trip.has_value());
    assert(near(global_round_trip->latitude_degrees, south_florida.latitude_degrees, 1.0e-7));
    assert(near(global_round_trip->longitude_degrees, south_florida.longitude_degrees, 1.0e-7));
    assert(near(global_round_trip->height_m, south_florida.height_m, 0.02));

    const auto quarter_rotation = evaluate_planetary_body_pose(
        earth, epoch + earth.rotation_period_seconds * 0.25
    );
    assert(quarter_rotation.has_value());
    const auto spun_prime_meridian = body_fixed_to_global(
        earth, *quarter_rotation, {earth.equatorial_radius_m, 0.0, 0.0}
    );
    assert(spun_prime_meridian.has_value());
    assert(near(spun_prime_meridian->x - earth.center.x, 0.0, 1.0e-4));
    assert(near(spun_prime_meridian->z - earth.center.z, -earth.equatorial_radius_m, 1.0e-6));

    auto retrograde = earth;
    retrograde.rotation_period_seconds = -earth.rotation_period_seconds;
    const auto retrograde_pose = evaluate_planetary_body_pose(
        retrograde, epoch + std::abs(retrograde.rotation_period_seconds) * 0.25
    );
    assert(retrograde_pose.has_value());
    const auto retrograde_prime_meridian = body_fixed_to_global(
        retrograde, *retrograde_pose, {earth.equatorial_radius_m, 0.0, 0.0}
    );
    assert(retrograde_prime_meridian.has_value());
    assert(near(
        retrograde_prime_meridian->z - retrograde.center.z,
        earth.equatorial_radius_m,
        1.0e-6
    ));

    const auto normal = planetary_surface_normal_global(
        earth, *quarter_rotation, 0.0, 0.0
    );
    assert(normal.has_value());
    assert(near(length(*normal), 1.0));
    assert(near(normal->z, -1.0, 1.0e-8));

    const GlobalPosition one_equatorial_radius{
        earth.center.x + earth.equatorial_radius_m,
        earth.center.y,
        earth.center.z,
    };
    const auto gravity = planetary_gravity_acceleration(earth, one_equatorial_radius);
    assert(gravity.has_value());
    assert(gravity->x < 0.0);
    assert(near(length(*gravity),
        earth.gravitational_parameter_m3_s2 /
            (earth.equatorial_radius_m * earth.equatorial_radius_m),
        1.0e-9
    ));
    assert(!planetary_gravity_acceleration(earth, earth.center).has_value());

    assert(!geodetic_to_body_fixed(earth, {91.0, 0.0, 0.0}).has_value());
    assert(!geodetic_to_body_fixed(earth, {0.0, 181.0, 0.0}).has_value());
    assert(!geodetic_to_body_fixed(earth, {0.0, 0.0, -earth.polar_radius_m}).has_value());
    assert(!body_fixed_to_geodetic(earth, {}).has_value());
    assert(!evaluate_planetary_body_pose(earth, std::nan("")).has_value());

    auto invalid = earth;
    invalid.polar_radius_m = invalid.equatorial_radius_m + 1.0;
    assert(!planetary_body_desc_valid(invalid));
    invalid = earth;
    invalid.rotation_period_seconds = 0.0;
    assert(!planetary_body_desc_valid(invalid));
    invalid = earth;
    invalid.gravitational_parameter_m3_s2 = 0.0;
    assert(!planetary_body_desc_valid(invalid));

    assert(near(pi, std::numbers::pi_v<double>, 1.0e-14));
    std::cout << "planetary body frame, geodetic conversion, spin and gravity queries passed\n";
    return 0;
}
