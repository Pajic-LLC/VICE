#include <vice/runtime/planets.hpp>
#include <vice/runtime/star_catalog.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace vice::runtime {
namespace {

constexpr double pi = std::numbers::pi_v<double>;
constexpr double deg_to_rad = pi / 180.0;
constexpr double rad_to_deg = 180.0 / pi;
constexpr double obliquity_j2000_rad = 23.43928 * deg_to_rad;

struct KeplerElements {
    double a0, a_dot;         // semi-major axis (AU, AU/century)
    double e0, e_dot;         // eccentricity
    double i0, i_dot;         // inclination (deg, deg/century)
    double L0, L_dot;         // mean longitude (deg, deg/century)
    double wbar0, wbar_dot;   // longitude of perihelion (deg, deg/century)
    double omega0, omega_dot; // longitude of ascending node (deg, deg/century)
};

// JPL Table 1: Keplerian elements and rates for 1800 AD - 2050 AD (J2000.0).
constexpr KeplerElements kEarthElements{
    1.00000261,  0.00000562,
    0.01671123, -0.00004392,
   -0.00001531, -0.01294668,
  100.46457166, 35999.37244981,
  102.93768193,  0.32327364,
    0.0,         0.0,
};

constexpr std::array<KeplerElements, solar_system_planet_count> kPlanetElements{{
    // Mercury
    {0.38709927,  0.00000037, 0.20563593,  0.00001906, 7.00497902, -0.00594749,
     252.25032350, 149472.67411175,  77.45779628,  0.16047689,  48.33076593, -0.12534081},
    // Venus
    {0.72333566,  0.00000390, 0.00677672, -0.00004107, 3.39467605, -0.00078890,
     181.97909950,  58517.81538729, 131.60246718,  0.00268329,  76.67984255, -0.27769418},
    // Mars
    {1.52371034,  0.00001847, 0.09339410,  0.00007882, 1.84969142, -0.00813131,
      -4.55343205,  19140.30268499, -23.94362959,  0.44441088,  49.55953891, -0.29257343},
    // Jupiter
    {5.20288700, -0.00011607, 0.04838624, -0.00013253, 1.30439695, -0.00183714,
      34.39644051,   3034.74612775,  14.72847983,  0.21252668, 100.47390909,  0.20469106},
    // Saturn
    {9.53667594, -0.00125060, 0.05386179, -0.00050991, 2.48599187,  0.00193609,
      49.95424423,   1222.49362201,  92.59887831, -0.41897216, 113.66242448, -0.28867794},
}};

struct Vec3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

[[nodiscard]] double wrap_deg_180(double deg) noexcept {
    deg = std::fmod(deg + 180.0, 360.0);
    if (deg < 0.0) deg += 360.0;
    return deg - 180.0;
}

[[nodiscard]] Vec3d heliocentric_ecliptic_au(const KeplerElements& el, const double T) noexcept {
    const double a = el.a0 + el.a_dot * T;
    const double e = el.e0 + el.e_dot * T;
    const double I = (el.i0 + el.i_dot * T) * deg_to_rad;
    const double L = el.L0 + el.L_dot * T;
    const double wbar = el.wbar0 + el.wbar_dot * T;
    const double Omega = (el.omega0 + el.omega_dot * T) * deg_to_rad;
    const double omega = (wbar - (el.omega0 + el.omega_dot * T)) * deg_to_rad;

    const double M = wrap_deg_180(L - wbar) * deg_to_rad;
    double E = M + e * std::sin(M);
    for (int iter = 0; iter < 8; ++iter) {
        const double f = E - e * std::sin(E) - M;
        const double fp = 1.0 - e * std::cos(E);
        E -= f / std::max(fp, 1.0e-9);
    }

    const double x_orb = a * (std::cos(E) - e);
    const double y_orb = a * std::sqrt(std::max(1.0 - e * e, 0.0)) * std::sin(E);

    const double cos_w = std::cos(omega);
    const double sin_w = std::sin(omega);
    const double cos_O = std::cos(Omega);
    const double sin_O = std::sin(Omega);
    const double cos_I = std::cos(I);
    const double sin_I = std::sin(I);

    return {
        (cos_w * cos_O - sin_w * sin_O * cos_I) * x_orb +
            (-sin_w * cos_O - cos_w * sin_O * cos_I) * y_orb,
        (cos_w * sin_O + sin_w * cos_O * cos_I) * x_orb +
            (-sin_w * sin_O + cos_w * cos_O * cos_I) * y_orb,
        (sin_w * sin_I) * x_orb + (cos_w * sin_I) * y_orb,
    };
}

[[nodiscard]] math::Vec3 normalize_unit_luma(const math::Vec3 rgb) noexcept {
    const float luma = std::max(0.2126F * rgb.x + 0.7152F * rgb.y + 0.0722F * rgb.z, 1.0e-4F);
    return {rgb.x / luma, rgb.y / luma, rgb.z / luma};
}

[[nodiscard]] math::Vec3 planet_linear_rgb(const SolarSystemPlanet planet) noexcept {
    switch (planet) {
    case SolarSystemPlanet::mercury: return normalize_unit_luma({0.95F, 0.94F, 0.91F});
    case SolarSystemPlanet::venus:   return normalize_unit_luma({1.00F, 0.96F, 0.85F});
    case SolarSystemPlanet::mars:    return normalize_unit_luma({1.00F, 0.62F, 0.39F});
    case SolarSystemPlanet::jupiter: return normalize_unit_luma({1.00F, 0.90F, 0.78F});
    case SolarSystemPlanet::saturn:  return normalize_unit_luma({1.00F, 0.85F, 0.66F});
    }
    return {1.0F, 1.0F, 1.0F};
}

[[nodiscard]] float planet_apparent_magnitude(
    const SolarSystemPlanet planet,
    const double r_au,
    const double delta_au,
    const double phase_deg,
    const double saturn_ring_sin_beta
) noexcept {
    const double dist_term = 5.0 * std::log10(std::max(r_au * delta_au, 1.0e-6));
    const double i = std::clamp(phase_deg, 0.0, 180.0);
    const double i2 = i * i;
    const double i3 = i2 * i;
    double v = 0.0;
    switch (planet) {
    case SolarSystemPlanet::mercury:
        v = -0.60 + dist_term + 0.0380 * i - 2.73e-4 * i2 + 2.0e-6 * i3;
        break;
    case SolarSystemPlanet::venus:
        v = -4.40 + dist_term + 0.0009 * i + 2.39e-4 * i2 - 6.5e-7 * i3;
        break;
    case SolarSystemPlanet::mars:
        v = -1.52 + dist_term + 0.016 * i;
        break;
    case SolarSystemPlanet::jupiter:
        v = -9.40 + dist_term + 0.005 * i;
        break;
    case SolarSystemPlanet::saturn:
        // Mallama & Hilton (2018) Eq. 10: Saturn plus rings, valid for
        // geocentric phase angles below 6.5 deg (always true from Earth).
        // beta is the effective ring-plane inclination; 0 when the Sun and
        // Earth are on opposite sides of the ring plane (backlit rings).
        {
            const double sin_beta = std::clamp(saturn_ring_sin_beta, 0.0, 1.0);
            v = -8.914 + dist_term - 1.825 * sin_beta + 0.026 * i -
                0.378 * sin_beta * std::exp(-2.25 * i);
        }
        break;
    }
    return static_cast<float>(v);
}

} // namespace

