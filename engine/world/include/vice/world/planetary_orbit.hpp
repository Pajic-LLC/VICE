#pragma once

#include <vice/world/clock.hpp>
#include <vice/world/planetary_body.hpp>

#include <optional>

namespace vice::world {

// Osculating elliptic elements in a right-handed inertial frame whose +Y axis
// is the reference pole. At zero inclination and node, prograde motion runs
// from +X toward -Z. Angles are degrees; distances are metres.
struct PlanetaryOrbitElements {
    double semi_major_axis_m = 0.0;
    double eccentricity = 0.0;
    double inclination_degrees = 0.0;
    double ascending_node_degrees = 0.0;
    double argument_of_periapsis_degrees = 0.0;
    double mean_anomaly_degrees_at_epoch = 0.0;
    double epoch_unix_seconds = 946'728'000.0;
};

struct PlanetaryOrbitState {
    // Position and velocity relative to the central body's inertial frame.
    GlobalVector relative_position_m{};
    GlobalVector relative_velocity_m_s{};
    double mean_anomaly_radians = 0.0;
    double eccentric_anomaly_radians = 0.0;
    double true_anomaly_radians = 0.0;
    double orbital_period_seconds = 0.0;
};

// Elliptic two-body propagation. The central body's gravitational parameter
// is supplied explicitly so the same elements type works for moons, planets,
// spacecraft and test fixtures. This is not an N-body or navigation-grade
// ephemeris; perturbations and secular element changes are host-owned.
[[nodiscard]] bool planetary_orbit_elements_valid(
    const PlanetaryOrbitElements& elements,
    double central_gravitational_parameter_m3_s2
) noexcept;

[[nodiscard]] std::optional<PlanetaryOrbitState> evaluate_planetary_orbit(
    const PlanetaryOrbitElements& elements,
    double central_gravitational_parameter_m3_s2,
    double unix_time_seconds
) noexcept;

// Converts the simulation's integer WorldClock ticks using an explicit Unix
// epoch. Paused clocks naturally return the same orbital state.
[[nodiscard]] std::optional<PlanetaryOrbitState> evaluate_planetary_orbit(
    const PlanetaryOrbitElements& elements,
    double central_gravitational_parameter_m3_s2,
    const WorldClock& clock,
    double simulation_epoch_unix_seconds
) noexcept;

} // namespace vice::world
