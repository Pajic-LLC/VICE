#include <vice/world/planetary_orbit.hpp>

#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

namespace {

bool near(const double left, const double right, const double tolerance = 1.0e-8) {
    return std::abs(left - right) <= tolerance;
}

double length(const vice::world::GlobalVector value) {
    return std::hypot(std::hypot(value.x, value.y), value.z);
}

} // namespace

int main() {
    using namespace vice::world;

    constexpr double epoch = 946'728'000.0;
    constexpr double mu_earth = 3.986004418e14;
    constexpr double semi_major = 7'000'000.0;

    PlanetaryOrbitElements circular{
        .semi_major_axis_m = semi_major,
        .eccentricity = 0.0,
        .epoch_unix_seconds = epoch,
    };
    assert(planetary_orbit_elements_valid(circular, mu_earth));

    const auto initial = evaluate_planetary_orbit(circular, mu_earth, epoch);
    assert(initial.has_value());
    assert(near(initial->relative_position_m.x, semi_major, 1.0e-6));
    assert(near(initial->relative_position_m.y, 0.0));
    assert(near(initial->relative_position_m.z, 0.0));
    assert(near(initial->relative_velocity_m_s.x, 0.0));
    assert(near(initial->relative_velocity_m_s.y, 0.0));
    assert(initial->relative_velocity_m_s.z < 0.0);

    const double quarter_period = initial->orbital_period_seconds * 0.25;
    const auto quarter = evaluate_planetary_orbit(
        circular, mu_earth, epoch + quarter_period
    );
    assert(quarter.has_value());
    // Absolute Unix timestamps are doubles, so adding the quarter-period to a
    // large epoch quantizes the requested instant by a fraction of an ULP.
    assert(near(quarter->relative_position_m.x, 0.0, 1.0e-3));
    assert(near(quarter->relative_position_m.y, 0.0, 1.0e-6));
    assert(near(quarter->relative_position_m.z, -semi_major, 1.0e-5));
    assert(near(quarter->relative_velocity_m_s.x,
        -length(initial->relative_velocity_m_s), 1.0e-7));

    const auto full_period = evaluate_planetary_orbit(
        circular, mu_earth, epoch + initial->orbital_period_seconds
    );
    assert(full_period.has_value());
    assert(near(full_period->relative_position_m.x,
        initial->relative_position_m.x, 1.0e-6));
    assert(near(full_period->relative_position_m.z,
        initial->relative_position_m.z, 1.0e-4));
    assert(near(full_period->relative_velocity_m_s.z,
        initial->relative_velocity_m_s.z, 1.0e-10));

    auto ellipse = circular;
    ellipse.semi_major_axis_m = 10'000'000.0;
    ellipse.eccentricity = 0.5;
    const auto periapsis = evaluate_planetary_orbit(ellipse, mu_earth, epoch);
    assert(periapsis.has_value());
    assert(near(periapsis->relative_position_m.x, 5'000'000.0, 1.0e-6));
    assert(near(periapsis->relative_position_m.z, 0.0));
    const auto apoapsis = evaluate_planetary_orbit(
        ellipse, mu_earth, epoch + periapsis->orbital_period_seconds * 0.5
    );
    assert(apoapsis.has_value());
    assert(near(apoapsis->relative_position_m.x, -15'000'000.0, 1.0e-5));
    // Absolute Unix time is double precision; preserve a tight tolerance at the zero crossing.
    assert(near(apoapsis->relative_position_m.z, 0.0, 1.0e-4));
    assert(length(periapsis->relative_velocity_m_s) >
        length(apoapsis->relative_velocity_m_s));
    assert(near(length(periapsis->relative_position_m),
        ellipse.semi_major_axis_m * (1.0 - ellipse.eccentricity), 1.0e-6));
    assert(near(length(apoapsis->relative_position_m),
        ellipse.semi_major_axis_m * (1.0 + ellipse.eccentricity), 1.0e-5));

    auto inclined = circular;
    inclined.inclination_degrees = 30.0;
    const auto inclined_quarter = evaluate_planetary_orbit(
        inclined, mu_earth, epoch + initial->orbital_period_seconds * 0.25
    );
    assert(inclined_quarter.has_value());
    assert(near(inclined_quarter->relative_position_m.y,
        semi_major * 0.5, 1.0e-3));
    assert(near(inclined_quarter->relative_position_m.z,
        -semi_major * std::cos(30.0 * 3.14159265358979323846 / 180.0),
        1.0e-3));

    auto rotated = circular;
    rotated.ascending_node_degrees = 90.0;
    const auto node_rotation = evaluate_planetary_orbit(rotated, mu_earth, epoch);
    assert(node_rotation.has_value());
    assert(near(node_rotation->relative_position_m.x, 0.0, 1.0e-6));
    assert(near(node_rotation->relative_position_m.z, -semi_major, 1.0e-6));

    const auto high_eccentricity = [&] {
        auto value = circular;
        value.eccentricity = 0.9999;
        value.mean_anomaly_degrees_at_epoch = 0.01;
        return evaluate_planetary_orbit(value, mu_earth, epoch);
    }();
    assert(high_eccentricity.has_value());
    assert(std::isfinite(high_eccentricity->relative_position_m.x));
    assert(std::isfinite(high_eccentricity->relative_velocity_m_s.z));

    const auto long_replay = evaluate_planetary_orbit(
        circular, mu_earth,
        epoch + initial->orbital_period_seconds * 1'000'000.0
    );
    assert(long_replay.has_value());
    assert(near(long_replay->relative_position_m.x, initial->relative_position_m.x, 1.0e-3));
    assert(near(long_replay->relative_position_m.z, initial->relative_position_m.z, 1.0e-3));

    WorldClock clock{};
    clock.ticks = static_cast<std::uint64_t>(
        std::llround(quarter_period * static_cast<double>(world_ticks_per_second))
    );
    const auto clock_quarter = evaluate_planetary_orbit(
        circular, mu_earth, clock, epoch
    );
    assert(clock_quarter.has_value());
    assert(near(clock_quarter->relative_position_m.z, -semi_major, 0.1));
    clock.paused = true;
    const auto paused_a = evaluate_planetary_orbit(
        circular, mu_earth, clock, epoch
    );
    const auto paused_b = evaluate_planetary_orbit(
        circular, mu_earth, clock, epoch
    );
    assert(paused_a.has_value() && paused_b.has_value());
    assert(paused_a->relative_position_m == paused_b->relative_position_m);

    auto invalid = circular;
    invalid.eccentricity = 1.0;
    assert(!planetary_orbit_elements_valid(invalid, mu_earth));
    assert(!evaluate_planetary_orbit(invalid, mu_earth, epoch).has_value());
    invalid = circular;
    invalid.semi_major_axis_m = 0.0;
    assert(!evaluate_planetary_orbit(invalid, mu_earth, epoch).has_value());
    invalid = circular;
    assert(!evaluate_planetary_orbit(invalid, 0.0, epoch).has_value());
    assert(!evaluate_planetary_orbit(circular, mu_earth, std::nan("")).has_value());
    auto invalid_clock = WorldClock{};
    invalid_clock.input_fraction = std::numeric_limits<double>::quiet_NaN();
    assert(!evaluate_planetary_orbit(
        circular, mu_earth, invalid_clock, epoch
    ).has_value());

    const auto deterministic_a = evaluate_planetary_orbit(circular, mu_earth, epoch + 1234.5);
    const auto deterministic_b = evaluate_planetary_orbit(circular, mu_earth, epoch + 1234.5);
    assert(deterministic_a.has_value() && deterministic_b.has_value());
    assert(deterministic_a->relative_position_m == deterministic_b->relative_position_m);
    assert(deterministic_a->relative_velocity_m_s == deterministic_b->relative_velocity_m_s);

    std::cout << "deterministic elliptic orbital propagation and WorldClock integration passed\n";
    return 0;
}
