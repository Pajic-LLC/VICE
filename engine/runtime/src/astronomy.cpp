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

} // namespace vice::runtime