RuntimePlanetsFrame evaluate_runtime_planets(const RuntimeCelestialFrame& celestial) noexcept {
    RuntimePlanetsFrame frame;
    const double T = (celestial.julian_day - 2'451'545.0) / 36'525.0;
    const Vec3d earth = heliocentric_ecliptic_au(kEarthElements, T);
    const double R = std::sqrt(earth.x * earth.x + earth.y * earth.y + earth.z * earth.z);

    const double cos_eps = std::cos(obliquity_j2000_rad);
    const double sin_eps = std::sin(obliquity_j2000_rad);

    for (std::size_t idx = 0; idx < solar_system_planet_count; ++idx) {
        const auto planet = static_cast<SolarSystemPlanet>(idx);
        const Vec3d p = heliocentric_ecliptic_au(kPlanetElements[idx], T);
        const double r = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);

        const double gx = p.x - earth.x;
        const double gy = p.y - earth.y;
        const double gz = p.z - earth.z;
        const double delta = std::max(std::sqrt(gx * gx + gy * gy + gz * gz), 1.0e-6);

        // Geocentric ecliptic -> J2000 equatorial.
        const double eq_x = gx / delta;
        const double eq_y = (gy * cos_eps - gz * sin_eps) / delta;
        const double eq_z = (gy * sin_eps + gz * cos_eps) / delta;

        double ra = std::atan2(eq_y, eq_x);
        if (ra < 0.0) ra += 2.0 * pi;
        const double dec = std::asin(std::clamp(eq_z, -1.0, 1.0));

        const double cos_phase = std::clamp(
            (r * r + delta * delta - R * R) / std::max(2.0 * r * delta, 1.0e-9),
            -1.0,
            1.0
        );
        const double phase_rad = std::acos(cos_phase);
        const double phase_deg = phase_rad * rad_to_deg;

        RuntimePlanetState state;
        state.planet = planet;
        state.equatorial_direction = math::normalize(math::Vec3{
            static_cast<float>(eq_x),
            static_cast<float>(eq_y),
            static_cast<float>(eq_z),
        });
        state.ra_radians = static_cast<float>(ra);
        state.dec_radians = static_cast<float>(dec);
        state.local_direction = equatorial_to_local_direction(state.equatorial_direction, celestial);
        state.altitude_radians = std::asin(std::clamp(state.local_direction.y, -1.0F, 1.0F));
        state.heliocentric_distance_au = static_cast<float>(r);
        state.geocentric_distance_au = static_cast<float>(delta);
        state.phase_angle_radians = static_cast<float>(phase_rad);
        state.illuminated_fraction = static_cast<float>(0.5 * (1.0 + cos_phase));
        double ring_sin_beta = 0.0;
        if (planet == SolarSystemPlanet::saturn) {
            // Saturn's north pole (IAU): RA 40.589 deg, Dec 83.537 deg, J2000.
            constexpr double pole_ra = 40.589 * deg_to_rad;
            constexpr double pole_dec = 83.537 * deg_to_rad;
            const double pole[3] = {
                std::cos(pole_dec) * std::cos(pole_ra),
                std::cos(pole_dec) * std::sin(pole_ra),
                std::sin(pole_dec),
            };
            // Ecliptic -> equatorial for the heliocentric Saturn vector.
            const double sun_eq[3] = {
                -p.x,
                -(p.y * cos_eps - p.z * sin_eps),
                -(p.y * sin_eps + p.z * cos_eps),
            };
            const double earth_eq[3] = {-gx, -eq_y * delta, -eq_z * delta};
            const double sun_len = std::max(r, 1.0e-9);
            const double sin_beta_sun =
                (sun_eq[0] * pole[0] + sun_eq[1] * pole[1] + sun_eq[2] * pole[2]) / sun_len;
            const double sin_beta_earth =
                (earth_eq[0] * pole[0] + earth_eq[1] * pole[1] + earth_eq[2] * pole[2]) / delta;
            if (sin_beta_sun * sin_beta_earth > 0.0) {
                ring_sin_beta = std::sqrt(std::abs(sin_beta_sun * sin_beta_earth));
            }
            state.saturn_ring_tilt_radians =
                static_cast<float>(std::asin(std::clamp(sin_beta_earth, -1.0, 1.0)));
        }
        state.apparent_magnitude =
            planet_apparent_magnitude(planet, r, delta, phase_deg, ring_sin_beta);
        state.linear_rgb = planet_linear_rgb(planet);
        frame.planets[idx] = state;
    }
    return frame;
}

} // namespace vice::runtime
