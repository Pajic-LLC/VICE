#include <vice/runtime/planets.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <string>

namespace {

int failures = 0;

void check(const bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << std::endl;
        ++failures;
    }
}

double degrees(const double radians) {
    return radians * (180.0 / std::numbers::pi_v<double>);
}

// Great-circle separation between two equatorial positions, in degrees.
double separation_deg(
    const double ra_a, const double dec_a, const double ra_b, const double dec_b
) {
    constexpr double d2r = std::numbers::pi_v<double> / 180.0;
    const double a1 = ra_a * d2r, d1 = dec_a * d2r, a2 = ra_b * d2r, d2 = dec_b * d2r;
    const double c = std::sin(d1) * std::sin(d2) + std::cos(d1) * std::cos(d2) * std::cos(a1 - a2);
    return degrees(std::acos(std::clamp(c, -1.0, 1.0)));
}

struct Reference {
    vice::runtime::SolarSystemPlanet planet;
    const char* name;
    double ra_deg;
    double dec_deg;
    double magnitude;
};

struct Epoch {
    const char* label;
    double unix_seconds;
    Reference refs[5];
};

// Geocentric J2000 RA/Dec and apparent V magnitude from JPL Horizons
// (observer at the geocenter, QUANTITIES 1 and 9). Horizons reports Saturn
// including its rings, which the engine's Mallama & Hilton ring term models.
constexpr Epoch kEpochs[] = {
    {"2000-01-01 12:00 UTC (J2000.0)", 946'728'000.0, {
        {vice::runtime::SolarSystemPlanet::mercury, "Mercury", 272.08522, -24.42038, -0.734},
        {vice::runtime::SolarSystemPlanet::venus, "Venus", 239.90118, -18.45185, -4.066},
        {vice::runtime::SolarSystemPlanet::mars, "Mars", 330.52460, -13.18050, 1.083},
        {vice::runtime::SolarSystemPlanet::jupiter, "Jupiter", 23.86983, 8.59590, -2.521},
        {vice::runtime::SolarSystemPlanet::saturn, "Saturn", 38.76600, 12.61628, 0.104},
    }},
    {"2024-06-01 00:00 UTC", 1'717'200'000.0, {
        {vice::runtime::SolarSystemPlanet::mercury, "Mercury", 53.21933, 17.68339, -0.852},
        {vice::runtime::SolarSystemPlanet::venus, "Venus", 68.05186, 21.69788, -3.898},
        {vice::runtime::SolarSystemPlanet::mars, "Mars", 22.22870, 8.05105, 1.113},
        {vice::runtime::SolarSystemPlanet::jupiter, "Jupiter", 59.10213, 19.67164, -1.994},
        {vice::runtime::SolarSystemPlanet::saturn, "Saturn", 350.07203, -6.29375, 1.020},
    }},
    {"2025-01-01 00:00 UTC", 1'735'689'600.0, {
        {vice::runtime::SolarSystemPlanet::mercury, "Mercury", 258.70228, -21.91265, -0.374},
        {vice::runtime::SolarSystemPlanet::venus, "Venus", 330.06098, -13.70458, -4.428},
        {vice::runtime::SolarSystemPlanet::mars, "Mars", 124.74927, 23.62438, -1.258},
        {vice::runtime::SolarSystemPlanet::jupiter, "Jupiter", 71.50392, 21.74080, -2.739},
        {vice::runtime::SolarSystemPlanet::saturn, "Saturn", 346.19342, -8.05031, 1.057},
    }},
    {"2026-01-01 00:00 UTC", 1'767'225'600.0, {
        {vice::runtime::SolarSystemPlanet::mercury, "Mercury", 268.13109, -23.99489, -0.595},
        {vice::runtime::SolarSystemPlanet::venus, "Venus", 279.66547, -23.64468, -3.911},
        {vice::runtime::SolarSystemPlanet::mars, "Mars", 283.48904, -23.75166, 1.071},
        {vice::runtime::SolarSystemPlanet::jupiter, "Jupiter", 112.72933, 22.03458, -2.670},
        {vice::runtime::SolarSystemPlanet::saturn, "Saturn", 357.04711, -3.74068, 1.007},
    }},
};

constexpr double kMaxSeparationDeg = 1.0;
constexpr double kMaxMagnitudeError = 0.35;

} // namespace

