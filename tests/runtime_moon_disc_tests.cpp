// Physical lunar disc and Meeus lunar ephemeris (ADR 0064).
#include <vice/runtime/astronomy.hpp>
#include <vice/runtime/environment_debug.hpp>
#include <vice/runtime/weather.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace {
constexpr double pi = 3.14159265358979323846;
constexpr double deg = 180.0 / pi;

void require(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "moon disc test failed: " << message << '\n';
    std::exit(1);
}

double angle_difference(const double a, const double b) {
    double d = std::fmod(a - b, 360.0);
    if (d > 180.0) d -= 360.0;
    if (d < -180.0) d += 360.0;
    return std::abs(d);
}

struct Equatorial { double ra; double dec; };

Equatorial recovered_moon(const vice::runtime::RuntimeCelestialFrame& f) {
    const double east = f.geocentric_moon_direction.x;
    const double up = f.geocentric_moon_direction.y;
    const double north = -f.geocentric_moon_direction.z;
    const double sl = f.sin_latitude;
    const double cl = f.cos_latitude;
    const double dec = std::asin(std::clamp(up * sl + north * cl, -1.0, 1.0));
    const double hour = std::atan2(-east, up * cl - north * sl);
    double ra = (std::atan2(static_cast<double>(f.sin_local_sidereal),
        static_cast<double>(f.cos_local_sidereal)) - hour) * deg;
    if (ra < 0.0) ra += 360.0;
    return {ra, dec * deg};
}

double vector_dot(const vice::math::Vec3 a, const vice::math::Vec3 b) {
    return static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y +
        static_cast<double>(a.z) * b.z;
}
} // namespace

