#include <vice/runtime/planets.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <string>

namespace {

void require(const bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << std::endl;
        std::exit(1);
    }
}

float degrees(const float radians) {
    return radians * (180.0F / std::numbers::pi_v<float>);
}

float angle_diff_deg(float a, float b) {
    float d = std::fmod(a - b + 540.0F, 360.0F) - 180.0F;
    return std::abs(d);
}

} // namespace

int main() {
    using namespace vice::runtime;

    // Reference date 1: J2000.0 (2000-01-01 12:00:00 UTC, JD 2451545.0)
    // Known JPL Horizons J2000 equatorial coordinates:
    //   Venus:   RA ~ 240.3 deg (16h 01m), Dec ~ -18.7 deg, mag ~ -4.0
    //   Mars:    RA ~ 326.8 deg (21h 47m), Dec ~ -14.5 deg, mag ~ +1.1
    //   Jupiter: RA ~  24.0 deg (01h 36m), Dec ~  +8.6 deg, mag ~ -2.5
    //   Saturn:  RA ~  39.6 deg (02h 38m), Dec ~ +12.8 deg, mag ~ +0.1
    RuntimeAstronomySettings j2000;
    j2000.epoch_unix_seconds = 946'728'000.0; // 2000-01-01 12:00:00 UTC
    j2000.observer_latitude_degrees = 25.77;
    j2000.observer_longitude_degrees = -80.19;
    const RuntimeCelestialFrame cel_j2000 = evaluate_runtime_celestial_frame(0U, j2000);
    const RuntimePlanetsFrame p_j2000 = evaluate_runtime_planets(cel_j2000);

    const auto& venus_2000 = p_j2000.planets[static_cast<std::size_t>(SolarSystemPlanet::venus)];
    const auto& mars_2000 = p_j2000.planets[static_cast<std::size_t>(SolarSystemPlanet::mars)];
    const auto& jup_2000 = p_j2000.planets[static_cast<std::size_t>(SolarSystemPlanet::jupiter)];
    const auto& sat_2000 = p_j2000.planets[static_cast<std::size_t>(SolarSystemPlanet::saturn)];

    require(angle_diff_deg(degrees(venus_2000.ra_radians), 240.3F) < 2.0F, "Venus J2000 RA matches ephemeris");
    require(std::abs(degrees(venus_2000.dec_radians) - (-18.7F)) < 2.0F, "Venus J2000 Dec matches ephemeris");
    require(venus_2000.apparent_magnitude < -3.5F && venus_2000.apparent_magnitude > -4.7F, "Venus magnitude is ~-4.0");

    require(angle_diff_deg(degrees(mars_2000.ra_radians), 326.8F) < 2.0F, "Mars J2000 RA matches ephemeris");
    require(std::abs(degrees(mars_2000.dec_radians) - (-14.5F)) < 2.0F, "Mars J2000 Dec matches ephemeris");
    require(mars_2000.apparent_magnitude > 0.5F && mars_2000.apparent_magnitude < 1.6F, "Mars J2000 magnitude is ~+1.1");

    require(angle_diff_deg(degrees(jup_2000.ra_radians), 24.0F) < 2.0F, "Jupiter J2000 RA matches ephemeris");
    require(std::abs(degrees(jup_2000.dec_radians) - 8.6F) < 2.0F, "Jupiter J2000 Dec matches ephemeris");
    require(jup_2000.apparent_magnitude < -2.0F && jup_2000.apparent_magnitude > -3.0F, "Jupiter magnitude is ~-2.5");

    require(angle_diff_deg(degrees(sat_2000.ra_radians), 39.6F) < 2.0F, "Saturn J2000 RA matches ephemeris");
    require(std::abs(degrees(sat_2000.dec_radians) - 12.8F) < 2.0F, "Saturn J2000 Dec matches ephemeris");
    require(sat_2000.apparent_magnitude > -0.5F && sat_2000.apparent_magnitude < 1.0F, "Saturn magnitude is ~+0.1");

    // Reference date 2: 2025-01-01 00:00:00 UTC (JD 2460676.5)
    // Jupiter in Taurus (RA ~ 72 deg, Dec ~ +21.7 deg, bright near opposition ~ -2.7)
    // Mars in Cancer approaching opposition (RA ~ 125 deg, Dec ~ +22.4 deg, bright ~ -1.2)
    // Saturn in Aquarius (RA ~ 347 deg, Dec ~ -7.3 deg)
    RuntimeAstronomySettings jan2025;
    jan2025.epoch_unix_seconds = 1'735'689'600.0; // 2025-01-01 00:00:00 UTC
    const RuntimeCelestialFrame cel_2025 = evaluate_runtime_celestial_frame(0U, jan2025);
    const RuntimePlanetsFrame p_2025 = evaluate_runtime_planets(cel_2025);

    const auto& mars_2025 = p_2025.planets[static_cast<std::size_t>(SolarSystemPlanet::mars)];
    const auto& jup_2025 = p_2025.planets[static_cast<std::size_t>(SolarSystemPlanet::jupiter)];
    const auto& sat_2025 = p_2025.planets[static_cast<std::size_t>(SolarSystemPlanet::saturn)];

    require(angle_diff_deg(degrees(mars_2025.ra_radians), 125.0F) < 3.0F, "Mars 2025-01-01 RA matches ephemeris");
    require(mars_2025.apparent_magnitude < -0.5F, "Mars near 2025 opposition is brighter than -0.5 mag");
    require(angle_diff_deg(degrees(jup_2025.ra_radians), 72.0F) < 3.0F, "Jupiter 2025-01-01 RA matches ephemeris");
    require(angle_diff_deg(degrees(sat_2025.ra_radians), 347.0F) < 3.0F, "Saturn 2025-01-01 RA matches ephemeris");

    // Color sanity: Mars is distinctly reddish (R > B * 2), Venus is warm white.
    require(mars_2000.linear_rgb.x > mars_2000.linear_rgb.z * 2.0F, "Mars renders rusty red-orange");
    require(venus_2000.linear_rgb.x > venus_2000.linear_rgb.z, "Venus renders creamy pale yellow-white");

    // All geocentric distances and heliocentric distances are physically positive and sane.
    for (const auto& s : p_2025.planets) {
        require(s.heliocentric_distance_au > 0.25F && s.heliocentric_distance_au < 11.0F, "heliocentric distance in AU is physical");
        require(s.geocentric_distance_au > 0.25F && s.geocentric_distance_au < 12.0F, "geocentric distance in AU is physical");
        require(s.illuminated_fraction >= 0.0F && s.illuminated_fraction <= 1.0F, "illuminated fraction in [0,1]");
    }

    std::cout << "PASS: runtime_planets_tests" << std::endl;
    return 0;
}
