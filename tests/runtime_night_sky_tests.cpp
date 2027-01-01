#include <vice/runtime/astronomy.hpp>
#include <vice/runtime/night_sky.hpp>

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

struct Reference {
    const char* label;
    double unix_seconds;
    double altitude_degrees;
    double azimuth_degrees;
};

// Galactic centre (l = 0, b = 0) horizontal coordinates for Miami (25.77 N, 80.19 W),
// computed independently from the IAU J2000 galactic frame and Greenwich mean sidereal time.
constexpr Reference kReferences[] = {
    {"2000-01-01 12:00 UTC", 946'728'000.0, 6.230, 126.382},
    {"2024-06-01 00:00 UTC", 1'717'200'000.0, -17.534, 114.262},
    {"2025-01-01 00:00 UTC", 1'735'689'600.0, -32.326, 250.713},
    {"2026-07-15 04:00 UTC", 1'784'088'000.0, 34.946, 186.869},
    {"2026-12-31 05:00 UTC", 1'798'693'200.0, -82.186, 115.708},
};

double wrap_delta(double d) {
    while (d > 180.0) d -= 360.0;
    while (d < -180.0) d += 360.0;
    return d;
}

} // namespace

int main() {
    using namespace vice::runtime;
    constexpr double d2r = std::numbers::pi_v<double> / 180.0;

    // 1. Galactic centre alt/az at Miami.
    double worst = 0.0;
    for (const Reference& ref : kReferences) {
        RuntimeAstronomySettings settings;
        settings.epoch_unix_seconds = ref.unix_seconds;
        settings.observer_latitude_degrees = 25.77;
        settings.observer_longitude_degrees = -80.19;
        const RuntimeCelestialFrame celestial = evaluate_runtime_celestial_frame(0U, settings);
        const RuntimeGalacticHorizontal gc = evaluate_galactic_center(celestial);
        const RuntimeGalacticHorizontal again = evaluate_galactic_center(celestial);
        const double d_alt = std::abs(gc.altitude_degrees - ref.altitude_degrees);
        const double d_az = std::abs(wrap_delta(gc.azimuth_degrees - ref.azimuth_degrees)) *
            std::cos(ref.altitude_degrees * d2r);
        const double sep = std::hypot(d_alt, d_az);
        worst = std::max(worst, sep);
        std::cout << ref.label << " galactic centre alt " << gc.altitude_degrees << " az " << gc.azimuth_degrees
                  << " (ref " << ref.altitude_degrees << ", " << ref.azimuth_degrees << ") sep " << sep << " deg"
                  << " sun alt " << celestial.sun_altitude_radians / d2r
                  << " moon illum " << celestial.moon_illumination << std::endl;
        check(sep < 1.0, std::string(ref.label) + " galactic centre within 1 deg of reference");
        check(gc.altitude_degrees == again.altitude_degrees && gc.azimuth_degrees == again.azimuth_degrees,
              std::string(ref.label) + " deterministic");
    }
    std::cout << "worst galactic centre separation " << worst << " deg" << std::endl;

    // Galactic frame sanity: the centre is at (0, 0), the pole at b = 90.
    const RuntimeGalacticCoordinates g0 = equatorial_to_galactic(galactic_center_equatorial_direction());
    check(std::abs(g0.longitude_degrees) < 0.01F && std::abs(g0.latitude_degrees) < 0.01F,
          "galactic centre maps to l=0, b=0");

    // 2. Surface brightness profile: core 20-21.5, fainter anticentre, dust lane darker.
    const float core = milky_way_surface_brightness(0.0F, 0.0F);
    const float anti = milky_way_surface_brightness(180.0F, 0.0F);
    const float rift = milky_way_surface_brightness(20.0F, 1.5F);
    const float rift_edge = milky_way_surface_brightness(20.0F, 6.0F);
    const float pole = milky_way_surface_brightness(0.0F, 90.0F);
    std::cout << "SB core " << core << " anticentre " << anti << " rift " << rift << " rift edge " << rift_edge
              << " pole " << pole << std::endl;
    check(core >= 20.0F && core <= 21.5F, "core surface brightness within 20-21.5 mag/arcsec^2");
    check(anti > core + 1.0F, "anticentre fainter than core");
    check(rift > rift_edge, "Great Rift dust lane darker than the band edge beside it");
    check(pole > 24.0F, "galactic pole only has the faint halo");

    // 3. Visibility: moonless night vs full moon vs daytime.
    RuntimeAstronomySettings miami;
    miami.observer_latitude_degrees = 25.77;
    miami.observer_longitude_degrees = -80.19;
    float best_moonless = 0.0F;
    float worst_full = 1.0F;
    float day_factor = 0.0F;
    int moonless_samples = 0;
    int full_samples = 0;
    int day_samples = 0;
    // Scan one year of hourly samples from 2026-01-01.
    for (int hour = 0; hour < 24 * 365; ++hour) {
        miami.epoch_unix_seconds = 1'767'225'600.0 + 3600.0 * hour;
        const RuntimeCelestialFrame c = evaluate_runtime_celestial_frame(0U, miami);
        const RuntimeMoonlightFrame m = evaluate_runtime_moonlight(c);
        const RuntimeNightSkyBrightness sky = evaluate_night_sky_brightness(c, m.ambient_intensity);
        const double sun_alt = c.sun_altitude_radians / d2r;
        const RuntimeGalacticHorizontal gc = evaluate_galactic_center(c);
        if (sun_alt < -18.0 && gc.altitude_degrees > 20.0) {
            if (c.moon_illumination < 0.05F || c.moon_altitude_radians < 0.0F) {
                best_moonless = std::max(best_moonless, sky.milky_way_factor);
                ++moonless_samples;
            }
            if (c.moon_illumination > 0.97F && c.moon_altitude_radians > 0.5F) {
                worst_full = std::min(worst_full, sky.milky_way_factor);
                ++full_samples;
            }
        }
        if (sun_alt > 10.0) {
            day_factor = std::max(day_factor, sky.milky_way_factor);
            ++day_samples;
        }
    }
    std::cout << "moonless dark-night factor max " << best_moonless << " (" << moonless_samples << " samples), full moon factor min "
              << worst_full << " (" << full_samples << " samples), daytime factor max " << day_factor << " (" << day_samples
              << " samples)" << std::endl;
    check(moonless_samples > 0 && best_moonless > 0.9F, "Milky Way visible on moonless dark nights");
    check(full_samples > 0 && worst_full < 0.05F, "Milky Way contributes ~0 under a full moon");
    check(day_samples > 0 && day_factor == 0.0F, "Milky Way contributes 0 in daytime");

    // Radiance path: core radiance equals the star flux scale applied to the core SB.
    const float core_radiance = surface_brightness_to_radiance(milky_way_core_surface_brightness);
    std::cout << "core radiance " << core_radiance << ", airglow zenith radiance "
              << surface_brightness_to_radiance(airglow_zenith_surface_brightness) << std::endl;

    // 4. Airglow.
    float airglow_min = 99.0F;
    float airglow_max = -99.0F;
    for (int day = 0; day < 365 * 12; day += 3) {
        const double jd = 2'451'545.0 + day;
        const float sb = airglow_zenith_surface_brightness_at(jd);
        airglow_min = std::min(airglow_min, sb);
        airglow_max = std::max(airglow_max, sb);
    }
    const float zenith_gain = airglow_van_rhijn(static_cast<float>(90.0 * d2r));
    const float horizon_gain = airglow_van_rhijn(static_cast<float>(5.0 * d2r));
    std::cout << "airglow zenith SB range " << airglow_min << " .. " << airglow_max << ", van Rhijn zenith " << zenith_gain
              << " at 5 deg " << horizon_gain << std::endl;
    check(airglow_min > 21.5F && airglow_max < 22.5F, "airglow zenith brightness near 22 mag/arcsec^2");
    check(std::abs(zenith_gain - 1.0F) < 1.0e-3F, "van Rhijn is 1 at the zenith");
    check(horizon_gain > 3.0F && horizon_gain < 6.0F, "van Rhijn brightens the sky near the horizon");

    if (failures == 0) {
        std::cout << "vice_runtime_night_sky_tests passed" << std::endl;
    }
    return failures == 0 ? 0 : 1;
}
