#include <vice/world/planetary_system.hpp>

#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

namespace {

vice::world::PersistentId make_id(const std::size_t value) {
    vice::world::PersistentId::Bytes bytes{};
    bytes[14] = static_cast<std::uint8_t>((value >> 8U) & 0xffU);
    bytes[15] = static_cast<std::uint8_t>(value & 0xffU);
    return vice::world::PersistentId{bytes};
}

bool near(const double left, const double right, const double tolerance = 1.0e-7) {
    return std::abs(left - right) <= tolerance;
}

} // namespace

int main() {
    using namespace vice::world;

    constexpr double epoch = 1'735'732'800.0;
    constexpr double mu_sun = 1.32712440018e20;
    constexpr double mu_earth = 3.986004418e14;
    constexpr double au = 149'597'870'700.0;

    PlanetaryBodyDesc sun;
    sun.id = make_id(1U);
    sun.center = {1.0e9, 2.0e8, -3.0e9};
    sun.equatorial_radius_m = 696'340'000.0;
    sun.polar_radius_m = 696'340'000.0;
    sun.gravitational_parameter_m3_s2 = mu_sun;

    PlanetaryBodyDesc earth;
    earth.id = make_id(2U);
    earth.gravitational_parameter_m3_s2 = mu_earth;
    PlanetaryOrbitElements earth_orbit{
        .semi_major_axis_m = au,
        .eccentricity = 0.0167,
        .epoch_unix_seconds = epoch,
    };

    PlanetaryBodyDesc moon;
    moon.id = make_id(3U);
    moon.gravitational_parameter_m3_s2 = 4.9048695e12;
    PlanetaryOrbitElements moon_orbit{
        .semi_major_axis_m = 384'400'000.0,
        .eccentricity = 0.0549,
        .inclination_degrees = 5.145,
        .ascending_node_degrees = 125.0,
        .argument_of_periapsis_degrees = 318.0,
        .mean_anomaly_degrees_at_epoch = 20.0,
        .epoch_unix_seconds = epoch,
    };

    // Deliberately provide child-before-parent order. Output order is retained,
    // while recursive resolution still calculates the Sun -> Earth -> Moon.
    const std::vector<PlanetarySystemBodyDesc> descriptions{
        {.body = moon, .parent_id = earth.id, .orbit = moon_orbit},
        {.body = sun},
        {.body = earth, .parent_id = sun.id, .orbit = earth_orbit},
    };
    const auto frame = evaluate_planetary_system(descriptions, epoch);
    assert(frame);
    assert(frame.bodies.size() == 3U);
    assert(frame.bodies[0].body.id == moon.id);
    assert(frame.bodies[1].body.id == sun.id);
    assert(frame.bodies[2].body.id == earth.id);

    const auto* sun_state = frame.find(sun.id);
    const auto* earth_state = frame.find(earth.id);
    const auto* moon_state = frame.find(moon.id);
    assert(sun_state != nullptr && earth_state != nullptr && moon_state != nullptr);
    assert(sun_state->body.center == sun.center);
    assert(earth_state->pose.center == earth_state->body.center);
    assert(moon_state->pose.center == moon_state->body.center);

    const auto expected_earth = evaluate_planetary_orbit(
        earth_orbit, mu_sun, epoch
    );
    const auto expected_moon = evaluate_planetary_orbit(
        moon_orbit, mu_earth, epoch
    );
    assert(expected_earth.has_value() && expected_moon.has_value());
    assert(near(
        earth_state->body.center.x,
        sun.center.x + expected_earth->relative_position_m.x,
        1.0e-5
    ));
    assert(near(
        earth_state->body.center.z,
        sun.center.z + expected_earth->relative_position_m.z,
        1.0e-5
    ));
    assert(near(
        moon_state->body.center.y,
        earth_state->body.center.y + expected_moon->relative_position_m.y,
        1.0e-5
    ));
    assert(near(
        moon_state->global_velocity_m_s.x,
        earth_state->global_velocity_m_s.x + expected_moon->relative_velocity_m_s.x,
        1.0e-8
    ));
    assert(std::isfinite(moon_state->global_velocity_m_s.z));

    const auto* repeated = frame.find(moon.id);
    assert(repeated != nullptr);
    assert(repeated->body.center == moon_state->body.center);

    WorldClock clock{};
    const auto at_epoch = evaluate_planetary_system(
        descriptions, clock, epoch
    );
    assert(at_epoch);
    assert(at_epoch.find(earth.id)->body.center == earth_state->body.center);
    clock.ticks = 86'400ULL * world_ticks_per_second;
    const auto next_day = evaluate_planetary_system(
        descriptions, clock, epoch
    );
    assert(next_day);
    assert(next_day.find(earth.id)->body.center != earth_state->body.center);
    assert(next_day.find(moon.id)->body.center != moon_state->body.center);

    const auto deterministic_a = evaluate_planetary_system(descriptions, epoch + 1234.0);
    const auto deterministic_b = evaluate_planetary_system(descriptions, epoch + 1234.0);
    assert(deterministic_a && deterministic_b);
    assert(deterministic_a.find(moon.id)->body.center ==
        deterministic_b.find(moon.id)->body.center);

    auto invalid = descriptions;
    invalid[0].parent_id = make_id(99U);
    assert(!evaluate_planetary_system(invalid, epoch));
    invalid = descriptions;
    invalid[0].parent_id = moon.id;
    assert(!evaluate_planetary_system(invalid, epoch));
    invalid = descriptions;
    invalid[0].orbit.reset();
    assert(!evaluate_planetary_system(invalid, epoch));
    invalid = descriptions;
    invalid[0].body.id = earth.id;
    assert(!evaluate_planetary_system(invalid, epoch));
    invalid = descriptions;
    invalid[2].parent_id = moon.id;
    assert(!evaluate_planetary_system(invalid, epoch)); // Earth <-> Moon cycle.
    invalid = descriptions;
    invalid[0].body.id = earth.id;
    assert(!evaluate_planetary_system(invalid, epoch)); // Duplicate persistent ID.

    std::vector<PlanetarySystemBodyDesc> deep_hierarchy(258U);
    for (std::size_t index = 0U; index < deep_hierarchy.size(); ++index) {
        deep_hierarchy[index].body.id = make_id(index + 10U);
        if (index > 0U) {
            deep_hierarchy[index].parent_id = deep_hierarchy[index - 1U].body.id;
            deep_hierarchy[index].orbit = PlanetaryOrbitElements{
                .semi_major_axis_m = 10'000.0,
                .epoch_unix_seconds = epoch,
            };
        }
    }
    assert(!evaluate_planetary_system(deep_hierarchy, epoch));

    WorldClock bad_clock{};
    bad_clock.input_fraction = std::numeric_limits<double>::quiet_NaN();
    assert(!evaluate_planetary_system(descriptions, bad_clock, epoch));
    assert(!evaluate_planetary_system(descriptions, std::nan("")));

    std::cout << "hierarchical star, planet and moon propagation passed\n";
    return 0;
}