int main() {
    using namespace vice::runtime;

    double worst_sep = 0.0;
    double worst_mag = 0.0;
    for (const Epoch& epoch : kEpochs) {
        RuntimeAstronomySettings settings;
        settings.epoch_unix_seconds = epoch.unix_seconds;
        settings.observer_latitude_degrees = 25.77;
        settings.observer_longitude_degrees = -80.19;
        const RuntimeCelestialFrame celestial = evaluate_runtime_celestial_frame(0U, settings);
        const RuntimePlanetsFrame planets = evaluate_runtime_planets(celestial);
        const RuntimePlanetsFrame again = evaluate_runtime_planets(celestial);

        for (const Reference& ref : epoch.refs) {
            const RuntimePlanetState& p = planets.planets[static_cast<std::size_t>(ref.planet)];
            const double sep = separation_deg(
                degrees(p.ra_radians), degrees(p.dec_radians), ref.ra_deg, ref.dec_deg
            );
            const double mag_err = std::abs(static_cast<double>(p.apparent_magnitude) - ref.magnitude);
            worst_sep = std::max(worst_sep, sep);
            worst_mag = std::max(worst_mag, mag_err);
            std::cout << epoch.label << " " << ref.name << ": RA " << degrees(p.ra_radians)
                      << " Dec " << degrees(p.dec_radians) << " sep " << sep << " deg, mag "
                      << p.apparent_magnitude << " (Horizons " << ref.magnitude << ")" << std::endl;
            const std::string tag = std::string(epoch.label) + " " + ref.name;
            check(sep < kMaxSeparationDeg, tag + " within 1 deg of JPL Horizons");
            check(mag_err < kMaxMagnitudeError, tag + " magnitude within 0.35 of JPL Horizons");
            check(
                again.planets[static_cast<std::size_t>(ref.planet)].ra_radians == p.ra_radians,
                tag + " deterministic"
            );

            // Local alt/az must be consistent with the local direction vector.
            const double alt = degrees(std::asin(std::clamp(static_cast<double>(p.local_direction.y), -1.0, 1.0)));
            check(std::abs(alt - degrees(p.altitude_radians)) < 0.01, tag + " altitude matches local direction");
        }
    }

    // Magnitude sanity: Venus about -4, Jupiter about -2 across the sampled dates.
    for (const Epoch& epoch : kEpochs) {
        RuntimeAstronomySettings settings;
        settings.epoch_unix_seconds = epoch.unix_seconds;
        const RuntimePlanetsFrame planets =
            evaluate_runtime_planets(evaluate_runtime_celestial_frame(0U, settings));
        const float venus = planets.planets[static_cast<std::size_t>(SolarSystemPlanet::venus)].apparent_magnitude;
        const float jupiter = planets.planets[static_cast<std::size_t>(SolarSystemPlanet::jupiter)].apparent_magnitude;
        check(venus < -3.5F && venus > -4.9F, std::string(epoch.label) + " Venus magnitude about -4");
        check(jupiter < -1.8F && jupiter > -3.0F, std::string(epoch.label) + " Jupiter magnitude about -2");
    }

    {
        RuntimeAstronomySettings settings;
        settings.epoch_unix_seconds = 946'728'000.0;
        const RuntimePlanetsFrame planets =
            evaluate_runtime_planets(evaluate_runtime_celestial_frame(0U, settings));
        const auto& mars = planets.planets[static_cast<std::size_t>(SolarSystemPlanet::mars)];
        const auto& venus = planets.planets[static_cast<std::size_t>(SolarSystemPlanet::venus)];
        check(mars.linear_rgb.x > mars.linear_rgb.z * 2.0F, "Mars renders reddish");
        check(venus.linear_rgb.x >= venus.linear_rgb.z, "Venus renders white");
        for (const auto& s : planets.planets) {
            check(s.heliocentric_distance_au > 0.25F && s.heliocentric_distance_au < 11.0F, "heliocentric distance physical");
            check(s.geocentric_distance_au > 0.25F && s.geocentric_distance_au < 12.0F, "geocentric distance physical");
            check(s.illuminated_fraction >= 0.0F && s.illuminated_fraction <= 1.0F, "illuminated fraction in [0,1]");
        }
    }

    std::cout << "worst separation " << worst_sep << " deg, worst magnitude error " << worst_mag << std::endl;
    if (failures != 0) {
        std::cerr << failures << " planet checks failed" << std::endl;
        return 1;
    }
    std::cout << "PASS: runtime_planets_tests" << std::endl;
    return 0;
}