int main() {
    using namespace vice::runtime;
    // Meeus, Astronomical Algorithms, examples 47.a, 48.a and 53.a:
    // 1992 April 12, 0h TD.
    constexpr double meeus_time = (2'448'724.5 - 2'440'587.5) * 86'400.0;
    struct PositionCase {
        const char* name;
        double unix_seconds;
        double ra;
        double dec;
        double illumination;
    };
    const std::array<PositionCase, 2> cases{{
        {"1992-04-12 Meeus", meeus_time, 134.6885, 13.7684, 0.6786},
        // NASA JPL Horizons, geocentric apparent RA/Dec, 2026-12-29 00:00 UTC.
        {"2026-12-29 JPL", 1'798'502'400.0, 165.4512, 3.9664, 0.68983},
    }};
    struct Location { const char* name; double lat; double lon; };
    const std::array<Location, 3> locations{{
        {"Miami", 25.77, -80.19}, {"Berlin", 52.52, 13.405}, {"Sydney", -33.87, 151.21},
    }};

    for (const auto& c : cases) {
        double maximum_lunar_parallax_degrees = 0.0;
        for (const auto& loc : locations) {
            RuntimeAstronomySettings settings;
            settings.epoch_unix_seconds = c.unix_seconds;
            settings.observer_latitude_degrees = loc.lat;
            settings.observer_longitude_degrees = loc.lon;
            const auto f = evaluate_runtime_celestial_frame(0U, settings);
            const auto eq = recovered_moon(f);
            std::cout << c.name << ' ' << loc.name << " RA=" << eq.ra << " Dec=" << eq.dec
                      << " dRA=" << angle_difference(eq.ra, c.ra)
                      << " dDec=" << std::abs(eq.dec - c.dec)
                      << " illumination=" << f.moon_illumination
                      << " phase=" << f.moon_phase << '\n';
            require(angle_difference(eq.ra, c.ra) < 0.1, "rendered moon right ascension");
            require(std::abs(eq.dec - c.dec) < 0.1, "rendered moon declination");
            const double alignment = std::clamp(
                vector_dot(f.geocentric_sun_direction, f.geocentric_moon_direction),
                -1.0, 1.0
            );
            const double expected = 0.5 * (1.0 - alignment);
            require(std::abs(f.moon_illumination - expected) < 1.0e-5, "illumination follows Sun-Moon separation");
            const double topocentric_dot = std::clamp(
                vector_dot(f.moon_direction, f.geocentric_moon_direction), -1.0, 1.0
            );
            const double parallax_degrees = std::acos(topocentric_dot) * deg;
            maximum_lunar_parallax_degrees = std::max(
                maximum_lunar_parallax_degrees, parallax_degrees
            );
            require(parallax_degrees >= 0.0 && parallax_degrees < 1.1,
                "topocentric lunar parallax is physically bounded");
            const double solar_parallax_degrees = std::acos(std::clamp(
                vector_dot(f.sun_direction, f.geocentric_sun_direction), -1.0, 1.0
            )) * deg;
            require(solar_parallax_degrees < 0.01,
                "solar topocentric parallax remains below one hundredth of a degree");
            require(f.moon_distance_km >= f.geocentric_moon_distance_km - 6'500.0 &&
                f.moon_distance_km <= f.geocentric_moon_distance_km + 6'500.0,
                "topocentric lunar range includes observer displacement");
            const double expected_moon_radius = std::asin(1'737.4 / f.moon_distance_km);
            require(std::abs(expected_moon_radius - f.moon_angular_radius_radians) < 1.0e-7,
                "lunar angular radius follows topocentric range");
            const double expected_sun_radius = std::asin(695'700.0 / f.sun_distance_km);
            require(std::abs(expected_sun_radius - f.sun_angular_radius_radians) < 1.0e-7,
                "solar angular radius follows topocentric range");
            if (c.illumination >= 0.0) {
                require(std::abs(f.moon_illumination - c.illumination) < 0.005, "reference illuminated fraction");
            }
            if (c.unix_seconds == meeus_time) {
                require(f.moon_phase > 0.25F && f.moon_phase < 0.5F, "Meeus date is waxing gibbous");
                require(std::abs(f.geocentric_moon_distance_km - 368'409.7) < 100.0,
                    "Meeus geocentric lunar distance");
            } else {
                require(f.moon_phase > 0.5F && f.moon_phase < 0.75F, "recent date is waning gibbous");
            }
        }
        require(maximum_lunar_parallax_degrees > 0.1,
            "observer displacement produces measurable lunar parallax");
    }

    std::array<double, 3> tilts{};
    for (std::size_t i = 0; i < locations.size(); ++i) {
        RuntimeAstronomySettings settings;
        settings.epoch_unix_seconds = meeus_time;
        settings.observer_latitude_degrees = locations[i].lat;
        settings.observer_longitude_degrees = locations[i].lon;
        const auto f = evaluate_runtime_celestial_frame(0U, settings);
        const auto d = evaluate_runtime_moon_disc(f);
        std::cout << locations[i].name << " libration=" << d.libration_longitude_degrees << ','
                  << d.libration_latitude_degrees
                  << " bright_limb_pa=" << d.bright_limb_position_angle_degrees
                  << " axis_pa=" << d.axis_position_angle_degrees
                  << " earthshine=" << d.earthshine_factor << '\n';
        require(std::abs(d.libration_longitude_degrees - (-1.206F)) < 0.5F, "Meeus libration longitude");
        require(std::abs(d.libration_latitude_degrees - 4.194F) < 0.5F, "Meeus libration latitude");
        require(angle_difference(d.bright_limb_position_angle_degrees, 285.0) < 2.0, "Meeus bright-limb position angle");
        require(angle_difference(d.axis_position_angle_degrees, 15.08) < 2.0, "Meeus axis position angle");
        require(std::abs(d.earthshine_factor - (1.0F - f.moon_illumination)) < 1.0e-6F, "complementary Earth phase");

        const vice::math::Vec3 toward_observer{-f.moon_direction.x, -f.moon_direction.y, -f.moon_direction.z};
        const double lon = std::atan2(vector_dot(toward_observer, d.selenographic_y),
            vector_dot(toward_observer, d.selenographic_x)) * deg;
        const double lat = std::asin(std::clamp(vector_dot(toward_observer, d.selenographic_z), -1.0, 1.0)) * deg;
        require(std::abs(lon - d.libration_longitude_degrees) < 0.01, "disc centre selenographic longitude");
        require(std::abs(lat - d.libration_latitude_degrees) < 0.01, "disc centre selenographic latitude");
        // Lunar east (Mare Crisium) appears toward celestial west.
        require(vector_dot(d.selenographic_y, d.disc_east) < 0.0, "selenographic handedness");

        // Tilt of the lunar axis relative to the local vertical.
        const auto m = f.moon_direction;
        const vice::math::Vec3 vertical{-m.y * m.x, 1.0F - m.y * m.y, -m.y * m.z};
        const vice::math::Vec3 horizontal{m.z, 0.0F, -m.x};
        tilts[i] = std::atan2(vector_dot(d.selenographic_z, horizontal), vector_dot(d.selenographic_z, vertical)) * deg;
        std::cout << locations[i].name << " axis tilt from local vertical=" << tilts[i] << '\n';

        if (runtime_environment_debug_compiled) {
            RuntimeEnvironmentDebugController debug{settings};
            require(debug.set_unix_seconds(meeus_time), "debug time");
            const auto evaluation = debug.evaluate(settings, 0U, RuntimeWeatherState{});
            const std::string json = serialize_environment_debug_snapshot_json(evaluation.snapshot);
            for (const char* key : {"\"libration_lon_deg\":", "\"libration_lat_deg\":",
                     "\"bright_limb_pa_deg\":", "\"axis_pa_deg\":", "\"earthshine_factor\":"}) {
                require(json.find(key) != std::string::npos, key);
            }
            require(std::abs(evaluation.snapshot.moon_libration_latitude_degrees - d.libration_latitude_degrees) < 1.0e-5F,
                "debug libration matches simulation");
            require(std::abs(evaluation.snapshot.moon_earthshine_factor - d.earthshine_factor) < 1.0e-5F,
                "debug earthshine matches simulation");
        }
    }
    require(angle_difference(tilts[0], tilts[1]) > 5.0, "Miami and Berlin see different lunar axis tilts");

    // Scan one synodic cycle. Earthshine must peak near new moon and fall near
    // zero at full moon, and libration must stay within its physical range.
    RuntimeAstronomySettings settings;
    settings.epoch_unix_seconds = 1'798'779'600.0;
    settings.observer_latitude_degrees = 25.77;
    settings.observer_longitude_degrees = -80.19;
    const auto beginning = evaluate_runtime_celestial_frame(0U, settings);
    bool started = false;
    double previous = beginning.moon_phase;
    double start_offset = 0.0;
    for (int h = 1; h <= 24 * 31; ++h) {
        settings.epoch_unix_seconds = 1'798'779'600.0 + h * 3600.0;
        const auto f = evaluate_runtime_celestial_frame(0U, settings);
        if (previous > 0.9 && f.moon_phase < 0.1) {
            start_offset = h * 3600.0;
            started = true;
            break;
        }
        previous = f.moon_phase;
    }
    require(started, "new moon found");
    float maximum = -1.0F;
    float minimum = 2.0F;
    float phase_at_maximum = 0.0F;
    float phase_at_minimum = 0.0F;
    float min_longitude = 100.0F, max_longitude = -100.0F;
    float min_latitude = 100.0F, max_latitude = -100.0F;
    for (int h = -48; h <= 24 * 29; ++h) {
        settings.epoch_unix_seconds = 1'798'779'600.0 + start_offset + h * 3600.0;
        const auto f = evaluate_runtime_celestial_frame(0U, settings);
        const auto d = evaluate_runtime_moon_disc(f);
        require(d.earthshine_factor >= 0.0F && d.earthshine_factor <= 1.0F, "earthshine range");
        min_longitude = std::min(min_longitude, d.libration_longitude_degrees);
        max_longitude = std::max(max_longitude, d.libration_longitude_degrees);
        min_latitude = std::min(min_latitude, d.libration_latitude_degrees);
        max_latitude = std::max(max_latitude, d.libration_latitude_degrees);
        if (h < -48 || h > 24 * 27) continue;
        if (d.earthshine_factor > maximum) {
            maximum = d.earthshine_factor;
            phase_at_maximum = f.moon_phase;
        }
        if (d.earthshine_factor < minimum) {
            minimum = d.earthshine_factor;
            phase_at_minimum = f.moon_phase;
        }
    }
    std::cout << "earthshine max=" << maximum << " at phase=" << phase_at_maximum
              << " min=" << minimum << " at phase=" << phase_at_minimum
              << " libration longitude range=" << min_longitude << ',' << max_longitude
              << " latitude range=" << min_latitude << ',' << max_latitude << '\n';
    require(maximum > 0.98F, "earthshine is strong at new moon");
    require(phase_at_maximum < 0.03F || phase_at_maximum > 0.97F, "earthshine peaks near new moon");
    require(minimum < 0.02F && std::abs(phase_at_minimum - 0.5F) < 0.03F, "earthshine minimum near full moon");
    require(min_longitude > -10.0F && max_longitude < 10.0F && max_longitude - min_longitude > 5.0F,
        "libration longitude varies over the month");
    require(min_latitude > -8.0F && max_latitude < 8.0F && max_latitude - min_latitude > 5.0F,
        "libration latitude varies over the month");
    return 0;
}
