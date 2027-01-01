#include <vice/runtime/astronomy.hpp>
#include <vice/world/clock.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace vice::runtime {
namespace {

constexpr double pi = std::numbers::pi_v<double>;
constexpr double degrees_to_radians = pi / 180.0;
constexpr double seconds_per_day = 86'400.0;
constexpr double julian_unix_epoch = 2'440'587.5;
constexpr double earth_radius_km = 6'378.14;
constexpr double moon_radius_km = 1'737.4;

[[nodiscard]] double wrap_degrees(double value) noexcept {
    value = std::fmod(value, 360.0);
    return value < 0.0 ? value + 360.0 : value;
}

[[nodiscard]] double wrap_radians(double value) noexcept {
    value = std::fmod(value, 2.0 * pi);
    return value < 0.0 ? value + 2.0 * pi : value;
}

[[nodiscard]] double signed_radians(double value) noexcept {
    value = wrap_radians(value + pi) - pi;
    return value;
}

[[nodiscard]] double smoothstep(double edge0, double edge1, double value) noexcept {
    const double t = std::clamp((value - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

struct Equatorial {
    double right_ascension = 0.0;
    double declination = 0.0;
};

struct EclipticPosition {
    double longitude = 0.0;
    double latitude = 0.0;
    double distance_earth_radii = 1.0;
};

[[nodiscard]] Equatorial to_equatorial(
    const double longitude,
    const double latitude,
    const double obliquity
) noexcept {
    const double x = std::cos(longitude) * std::cos(latitude);
    const double y = std::sin(longitude) * std::cos(latitude) * std::cos(obliquity) -
                     std::sin(latitude) * std::sin(obliquity);
    const double z = std::sin(longitude) * std::cos(latitude) * std::sin(obliquity) +
                     std::sin(latitude) * std::cos(obliquity);
    return {
        .right_ascension = wrap_radians(std::atan2(y, x)),
        .declination = std::asin(std::clamp(z, -1.0, 1.0)),
    };
}

[[nodiscard]] std::array<double, 2U> solve_eccentric_orbit(
    const double mean_anomaly,
    const double eccentricity
) noexcept {
    const double mean = signed_radians(mean_anomaly);
    double eccentric = mean + eccentricity * std::sin(mean) *
        (1.0 + eccentricity * std::cos(mean));
    for (unsigned iteration = 0U; iteration < 6U; ++iteration) {
        const double denominator = 1.0 - eccentricity * std::cos(eccentric);
        if (std::abs(denominator) < 1.0e-12) break;
        eccentric -= (eccentric - eccentricity * std::sin(eccentric) - mean) / denominator;
    }
    return {eccentric, std::sqrt(std::max(0.0, 1.0 - eccentricity * eccentricity))};
}

[[nodiscard]] EclipticPosition solar_ecliptic(const double days_from_j2000) noexcept {
    const double mean_longitude = wrap_degrees(280.460 + 0.9856474 * days_from_j2000);
    const double mean_anomaly_degrees = wrap_degrees(357.528 + 0.9856003 * days_from_j2000);
    const double mean_anomaly = mean_anomaly_degrees * degrees_to_radians;
    const double true_longitude = mean_longitude +
        1.915 * std::sin(mean_anomaly) + 0.020 * std::sin(2.0 * mean_anomaly);
    return {
        .longitude = wrap_radians(true_longitude * degrees_to_radians),
        .latitude = 0.0,
        .distance_earth_radii = 149'597'870.7 / earth_radius_km,
    };
}

[[nodiscard]] EclipticPosition lunar_ecliptic(
    const double days_from_j2000,
    const double solar_mean_anomaly,
    const double solar_mean_longitude
) noexcept {
    // Low-precision lunar orbital elements after Paul Schlyter's planetary
    // algorithm, with the principal evection/variation/latitude corrections.
    const double node = wrap_degrees(125.1228 - 0.0529538083 * days_from_j2000) *
        degrees_to_radians;
    constexpr double inclination = 5.1454 * degrees_to_radians;
    const double periapsis = wrap_degrees(318.0634 + 0.1643573223 * days_from_j2000) *
        degrees_to_radians;
    constexpr double eccentricity = 0.054900;
    const double mean_anomaly_degrees = wrap_degrees(115.3654 + 13.0649929509 * days_from_j2000);
    const double mean_anomaly = mean_anomaly_degrees * degrees_to_radians;
    const auto [eccentric_anomaly, eccentric_scale] =
        solve_eccentric_orbit(mean_anomaly, eccentricity);
    const double x_orbit = 60.2666 * (std::cos(eccentric_anomaly) - eccentricity);
    const double y_orbit = 60.2666 * eccentric_scale * std::sin(eccentric_anomaly);
    const double true_anomaly = std::atan2(y_orbit, x_orbit);
    const double radius = std::hypot(x_orbit, y_orbit);

    const double x = radius * (
        std::cos(node) * std::cos(true_anomaly + periapsis) -
        std::sin(node) * std::sin(true_anomaly + periapsis) * std::cos(inclination)
    );
    const double y = radius * (
        std::sin(node) * std::cos(true_anomaly + periapsis) +
        std::cos(node) * std::sin(true_anomaly + periapsis) * std::cos(inclination)
    );
    const double z = radius * std::sin(true_anomaly + periapsis) * std::sin(inclination);

    double longitude = std::atan2(y, x);
    double latitude = std::atan2(z, std::hypot(x, y));
    const double mean_longitude = wrap_radians(node + periapsis + mean_anomaly);
    const double sun_longitude = solar_mean_longitude;
    const double elongation = signed_radians(mean_longitude - sun_longitude);
    const double argument_latitude = signed_radians(mean_longitude - node);

    const double correction_longitude =
        -1.274 * std::sin(mean_anomaly - 2.0 * elongation) +
         0.658 * std::sin(2.0 * elongation) -
         0.186 * std::sin(solar_mean_anomaly) -
         0.059 * std::sin(2.0 * mean_anomaly - 2.0 * elongation) -
         0.057 * std::sin(mean_anomaly - 2.0 * elongation + solar_mean_anomaly) +
         0.053 * std::sin(mean_anomaly + 2.0 * elongation) +
         0.046 * std::sin(2.0 * elongation - solar_mean_anomaly) +
         0.041 * std::sin(mean_anomaly - solar_mean_anomaly) -
         0.035 * std::sin(elongation) -
         0.031 * std::sin(mean_anomaly + solar_mean_anomaly) -
         0.015 * std::sin(2.0 * argument_latitude - 2.0 * elongation) -
         0.011 * std::sin(mean_anomaly - 4.0 * elongation);
    const double correction_latitude =
        -0.173 * std::sin(argument_latitude - 2.0 * elongation) -
         0.055 * std::sin(mean_anomaly - argument_latitude - 2.0 * elongation) -
         0.046 * std::sin(mean_anomaly + argument_latitude - 2.0 * elongation) +
         0.033 * std::sin(argument_latitude + 2.0 * elongation) +
         0.017 * std::sin(2.0 * mean_anomaly + argument_latitude);
    const double correction_radius =
        -0.58 * std::cos(mean_anomaly - 2.0 * elongation) -
         0.46 * std::cos(2.0 * elongation);

    longitude += correction_longitude * degrees_to_radians;
    latitude += correction_latitude * degrees_to_radians;
    return {
        .longitude = wrap_radians(longitude),
        .latitude = std::clamp(latitude, -pi * 0.5, pi * 0.5),
        .distance_earth_radii = std::max(radius + correction_radius, 1.0),
    };
}

[[nodiscard]] math::Vec3 horizontal_direction(
    const Equatorial& object,
    const double latitude,
    const double local_sidereal
) noexcept {
    const double hour_angle = signed_radians(local_sidereal - object.right_ascension);
    const double sin_declination = std::sin(object.declination);
    const double cos_declination = std::cos(object.declination);
    const double sin_latitude = std::sin(latitude);
    const double cos_latitude = std::cos(latitude);
    const double east = -cos_declination * std::sin(hour_angle);
    const double north = sin_declination * cos_latitude -
        cos_declination * std::cos(hour_angle) * sin_latitude;
    const double up = sin_declination * sin_latitude +
        cos_declination * std::cos(hour_angle) * cos_latitude;
    return {
        static_cast<float>(east),
        static_cast<float>(up),
        static_cast<float>(-north),
    };
}

[[nodiscard]] float altitude(const math::Vec3 direction) noexcept {
    return static_cast<float>(std::asin(std::clamp(
        static_cast<double>(direction.y), -1.0, 1.0
    )));
}

} // namespace

struct LunarPeriodicTerm {
    int elongation = 0;
    int solar_anomaly = 0;
    int lunar_anomaly = 0;
    int latitude_argument = 0;
    double longitude_sine = 0.0;   // 1e-6 degrees
    double distance_cosine = 0.0;  // 1e-3 km
    double latitude_sine = 0.0;    // 1e-6 degrees
};

// Meeus, Astronomical Algorithms, 2nd ed., tables 47.A and 47.B.
constexpr std::array<LunarPeriodicTerm, 60> lunar_longitude_terms{{
        {0,0,1,0,6288774,-20905355,0}, {2,0,-1,0,1274027,-3699111,0}, {2,0,0,0,658314,-2955968,0}, {0,0,2,0,213618,-569925,0},
        {0,1,0,0,-185116,48888,0}, {0,0,0,2,-114332,-3149,0}, {2,0,-2,0,58793,246158,0}, {2,-1,-1,0,57066,-152138,0},
        {2,0,1,0,53322,-170733,0}, {2,-1,0,0,45758,-204586,0}, {0,1,-1,0,-40923,-129620,0}, {1,0,0,0,-34720,108743,0},
        {0,1,1,0,-30383,104755,0}, {2,0,0,-2,15327,10321,0}, {0,0,1,2,-12528,0,0}, {0,0,1,-2,10980,79661,0},
        {4,0,-1,0,10675,-34782,0}, {0,0,3,0,10034,-23210,0}, {4,0,-2,0,8548,-21636,0}, {2,1,-1,0,-7888,24208,0},
        {2,1,0,0,-6766,30824,0}, {1,0,-1,0,-5163,-8379,0}, {1,1,0,0,4987,-16675,0}, {2,-1,1,0,4036,-12831,0},
        {2,0,2,0,3994,-10445,0}, {4,0,0,0,3861,-11650,0}, {2,0,-3,0,3665,14403,0}, {0,1,-2,0,-2689,-7003,0},
        {2,0,-1,2,-2602,0,0}, {2,-1,-2,0,2390,10056,0}, {1,0,1,0,-2348,6322,0}, {2,-2,0,0,2236,-9884,0},
        {0,1,2,0,-2120,5751,0}, {0,2,0,0,-2069,0,0}, {2,-2,-1,0,2048,-4950,0}, {2,0,1,-2,-1773,4130,0},
        {2,0,0,2,-1595,0,0}, {4,-1,-1,0,1215,-3958,0}, {0,0,2,2,-1110,0,0}, {3,0,-1,0,-892,3258,0},
        {2,1,1,0,-810,2616,0}, {4,-1,-2,0,759,-1897,0}, {0,2,-1,0,-713,-2117,0}, {2,2,-1,0,-700,2354,0},
        {2,1,-2,0,691,0,0}, {2,-1,0,-2,596,0,0}, {4,0,1,0,549,-1423,0}, {0,0,4,0,537,-1117,0},
        {4,-1,0,0,520,-1571,0}, {1,0,-2,0,-487,-1739,0}, {2,1,0,-2,-399,0,0}, {0,0,2,-2,-381,-4421,0},
        {1,1,1,0,351,0,0}, {3,0,-2,0,-340,0,0}, {4,0,-3,0,330,0,0}, {2,-1,2,0,327,0,0},
        {0,2,1,0,-323,1165,0}, {1,1,-1,0,299,0,0}, {2,0,3,0,294,0,0}, {2,0,-1,-2,0,8752,0},
}};
constexpr std::array<LunarPeriodicTerm, 60> lunar_latitude_terms{{
        {0,0,0,1,0,0,5128122}, {0,0,1,1,0,0,280602}, {0,0,1,-1,0,0,277693}, {2,0,0,-1,0,0,173237},
        {2,0,-1,1,0,0,55413}, {2,0,-1,-1,0,0,46271}, {2,0,0,1,0,0,32573}, {0,0,2,1,0,0,17198},
        {2,0,1,-1,0,0,9266}, {0,0,2,-1,0,0,8822}, {2,-1,0,-1,0,0,8216}, {2,0,-2,-1,0,0,4324},
        {2,0,1,1,0,0,4200}, {2,1,0,-1,0,0,-3359}, {2,-1,-1,1,0,0,2463}, {2,-1,0,1,0,0,2211},
        {2,-1,-1,-1,0,0,2065}, {0,1,-1,-1,0,0,-1870}, {4,0,-1,-1,0,0,1828}, {0,1,0,1,0,0,-1794},
        {0,0,0,3,0,0,-1749}, {0,1,-1,1,0,0,-1565}, {1,0,0,1,0,0,-1491}, {0,1,1,1,0,0,-1475},
        {0,1,1,-1,0,0,-1410}, {0,1,0,-1,0,0,-1344}, {1,0,0,-1,0,0,-1335}, {0,0,3,1,0,0,1107},
        {4,0,0,-1,0,0,1021}, {4,0,-1,1,0,0,833}, {0,0,1,-3,0,0,777}, {4,0,-2,1,0,0,671},
        {2,0,0,-3,0,0,607}, {2,0,2,-1,0,0,596}, {2,-1,1,-1,0,0,491}, {2,0,-2,1,0,0,-451},
        {0,0,3,-1,0,0,439}, {2,0,2,1,0,0,422}, {2,0,-3,-1,0,0,421}, {2,1,-1,1,0,0,-366},
        {2,1,0,1,0,0,-351}, {4,0,0,1,0,0,331}, {2,-1,1,1,0,0,315}, {2,-2,0,-1,0,0,302},
        {0,0,1,3,0,0,-283}, {2,1,1,-1,0,0,-229}, {1,1,0,-1,0,0,223}, {1,1,0,1,0,0,223},
        {0,1,-2,-1,0,0,-220}, {2,1,-1,-1,0,0,-220}, {1,0,1,1,0,0,-185}, {2,-1,-2,-1,0,0,181},
        {0,1,2,1,0,0,-177}, {4,0,-2,-1,0,0,176}, {4,-1,-1,-1,0,0,166}, {1,0,1,-1,0,0,-164},
        {4,0,1,-1,0,0,132}, {1,0,-1,-1,0,0,-119}, {4,-1,0,-1,0,0,115}, {2,-2,0,1,0,0,107},
}};

struct LunarDiscGeometry {
    double longitude = 0.0;   // geocentric ecliptic longitude, radians
    double latitude = 0.0;    // geocentric ecliptic latitude, radians
    double node = 0.0;        // mean ascending node, radians
    double libration_longitude = 0.0; // degrees
    double libration_latitude = 0.0;  // degrees
    Equatorial north_pole{};
};

[[nodiscard]] double signed_degrees(double value) noexcept {
    value = wrap_degrees(value);
    return value > 180.0 ? value - 360.0 : value;
}

[[nodiscard]] LunarDiscGeometry lunar_disc_geometry(const double days_from_j2000) noexcept {
    const double t = days_from_j2000 / 36'525.0;
    const double t2 = t * t;
    const double t3 = t2 * t;
    const double t4 = t3 * t;
    const auto rad = [](const double degrees) { return wrap_degrees(degrees) * degrees_to_radians; };
    const double mean_longitude = 218.3164477 + 481267.88123421 * t - 0.0015786 * t2 +
        t3 / 538841.0 - t4 / 65194000.0;
    const double elongation = rad(297.8501921 + 445267.1114034 * t - 0.0018819 * t2 +
        t3 / 545868.0 - t4 / 113065000.0);
    const double solar_anomaly = rad(357.5291092 + 35999.0502909 * t - 0.0001536 * t2 +
        t3 / 24490000.0);
    const double lunar_anomaly = rad(134.9633964 + 477198.8675055 * t + 0.0087414 * t2 +
        t3 / 69699.0 - t4 / 14712000.0);
    const double latitude_argument = rad(93.2720950 + 483202.0175233 * t - 0.0036539 * t2 -
        t3 / 3526000.0 + t4 / 863310000.0);
    const double node_degrees = 125.04452 - 1934.136261 * t + 0.0020708 * t2 + t3 / 450000.0;
    const double a1 = rad(119.75 + 131.849 * t);
    const double a2 = rad(53.09 + 479264.290 * t);
    const double a3 = rad(313.45 + 481266.484 * t);
    const double eccentricity = 1.0 - 0.002516 * t - 0.0000074 * t2;
    const double mean_longitude_radians = rad(mean_longitude);

    const auto argument = [&](const LunarPeriodicTerm& term) {
        return term.elongation * elongation + term.solar_anomaly * solar_anomaly +
            term.lunar_anomaly * lunar_anomaly + term.latitude_argument * latitude_argument;
    };
    const auto eccentricity_power = [&](const LunarPeriodicTerm& term) {
        const int power = std::abs(term.solar_anomaly);
        return power == 0 ? 1.0 : std::pow(eccentricity, static_cast<double>(power));
    };
    double sum_longitude = 0.0;
    for (const LunarPeriodicTerm& term : lunar_longitude_terms) {
        sum_longitude += term.longitude_sine * std::sin(argument(term)) * eccentricity_power(term);
    }
    double sum_latitude = 0.0;
    for (const LunarPeriodicTerm& term : lunar_latitude_terms) {
        sum_latitude += term.latitude_sine * std::sin(argument(term)) * eccentricity_power(term);
    }
    sum_longitude += 3958.0 * std::sin(a1) + 1962.0 * std::sin(mean_longitude_radians - latitude_argument) +
        318.0 * std::sin(a2);
    sum_latitude += -2235.0 * std::sin(mean_longitude_radians) + 382.0 * std::sin(a3) +
        175.0 * std::sin(a1 - latitude_argument) + 175.0 * std::sin(a1 + latitude_argument) +
        127.0 * std::sin(mean_longitude_radians - lunar_anomaly) -
        115.0 * std::sin(mean_longitude_radians + lunar_anomaly);

    LunarDiscGeometry geometry;
    geometry.longitude = wrap_radians((mean_longitude + sum_longitude / 1.0e6) * degrees_to_radians);
    geometry.latitude = (sum_latitude / 1.0e6) * degrees_to_radians;
    geometry.node = wrap_radians(node_degrees * degrees_to_radians);

    // Optical libration (Meeus ch. 53). Physical libration (~0.02 deg) is omitted.
    constexpr double inclination = 1.54242 * degrees_to_radians;
    const double w = geometry.longitude - geometry.node;
    const double b = geometry.latitude;
    const double a = std::atan2(
        std::sin(w) * std::cos(b) * std::cos(inclination) - std::sin(b) * std::sin(inclination),
        std::cos(w) * std::cos(b)
    ) / degrees_to_radians;
    geometry.libration_longitude = signed_degrees(a - latitude_argument / degrees_to_radians);
    geometry.libration_latitude = std::asin(std::clamp(
        -std::sin(w) * std::cos(b) * std::sin(inclination) - std::sin(b) * std::cos(inclination),
        -1.0, 1.0)) / degrees_to_radians;
    return geometry;
}

bool runtime_astronomy_settings_valid(const RuntimeAstronomySettings& settings) noexcept {
    return std::isfinite(settings.epoch_unix_seconds) && std::abs(settings.epoch_unix_seconds) <= 1.0e13 &&
        std::isfinite(settings.observer_latitude_degrees) &&
        std::isfinite(settings.observer_longitude_degrees) &&
        settings.observer_latitude_degrees >= -90.0 &&
        settings.observer_latitude_degrees <= 90.0 &&
        settings.observer_longitude_degrees >= -180.0 &&
        settings.observer_longitude_degrees <= 180.0 &&
        std::isfinite(settings.planetary_radius_m) && settings.planetary_radius_m >= 1'000.0 && settings.planetary_radius_m <= 1.0e12 &&
        std::isfinite(settings.atmospheric_scale_height_m) &&
        settings.atmospheric_scale_height_m >= 1.0 && settings.atmospheric_scale_height_m <= 1.0e9 &&
        std::isfinite(settings.rotation_period_seconds) &&
        std::abs(settings.rotation_period_seconds) >= 1.0 && std::abs(settings.rotation_period_seconds) <= 1.0e9 &&
        std::isfinite(settings.axial_tilt_degrees) &&
        settings.axial_tilt_degrees >= 0.0 && settings.axial_tilt_degrees <= 180.0 &&
        std::isfinite(settings.prime_meridian_degrees_at_j2000);
}

RuntimeCelestialFrame evaluate_runtime_celestial_frame(
    const std::uint64_t world_ticks,
    const RuntimeAstronomySettings& requested_settings,
    const float camera_altitude_m
) noexcept {
    const RuntimeAstronomySettings settings = runtime_astronomy_settings_valid(requested_settings)
        ? requested_settings : RuntimeAstronomySettings{};
    const double simulation_seconds =
        static_cast<double>(world_ticks) / static_cast<double>(world::world_ticks_per_second);
    const double unix_seconds = settings.epoch_unix_seconds + simulation_seconds;
    const double julian_day = julian_unix_epoch + unix_seconds / seconds_per_day;
    const double days = julian_day - 2'451'545.0;

    const double latitude = settings.observer_latitude_degrees * degrees_to_radians;
    const double longitude = settings.observer_longitude_degrees;
    const double obliquity = settings.axial_tilt_degrees * degrees_to_radians;
    const auto sun_ecliptic = solar_ecliptic(days);
    const double solar_mean_anomaly =
        wrap_degrees(357.528 + 0.9856003 * days) * degrees_to_radians;
    const double solar_mean_longitude =
        wrap_radians((280.460 + 0.9856474 * days) * degrees_to_radians);
    const auto sun_equatorial = to_equatorial(
        sun_ecliptic.longitude, sun_ecliptic.latitude, obliquity
    );

    constexpr double j2000_unix_seconds = 946'728'000.0;
    const double body_rotation_degrees = settings.prime_meridian_degrees_at_j2000 +
        ((unix_seconds - j2000_unix_seconds) / settings.rotation_period_seconds) * 360.0;
    const double local_sidereal = wrap_radians(
        (wrap_degrees(body_rotation_degrees) + longitude) * degrees_to_radians
    );

    RuntimeCelestialFrame frame;
    frame.julian_day = julian_day;
    frame.sun_direction = horizontal_direction(sun_equatorial, latitude, local_sidereal);
    frame.sun_altitude_radians = altitude(frame.sun_direction);
    const auto moon_ecliptic = lunar_ecliptic(days, solar_mean_anomaly, solar_mean_longitude);
    frame.moon_direction = horizontal_direction(
        to_equatorial(moon_ecliptic.longitude, moon_ecliptic.latitude, obliquity),
        latitude,
        local_sidereal
    );
    frame.moon_altitude_radians = altitude(frame.moon_direction);
    const double lunar_elongation = wrap_radians(moon_ecliptic.longitude - sun_ecliptic.longitude);
    frame.moon_phase = static_cast<float>(lunar_elongation / (2.0 * pi));

    const double sun_dot_moon = std::clamp(
        static_cast<double>(frame.sun_direction.x) * frame.moon_direction.x +
        static_cast<double>(frame.sun_direction.y) * frame.moon_direction.y +
        static_cast<double>(frame.sun_direction.z) * frame.moon_direction.z,
        -1.0, 1.0
    );
    frame.moon_illumination = static_cast<float>(0.5 * (1.0 - sun_dot_moon));

    const auto& moon_orbit = moon_ecliptic;
    const double moon_distance_km = moon_orbit.distance_earth_radii * earth_radius_km;
    frame.moon_angular_radius_radians = static_cast<float>(std::asin(std::clamp(
        moon_radius_km / std::max(moon_distance_km, moon_radius_km), 0.0, 1.0
    )));

    {
        // Physical lunar disc orientation (ADR 0064).
        const LunarDiscGeometry disc = lunar_disc_geometry(days);
        frame.moon_libration_longitude_degrees = static_cast<float>(disc.libration_longitude);
        frame.moon_libration_latitude_degrees = static_cast<float>(disc.libration_latitude);
        frame.moon_ecliptic_longitude_radians = static_cast<float>(disc.longitude);
        frame.moon_ecliptic_latitude_radians = static_cast<float>(disc.latitude);
        frame.sun_ecliptic_longitude_radians = static_cast<float>(sun_ecliptic.longitude);
        // The lunar north pole lies 90 degrees from the ascending node of the
        // orbit, at ecliptic latitude 90 - I (Cassini's laws, I = 1.54242 deg).
        constexpr double lunar_inclination = 1.54242 * degrees_to_radians;
        const double pole_longitude = disc.node + 0.5 * pi;
        const double pole_latitude = 0.5 * pi - lunar_inclination;
        {
            const auto eq = [&](const double lon, const double lat) {
                const double x = std::cos(lon) * std::cos(lat);
                const double y = std::sin(lon) * std::cos(lat) * std::cos(obliquity) -
                    std::sin(lat) * std::sin(obliquity);
                const double z = std::sin(lon) * std::cos(lat) * std::sin(obliquity) +
                    std::sin(lat) * std::cos(obliquity);
                return std::pair<double, double>{std::atan2(y, x), std::asin(std::clamp(z, -1.0, 1.0))};
            };
            const auto [ram, dem] = eq(disc.longitude, disc.latitude);
            const auto [rap, dep] = eq(pole_longitude, pole_latitude);
            const double axis = std::atan2(
                std::cos(dep) * std::sin(rap - ram),
                std::sin(dep) * std::cos(dem) - std::cos(dep) * std::sin(dem) * std::cos(rap - ram)
            );
            frame.moon_axis_position_angle_degrees = static_cast<float>(wrap_degrees(axis / degrees_to_radians));
        }
        frame.moon_north_pole_direction = horizontal_direction(
            to_equatorial(pole_longitude, pole_latitude, obliquity),
            latitude,
            local_sidereal
        );
    }

    const double sidereal_sine = std::sin(local_sidereal);
    const double sidereal_cosine = std::cos(local_sidereal);
    frame.sin_latitude = static_cast<float>(std::sin(latitude));
    frame.cos_latitude = static_cast<float>(std::cos(latitude));
    frame.sin_local_sidereal = static_cast<float>(sidereal_sine);
    frame.cos_local_sidereal = static_cast<float>(sidereal_cosine);

    const double twilight_visibility = smoothstep(
        6.0 * degrees_to_radians,
        18.0 * degrees_to_radians,
        -static_cast<double>(frame.sun_altitude_radians)
    );
    const double safe_altitude = std::isfinite(camera_altitude_m)
        ? std::max(static_cast<double>(camera_altitude_m), 0.0) : 0.0;
    const double scale_height = std::max(settings.atmospheric_scale_height_m, 1.0);
    const double atmosphere_density = std::exp(-safe_altitude / scale_height);
    const double space_visibility = 1.0 - smoothstep(0.001, 0.01, atmosphere_density);
    frame.star_visibility = static_cast<float>(std::clamp(
        std::max(twilight_visibility, space_visibility), 0.0, 1.0
    ));
    return frame;
}

math::Vec3 runtime_direction_from_elevation_azimuth_degrees(
    const float elevation_degrees,
    const float azimuth_degrees
) noexcept {
    const double elev = std::isfinite(elevation_degrees)
        ? std::clamp(static_cast<double>(elevation_degrees), -90.0, 90.0) * degrees_to_radians
        : 0.0;
    const double azim = std::isfinite(azimuth_degrees)
        ? wrap_degrees(static_cast<double>(azimuth_degrees)) * degrees_to_radians
        : 0.0;
    const double cos_elev = std::cos(elev);
    const double east = cos_elev * std::sin(azim);
    const double north = cos_elev * std::cos(azim);
    const double up = std::sin(elev);
    return {
        static_cast<float>(east),
        static_cast<float>(up),
        static_cast<float>(-north),
    };
}

float runtime_moon_illumination_from_phase(const float phase) noexcept {
    if (!std::isfinite(phase)) return 0.0F;
    double wrapped = std::fmod(static_cast<double>(phase), 1.0);
    if (wrapped < 0.0) wrapped += 1.0;
    return static_cast<float>(std::clamp(0.5 * (1.0 - std::cos(2.0 * pi * wrapped)), 0.0, 1.0));
}

RuntimeMoonlightFrame evaluate_runtime_moonlight(
    const RuntimeCelestialFrame& celestial,
    const float horizon_dip_radians,
    const float direct_transmittance,
    const float sky_ambient_factor
) noexcept {
    RuntimeMoonlightFrame frame;
    const math::Vec3 dir = math::normalize(celestial.moon_direction);
    if (math::dot(dir, dir) >= 0.99F) {
        frame.direction = dir;
    }
    const float phase = std::isfinite(celestial.moon_phase)
        ? static_cast<float>(std::fmod(std::fmod(static_cast<double>(celestial.moon_phase), 1.0) + 1.0, 1.0))
        : 0.0F;
    const float illum = std::isfinite(celestial.moon_illumination)
        ? std::clamp(celestial.moon_illumination, 0.0F, 1.0F)
        : 0.0F;
    frame.phase = phase;
    frame.illumination = illum;

    const float safe_dip = std::isfinite(horizon_dip_radians) ? std::max(horizon_dip_radians, 0.0F) : 0.0F;
    const float safe_direct_tx = std::isfinite(direct_transmittance) ? std::clamp(direct_transmittance, 0.0F, 1.0F) : 1.0F;
    const float safe_sky_ambient = std::isfinite(sky_ambient_factor) ? std::clamp(sky_ambient_factor, 0.0F, 1.0F) : 1.0F;

    const float horizon_sin = std::sin(safe_dip);
    const float moon_above = frame.direction.y + horizon_sin;
    const float horizon_fade = static_cast<float>(smoothstep(-0.02, 0.08, static_cast<double>(moon_above)));

    // Opposition surge approximation: full moon is noticeably brighter than
    // linear phase fraction (quarter moon is ~10-12% of full moon illuminance).
    const float phase_brightness = illum * (0.20F + 0.80F * illum * illum);

    // Physical moonlight relative to VICE's 4.2F sun intensity: full moon at
    // zenith gives ~0.025F direct intensity (clearly visible night shading
    // without washing out headlights, street lamps, or looking like daylight).
    constexpr float full_moon_direct_intensity = 0.025F;
    const float elevation_attenuation = std::clamp(0.35F + 0.65F * std::max(frame.direction.y, 0.0F), 0.0F, 1.0F);
    frame.direct_intensity = full_moon_direct_intensity * phase_brightness * horizon_fade * elevation_attenuation * safe_direct_tx;

    // Night ambient sky scatter: subtle starlight floor + lunar sky scatter,
    // attenuated by heavy cloud cover (sky_ambient_factor).
    constexpr float starlight_ambient = 0.0012F;
    constexpr float full_moon_ambient = 0.0085F;
    frame.ambient_intensity = (starlight_ambient + full_moon_ambient * phase_brightness * horizon_fade) * safe_sky_ambient;
    frame.active = frame.direct_intensity > 1.0e-5F;
    return frame;
}

RuntimeMoonDiscFrame evaluate_runtime_moon_disc(
    const RuntimeCelestialFrame& celestial
) noexcept {
    RuntimeMoonDiscFrame out;
    out.libration_longitude_degrees = celestial.moon_libration_longitude_degrees;
    out.libration_latitude_degrees = celestial.moon_libration_latitude_degrees;

    const auto unit = [](const math::Vec3 v, const math::Vec3 fallback) {
        const double length = std::sqrt(
            static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y + static_cast<double>(v.z) * v.z);
        if (!std::isfinite(length) || length < 1.0e-9) return fallback;
        return math::Vec3{static_cast<float>(v.x / length), static_cast<float>(v.y / length),
            static_cast<float>(v.z / length)};
    };
    const auto cross = [](const math::Vec3 a, const math::Vec3 b) {
        return math::Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    };
    const auto dot = [](const math::Vec3 a, const math::Vec3 b) {
        return static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y + static_cast<double>(a.z) * b.z;
    };
    const auto minus_projection = [&](const math::Vec3 v, const math::Vec3 axis) {
        const double d = dot(v, axis);
        return math::Vec3{static_cast<float>(v.x - d * axis.x), static_cast<float>(v.y - d * axis.y),
            static_cast<float>(v.z - d * axis.z)};
    };

    const math::Vec3 moon = unit(celestial.moon_direction, math::Vec3{0.0F, 1.0F, 0.0F});
    // North celestial pole in the local tangent frame: elevation = latitude, due north.
    const math::Vec3 ncp{0.0F, celestial.sin_latitude, -celestial.cos_latitude};
    math::Vec3 north = unit(minus_projection(ncp, moon), math::Vec3{0.0F, 0.0F, 0.0F});
    if (dot(north, north) < 0.5) {
        // Moon at the celestial pole: fall back to the local zenith direction.
        north = unit(minus_projection(math::Vec3{0.0F, 1.0F, 0.0F}, moon), math::Vec3{0.0F, 0.0F, -1.0F});
    }
    // Position angle grows from north toward east; east = north x moon for a
    // direction pointing at the observer's sky.
    const math::Vec3 east = unit(cross(north, moon), math::Vec3{1.0F, 0.0F, 0.0F});
    out.disc_north = north;
    out.disc_east = east;

    // Bright limb and axis position angles (Meeus ch. 48 and 53), measured from
    // the north celestial pole toward east. Computed from the Meeus geocentric
    // ecliptic positions, which are accurate to arcminutes, rather than the
    // low-precision rendered moon direction.
    {
        constexpr double obliquity = 23.439291 * degrees_to_radians;
        const auto equatorial = [&](const double lon, const double lat) {
            const double x = std::cos(lon) * std::cos(lat);
            const double y = std::sin(lon) * std::cos(lat) * std::cos(obliquity) -
                std::sin(lat) * std::sin(obliquity);
            const double z = std::sin(lon) * std::cos(lat) * std::sin(obliquity) +
                std::sin(lat) * std::cos(obliquity);
            return std::pair<double, double>{std::atan2(y, x), std::asin(std::clamp(z, -1.0, 1.0))};
        };
        const double lm = celestial.moon_ecliptic_longitude_radians;
        const double bm = celestial.moon_ecliptic_latitude_radians;
        const auto [ram, dem] = equatorial(lm, bm);
        const auto [ras, des] = equatorial(celestial.sun_ecliptic_longitude_radians, 0.0);
        const double chi = std::atan2(
            std::cos(des) * std::sin(ras - ram),
            std::sin(des) * std::cos(dem) - std::cos(des) * std::sin(dem) * std::cos(ras - ram)
        );
        out.bright_limb_position_angle_degrees = static_cast<float>(wrap_degrees(chi / degrees_to_radians));

        out.axis_position_angle_degrees = celestial.moon_axis_position_angle_degrees;
    }
    const math::Vec3 pole = unit(celestial.moon_north_pole_direction, ncp);

    // Earthshine: the Earth seen from the Moon shows the complementary phase.
    const double illumination = std::isfinite(celestial.moon_illumination)
        ? std::clamp(static_cast<double>(celestial.moon_illumination), 0.0, 1.0) : 0.5;
    out.earthshine_factor = static_cast<float>(1.0 - illumination);

    // Selenographic basis. The sub-Earth point (libration) lies along the
    // direction from the Moon toward the observer, -moon.
    const math::Vec3 observer{-moon.x, -moon.y, -moon.z};
    const math::Vec3 z_axis = pole;
    const math::Vec3 p = unit(minus_projection(observer, z_axis), east);
    const math::Vec3 q = cross(z_axis, p);
    const double l = static_cast<double>(celestial.moon_libration_longitude_degrees) * degrees_to_radians;
    const double cl = std::cos(l);
    const double sl = std::sin(l);
    out.selenographic_z = z_axis;
    out.selenographic_x = math::Vec3{
        static_cast<float>(cl * p.x - sl * q.x),
        static_cast<float>(cl * p.y - sl * q.y),
        static_cast<float>(cl * p.z - sl * q.z)};
    out.selenographic_y = math::Vec3{
        static_cast<float>(sl * p.x + cl * q.x),
        static_cast<float>(sl * p.y + cl * q.y),
        static_cast<float>(sl * p.z + cl * q.z)};
    return out;
}

} // namespace vice::runtime
