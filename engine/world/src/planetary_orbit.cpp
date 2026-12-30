#include <vice/world/planetary_orbit.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace vice::world {
namespace {

constexpr double pi = std::numbers::pi_v<double>;
constexpr double two_pi = 2.0 * pi;
constexpr double degrees_to_radians = pi / 180.0;

[[nodiscard]] double wrap_degrees(const double value) noexcept {
    return std::remainder(value, 360.0);
}

[[nodiscard]] double wrap_radians(const double value) noexcept {
    return std::remainder(value, two_pi);
}

[[nodiscard]] double solve_eccentric_anomaly(
    const double mean_anomaly,
    const double eccentricity
) noexcept {
    // Kepler's equation is monotonic for 0 <= e < 1. A safeguarded Newton
    // iteration converges quickly for ordinary orbits and retains a bisection
    // fallback for high-eccentricity cases near periapsis.
    double lower = -pi;
    double upper = pi;
    double estimate = mean_anomaly;
    if (eccentricity >= 0.8) {
        estimate += std::copysign(0.85 * eccentricity, std::sin(mean_anomaly));
        estimate = std::clamp(estimate, lower, upper);
    }

    for (unsigned iteration = 0U; iteration < 32U; ++iteration) {
        const double residual = estimate -
            eccentricity * std::sin(estimate) - mean_anomaly;
        if (std::abs(residual) <= 1.0e-14) return estimate;

        if (residual > 0.0) upper = estimate;
        else lower = estimate;

        const double derivative = 1.0 - eccentricity * std::cos(estimate);
        const double newton = estimate - residual / derivative;
        if (!std::isfinite(newton) || newton <= lower || newton >= upper) {
            estimate = 0.5 * (lower + upper);
        } else {
            estimate = newton;
        }
    }

    // This path is exceptional, but a final bounded solve avoids returning a
    // partially converged state for extremely eccentric valid input.
    for (unsigned iteration = 0U; iteration < 64U; ++iteration) {
        estimate = 0.5 * (lower + upper);
        const double residual = estimate -
            eccentricity * std::sin(estimate) - mean_anomaly;
        if (std::abs(residual) <= 1.0e-14) break;
        if (residual > 0.0) upper = estimate;
        else lower = estimate;
    }
    return estimate;
}

[[nodiscard]] GlobalVector rotate_orbital_vector(
    const GlobalVector value,
    const double argument_of_periapsis,
    const double inclination,
    const double ascending_node
) noexcept {
    // Perifocal Y is zero. Positive rotations about the inertial +Y pole
    // advance prograde motion from +X toward -Z.
    const double cos_argument = std::cos(argument_of_periapsis);
    const double sin_argument = std::sin(argument_of_periapsis);
    const double x_periapsis =
        cos_argument * value.x + sin_argument * value.z;
    const double z_periapsis =
        -sin_argument * value.x + cos_argument * value.z;

    const double cos_inclination = std::cos(inclination);
    const double sin_inclination = std::sin(inclination);
    const double y_inclined =
        cos_inclination * value.y - sin_inclination * z_periapsis;
    const double z_inclined =
        sin_inclination * value.y + cos_inclination * z_periapsis;

    const double cos_node = std::cos(ascending_node);
    const double sin_node = std::sin(ascending_node);
    return {
        cos_node * x_periapsis + sin_node * z_inclined,
        y_inclined,
        -sin_node * x_periapsis + cos_node * z_inclined,
    };
}

[[nodiscard]] bool is_finite_vector(const GlobalVector value) noexcept {
    return std::isfinite(value.x) &&
        std::isfinite(value.y) &&
        std::isfinite(value.z);
}

} // namespace

bool planetary_orbit_elements_valid(
    const PlanetaryOrbitElements& elements,
    const double central_gravitational_parameter_m3_s2
) noexcept {
    return std::isfinite(elements.semi_major_axis_m) &&
        elements.semi_major_axis_m >= 1.0 &&
        elements.semi_major_axis_m <= 1.0e16 &&
        std::isfinite(elements.eccentricity) &&
        elements.eccentricity >= 0.0 &&
        elements.eccentricity < 1.0 &&
        std::isfinite(elements.inclination_degrees) &&
        std::abs(elements.inclination_degrees) <= 1.0e12 &&
        std::isfinite(elements.ascending_node_degrees) &&
        std::abs(elements.ascending_node_degrees) <= 1.0e12 &&
        std::isfinite(elements.argument_of_periapsis_degrees) &&
        std::abs(elements.argument_of_periapsis_degrees) <= 1.0e12 &&
        std::isfinite(elements.mean_anomaly_degrees_at_epoch) &&
        std::abs(elements.mean_anomaly_degrees_at_epoch) <= 1.0e12 &&
        std::isfinite(elements.epoch_unix_seconds) &&
        std::abs(elements.epoch_unix_seconds) <= 1.0e15 &&
        std::isfinite(central_gravitational_parameter_m3_s2) &&
        central_gravitational_parameter_m3_s2 > 0.0 &&
        central_gravitational_parameter_m3_s2 <= 1.0e40;
}

