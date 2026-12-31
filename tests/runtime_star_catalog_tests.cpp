#include <vice/runtime/star_catalog.hpp>
#include <vice/world/clock.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <string>
#include <vector>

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

} // namespace

int main() {
    using namespace vice::runtime;

    // 1. Catalog integrity: compact Yale BSC5 (~8.6k stars to mag 6.55), sorted ascending by Vmag.
    const auto catalog = bright_star_catalog();
    require(catalog.size() >= 8000U && catalog.size() <= 9200U,
        "catalog holds ~8.6k naked-eye stars to mag 6.55");
    for (std::size_t i = 1; i < catalog.size(); ++i) {
        require(catalog[i - 1].vmag_milli <= catalog[i].vmag_milli,
            "catalog is sorted ascending by visual magnitude");
    }

    // Sirius is the brightest star in the catalog (Vmag ~ -1.46, RA ~ 101.29 deg, Dec ~ -16.72 deg).
    const CatalogStar sirius = unpack_catalog_star(catalog[0]);
    require(std::abs(sirius.vmag - (-1.46F)) < 0.05F, "brightest star is Sirius at mag -1.46");
    require(std::abs(degrees(sirius.ra_radians) - 101.29F) < 0.1F, "Sirius RA matches J2000");
    require(std::abs(degrees(sirius.dec_radians) - (-16.72F)) < 0.1F, "Sirius Dec matches J2000");

    // 2. B-V color temperature & linear RGB checks.
    const float blue_temp = star_temperature_from_bv(-0.20F);
    const float solar_temp = star_temperature_from_bv(0.65F);
    const float red_temp = star_temperature_from_bv(1.85F);
    require(blue_temp > 12000.0F, "O/B star B-V=-0.20 has hot temperature");
    require(solar_temp > 5200.0F && solar_temp < 6300.0F, "G2 star B-V=0.65 is solar temperature");
    require(red_temp < 3600.0F, "M-giant B-V=1.85 is cool red-orange");

    const auto blue_rgb = star_linear_rgb_from_bv(-0.20F);
    const auto red_rgb = star_linear_rgb_from_bv(1.85F);
    require(blue_rgb.z > blue_rgb.x, "hot blue star has B > R");
    require(red_rgb.x > red_rgb.z * 2.0F, "cool red star has R >> B");

    // 3. Ephemeris / sidereal rotation checks across dates and latitudes.
    // Find Polaris (Dec > +89.0 deg, Vmag ~ 2.02).
    bool found_polaris = false;
    CatalogStar polaris{};
    for (const auto& rec : catalog) {
        const CatalogStar s = unpack_catalog_star(rec);
        if (degrees(s.dec_radians) > 89.0F && s.vmag < 2.5F) {
            polaris = s;
            found_polaris = true;
            break;
        }
    }
    require(found_polaris, "Polaris is present in catalog");

    // At Miami (lat 25.77 N, lon -80.19 W), Polaris altitude must stay within ~1 deg of +25.77 deg
    // and due North (-Z) at any date/time of year.
    RuntimeAstronomySettings miami;
    miami.observer_latitude_degrees = 25.77;
    miami.observer_longitude_degrees = -80.19;
    miami.epoch_unix_seconds = 1'798'779'600.0; // 2027-01-01 05:00:00 UTC (midnight EST)
    const RuntimeCelestialFrame miami_jan = evaluate_runtime_celestial_frame(0U, miami);
    const auto polaris_miami = equatorial_to_local_direction(polaris.equatorial_direction, miami_jan);
    const float polaris_alt_deg = degrees(std::asin(std::clamp(polaris_miami.y, -1.0F, 1.0F)));
    require(std::abs(polaris_alt_deg - 25.77F) < 1.2F, "Polaris altitude matches Miami latitude");
    require(polaris_miami.z < -0.85F, "Polaris sits in the northern sky (-Z)");

    // Sirius at Miami winter midnight (2027-01-01 05:00 UTC, LST ~ 6h 41m, RA_Sirius ~ 6h 45m):
    // Sirius should be right near upper culmination on the southern meridian (+Z) at alt ~ 90 - (25.77 + 16.72) = 47.5 deg!
    const auto sirius_miami = equatorial_to_local_direction(sirius.equatorial_direction, miami_jan);
    const float sirius_alt_deg = degrees(std::asin(std::clamp(sirius_miami.y, -1.0F, 1.0F)));
    require(std::abs(sirius_alt_deg - 47.5F) < 3.0F,
        "Sirius culminates near 47.5 deg altitude at Miami winter midnight");
    require(sirius_miami.z > 0.55F, "Sirius is in the southern sky (+Z) at culmination");

    // 6 hours later, Sirius has set toward the west (-X) and lower altitude.
    const std::uint64_t six_hours_ticks = 6ULL * 3600ULL * vice::world::world_ticks_per_second;
    const RuntimeCelestialFrame miami_dawn = evaluate_runtime_celestial_frame(six_hours_ticks, miami);
    const auto sirius_dawn = equatorial_to_local_direction(sirius.equatorial_direction, miami_dawn);
    require(sirius_dawn.y < sirius_miami.y - 0.5F, "Sirius descends westward over 6 sidereal hours");
    require(sirius_dawn.x < -0.4F, "Sirius moves toward the western horizon (-X)");

    // 4. Star count vs limiting magnitude & Bortle / moonlight / Low-tier dimming.
    const std::size_t n_mag1 = star_count_for_limiting_magnitude(1.0F);
    const std::size_t n_mag3 = star_count_for_limiting_magnitude(3.0F);
    const std::size_t n_mag5 = star_count_for_limiting_magnitude(5.0F);
    const std::size_t n_mag65 = star_count_for_limiting_magnitude(6.5F);
    require(n_mag1 >= 10U && n_mag1 <= 25U, "mag <= 1.0 has ~15 brightest stars");
    require(n_mag3 > n_mag1 * 5U, "mag <= 3.0 significantly expands star count");
    require(n_mag5 > n_mag3 * 5U, "mag <= 5.0 expands star count");
    require(n_mag65 > 8000U, "mag <= 6.5 includes >8000 stars");

    const float dark_lim = star_limiting_magnitude(1.0F, 0.0F, 1.0F, false);
    const float moon_lim = star_limiting_magnitude(1.0F, 0.002F, 1.0F, false);
    const float urban_lim = star_limiting_magnitude(1.0F, 0.0F, 8.0F, false);
    const float low_lim = star_limiting_magnitude(1.0F, 0.0F, 1.0F, true);
    require(dark_lim > 6.4F, "Bortle 1 new moon reaches mag 6.5+");
    require(moon_lim < dark_lim - 0.6F, "full moon reduces limiting magnitude");
    require(urban_lim < dark_lim - 2.0F, "Bortle 8 light pollution strongly reduces limiting magnitude");
    require(low_lim <= 4.55F, "Low tier caps limiting magnitude at 4.5");
    require(star_count_for_limiting_magnitude(urban_lim) < star_count_for_limiting_magnitude(dark_lim) / 4U,
        "Bortle 8 shows far fewer stars than Bortle 1");

    // 5. Atmospheric airmass and wavelength-dependent horizon extinction.
    const float am_zenith = atmospheric_airmass(std::numbers::pi_v<float> * 0.5F);
    const float am_low = atmospheric_airmass(0.05F);
    require(std::abs(am_zenith - 1.0F) < 0.02F, "zenith airmass is ~1.0");
    require(am_low > 10.0F, "near-horizon airmass exceeds 10");

    const auto ext_zenith = atmospheric_star_extinction(std::numbers::pi_v<float> * 0.5F);
    const auto ext_low = atmospheric_star_extinction(0.05F);
    require(ext_zenith.x > 0.7F && ext_zenith.z > 0.6F, "zenith extinction is mild");
    require(ext_low.x < ext_zenith.x * 0.35F, "horizon strongly dims stars");
    require(ext_low.z < ext_low.x * 0.5F, "horizon reddens stars (blue extinguishes faster than red)");

    // 6. GPU instance packing sanity.
    std::vector<GpuStarInstance> gpu_stars;
    build_gpu_star_instances(gpu_stars);
    require(gpu_stars.size() == catalog.size(), "GPU star buffer matches catalog size");
    require(std::abs(gpu_stars[0].vmag - (-1.46F)) < 0.05F, "first GPU star is Sirius");

    std::cout << "PASS: runtime_star_catalog_tests (" << catalog.size() << " stars)" << std::endl;
    return 0;
}