std::optional<PlanetaryOrbitState> evaluate_planetary_orbit(
    const PlanetaryOrbitElements& elements,
    const double central_gravitational_parameter_m3_s2,
    const double unix_time_seconds
) noexcept {
    if (!planetary_orbit_elements_valid(elements, central_gravitational_parameter_m3_s2) ||
        !std::isfinite(unix_time_seconds) ||
        std::abs(unix_time_seconds) > 1.0e15) {
        return std::nullopt;
    }

    const double semi_major_axis = elements.semi_major_axis_m;
    const double eccentricity = elements.eccentricity;
    const double mean_motion = std::sqrt(
        central_gravitational_parameter_m3_s2 /
        (semi_major_axis * semi_major_axis * semi_major_axis)
    );
    if (!std::isfinite(mean_motion) || mean_motion <= 0.0) return std::nullopt;

    const double period = two_pi / mean_motion;
    if (!std::isfinite(period) || period < 1.0e-6 || period > 1.0e18) {
        return std::nullopt;
    }

    // Reduce elapsed time before multiplying by mean motion. This prevents
    // loss of phase precision when the simulation runs far from the element
    // epoch or replays a long-running save.
    const double elapsed = std::remainder(
        unix_time_seconds - elements.epoch_unix_seconds,
        period
    );
    const double mean_anomaly = wrap_radians(
        wrap_degrees(elements.mean_anomaly_degrees_at_epoch) * degrees_to_radians +
        mean_motion * elapsed
    );
    const double eccentric_anomaly = solve_eccentric_anomaly(
        mean_anomaly, eccentricity
    );

    const double eccentric_scale = std::sqrt(
        std::max(0.0, 1.0 - eccentricity * eccentricity)
    );
    const double denominator = 1.0 -
        eccentricity * std::cos(eccentric_anomaly);
    if (!std::isfinite(denominator) || denominator <= 0.0) {
        return std::nullopt;
    }

    const GlobalVector perifocal_position{
        semi_major_axis * (std::cos(eccentric_anomaly) - eccentricity),
        0.0,
        -semi_major_axis * eccentric_scale * std::sin(eccentric_anomaly),
    };
    const double velocity_scale = semi_major_axis * mean_motion / denominator;
    const GlobalVector perifocal_velocity{
        -velocity_scale * std::sin(eccentric_anomaly),
        0.0,
        -velocity_scale * eccentric_scale * std::cos(eccentric_anomaly),
    };

    const double argument = wrap_degrees(elements.argument_of_periapsis_degrees) *
        degrees_to_radians;
    const double inclination = wrap_degrees(elements.inclination_degrees) *
        degrees_to_radians;
    const double node = wrap_degrees(elements.ascending_node_degrees) *
        degrees_to_radians;
    const GlobalVector position = rotate_orbital_vector(
        perifocal_position, argument, inclination, node
    );
    const GlobalVector velocity = rotate_orbital_vector(
        perifocal_velocity, argument, inclination, node
    );
    if (!is_finite_vector(position) || !is_finite_vector(velocity)) return std::nullopt;

    const double true_anomaly = std::atan2(
        eccentric_scale * std::sin(eccentric_anomaly),
        std::cos(eccentric_anomaly) - eccentricity
    );
    return PlanetaryOrbitState{
        .relative_position_m = position,
        .relative_velocity_m_s = velocity,
        .mean_anomaly_radians = mean_anomaly,
        .eccentric_anomaly_radians = eccentric_anomaly,
        .true_anomaly_radians = true_anomaly,
        .orbital_period_seconds = period,
    };
}

std::optional<PlanetaryOrbitState> evaluate_planetary_orbit(
    const PlanetaryOrbitElements& elements,
    const double central_gravitational_parameter_m3_s2,
    const WorldClock& clock,
    const double simulation_epoch_unix_seconds
) noexcept {
    if (!valid(clock) || !std::isfinite(simulation_epoch_unix_seconds) ||
        std::abs(simulation_epoch_unix_seconds) > 1.0e15) {
        return std::nullopt;
    }
    const double simulation_seconds =
        static_cast<double>(clock.ticks) /
        static_cast<double>(world_ticks_per_second);
    const double unix_time_seconds =
        simulation_epoch_unix_seconds + simulation_seconds;
    if (!std::isfinite(unix_time_seconds) ||
        std::abs(unix_time_seconds) > 1.0e15) {
        return std::nullopt;
    }
    return evaluate_planetary_orbit(
        elements,
        central_gravitational_parameter_m3_s2,
        unix_time_seconds
    );
}

} // namespace vice::world
