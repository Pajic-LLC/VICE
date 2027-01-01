#include <vice/runtime/night_sky.hpp>


#include <vice/runtime/star_catalog.hpp>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace vice::runtime {
namespace {

constexpr double pi = std::numbers::pi_v<double>;
constexpr double d2r = pi / 180.0;

[[nodiscard]] math::Vec3 equatorial_from_degrees(const double ra_deg, const double dec_deg) noexcept {
    const double ra = ra_deg * d2r;
    const double dec = dec_deg * d2r;
    return {
        static_cast<float>(std::cos(dec) * std::cos(ra)),
        static_cast<float>(std::cos(dec) * std::sin(ra)),
        static_cast<float>(std::sin(dec)),
    };
}

[[nodiscard]] double dot3(const math::Vec3 a, const math::Vec3 b) noexcept {
    return static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y + static_cast<double>(a.z) * b.z;
}

[[nodiscard]] math::Vec3 galactic_y_axis() noexcept {
    const math::Vec3 p = equatorial_from_degrees(galactic_pole_ra_degrees, galactic_pole_dec_degrees);
    const math::Vec3 c = equatorial_from_degrees(galactic_center_ra_degrees, galactic_center_dec_degrees);
    const math::Vec3 y{
        p.y * c.z - p.z * c.y,
        p.z * c.x - p.x * c.z,
        p.x * c.y - p.y * c.x,
    };
    return math::normalize(y);
}

// Mirrors the shader's procedural model (sky_shaders.hpp, vice_milky_way_*).
[[nodiscard]] float milky_way_relative_intensity(const float l_deg, const float b_deg) noexcept {
    const float l = l_deg * static_cast<float>(d2r);
    const float b = b_deg * static_cast<float>(d2r);
    const float band = std::exp(-0.5F * (b / 0.15F) * (b / 0.15F));
    const float along = 0.30F + 0.70F * std::pow(0.5F * (1.0F + std::cos(l)), 1.5F);
    const float bulge = 0.9F * std::exp(-0.5F * (l / 0.22F) * (l / 0.22F)) *
        std::exp(-0.5F * (b / 0.09F) * (b / 0.09F));
    // Broad structure: deterministic smooth variation along the band.
    const float structure = 1.0F + 0.18F * std::sin(3.0F * l + 1.3F) + 0.10F * std::sin(7.0F * l - 0.4F + 2.0F * b);
    // Great Rift: dust lane slightly north of the plane from Cygnus through Aquila to Sagittarius.
    const float lane_offset = b - 0.026F;
    const float lane = std::exp(-0.5F * (lane_offset / 0.030F) * (lane_offset / 0.030F));
    const float rift_extent = std::exp(-0.5F * ((l - 0.35F) / 1.05F) * ((l - 0.35F) / 1.05F));
    const float dust = 1.0F - 0.68F * lane * rift_extent;
    const float halo = 0.05F * std::exp(-0.5F * (b / 0.60F) * (b / 0.60F)) * (0.5F + 0.5F * along);
    return std::max((band * along * structure + bulge) * dust + halo, 0.0F);
}

} // namespace

math::Vec3 galactic_center_equatorial_direction() noexcept {
    return equatorial_from_degrees(galactic_center_ra_degrees, galactic_center_dec_degrees);
}

RuntimeGalacticHorizontal evaluate_galactic_center(const RuntimeCelestialFrame& celestial) noexcept {
    RuntimeGalacticHorizontal out;
    out.local_direction = equatorial_to_local_direction(galactic_center_equatorial_direction(), celestial);
    const math::Vec3 n = math::normalize(out.local_direction);
    out.altitude_degrees = static_cast<float>(std::asin(std::clamp(static_cast<double>(n.y), -1.0, 1.0)) / d2r);
    double az = std::atan2(static_cast<double>(n.x), -static_cast<double>(n.z)) / d2r;
    if (az < 0.0) {
        az += 360.0;
    }
    out.azimuth_degrees = static_cast<float>(az);
    return out;
}

RuntimeGalacticCoordinates equatorial_to_galactic(const math::Vec3 equatorial) noexcept {
    const math::Vec3 e = math::normalize(equatorial);
    const math::Vec3 p = equatorial_from_degrees(galactic_pole_ra_degrees, galactic_pole_dec_degrees);
    const math::Vec3 c = equatorial_from_degrees(galactic_center_ra_degrees, galactic_center_dec_degrees);
    const math::Vec3 y = galactic_y_axis();
    RuntimeGalacticCoordinates g;
    g.latitude_degrees = static_cast<float>(std::asin(std::clamp(dot3(e, p), -1.0, 1.0)) / d2r);
    g.longitude_degrees = static_cast<float>(std::atan2(dot3(e, y), dot3(e, c)) / d2r);
    return g;
}

float milky_way_surface_brightness(const float longitude_degrees, const float latitude_degrees) noexcept {
    float l = std::fmod(longitude_degrees + 180.0F, 360.0F);
    if (l < 0.0F) {
        l += 360.0F;
    }
    l -= 180.0F;
    const float intensity = milky_way_relative_intensity(l, latitude_degrees);
    if (intensity <= 1.0e-4F) {
        return 40.0F;
    }
    return std::min(milky_way_core_surface_brightness - 2.5F * std::log10(intensity), 40.0F);
}

float milky_way_visibility_factor(const float star_visibility, const float moon_ambient_intensity) noexcept {
    const float vis = std::clamp(star_visibility, 0.0F, 1.0F);
    if (vis <= 0.001F) {
        return 0.0F;
    }
    // Twilight suppresses diffuse glow faster than point stars.
    const float twilight = vis * vis;
    // Moonlit sky glow: the starlight floor (0.0012) is moonless; the lunar part
    // raises the background until the diffuse band loses contrast.
    constexpr float starlight_floor = 0.0012F;
    const float lunar = std::max(moon_ambient_intensity - starlight_floor, 0.0F);
    const float moonlight = 1.0F / (1.0F + lunar * 3600.0F);
    return twilight * moonlight;
}

float airglow_van_rhijn(const float altitude_radians, const float layer_height_km) noexcept {
    constexpr float earth_radius_km = 6371.0F;
    const float ratio = earth_radius_km / (earth_radius_km + std::max(layer_height_km, 1.0F));
    const float sin_alt = std::sin(std::clamp(altitude_radians, 0.0F, 1.5707963F));
    const float denom = std::sqrt(std::max(1.0F - ratio * ratio * (1.0F - sin_alt * sin_alt), 1.0e-4F));
    return std::min(1.0F / denom, 6.0F);
}

float airglow_zenith_surface_brightness_at(const double julian_day) noexcept {
    if (!std::isfinite(julian_day)) {
        return airglow_zenith_surface_brightness;
    }
    const double days = julian_day - 2'451'545.0;
    // ~11-year solar cycle and a seasonal term, together within about +/-0.25 mag.
    const double solar = 0.18 * std::sin(2.0 * pi * days / 4018.0 + 0.9);
    const double seasonal = 0.07 * std::sin(2.0 * pi * days / 365.25);
    return static_cast<float>(static_cast<double>(airglow_zenith_surface_brightness) + solar + seasonal);
}

float surface_brightness_to_radiance(const float mag_per_arcsec2) noexcept {
    if (!std::isfinite(mag_per_arcsec2) || mag_per_arcsec2 >= 40.0F) {
        return 0.0F;
    }
    return night_sky_star_flux_scale * night_sky_reference_pixel_arcsec2 * std::pow(10.0F, -0.4F * mag_per_arcsec2);
}

RuntimeNightSkyBrightness evaluate_night_sky_brightness(
    const RuntimeCelestialFrame& celestial,
    const float moon_ambient_intensity,
    const float bortle_added_radiance
) noexcept {
    RuntimeNightSkyBrightness out;
    out.milky_way_factor = milky_way_visibility_factor(celestial.star_visibility, moon_ambient_intensity);
    const float night = std::clamp(celestial.star_visibility, 0.0F, 1.0F);
    out.milky_way_core_radiance =
        surface_brightness_to_radiance(milky_way_core_surface_brightness) * out.milky_way_factor;
    out.airglow_zenith_mag = airglow_zenith_surface_brightness_at(celestial.julian_day);
    out.airglow_zenith_radiance = surface_brightness_to_radiance(out.airglow_zenith_mag) * night;

    // Zenith direction in the equatorial frame.
    const math::Vec3 zenith_local{0.0F, 1.0F, 0.0F};
    const float sin_lat = celestial.sin_latitude;
    const float cos_lat = celestial.cos_latitude;
    const float sin_lst = celestial.sin_local_sidereal;
    const float cos_lst = celestial.cos_local_sidereal;
    const float east = zenith_local.x;
    const float up = zenith_local.y;
    const float north = -zenith_local.z;
    const math::Vec3 zenith_eq{
        -sin_lst * east - sin_lat * cos_lst * north + cos_lat * cos_lst * up,
        cos_lst * east - sin_lat * sin_lst * north + cos_lat * sin_lst * up,
        cos_lat * north + sin_lat * up,
    };
    const RuntimeGalacticCoordinates g = equatorial_to_galactic(zenith_eq);
    out.milky_way_zenith_radiance =
        surface_brightness_to_radiance(milky_way_surface_brightness(g.longitude_degrees, g.latitude_degrees)) *
        out.milky_way_factor;

    // Moonlit sky background, mapped so the moonless floor sits near 22 mag/arcsec^2
    // and a full moon overhead adds roughly 3 mag of sky brightness.
    const float lunar = std::max(moon_ambient_intensity - 0.0012F, 0.0F);
    const float moon_radiance = surface_brightness_to_radiance(22.0F) * (lunar / 0.0085F) * 15.0F * night;
    out.bortle_added_radiance = std::max(bortle_added_radiance, 0.0F);
    const float total = out.airglow_zenith_radiance + out.milky_way_zenith_radiance + moon_radiance +
        out.bortle_added_radiance;
    if (total <= 0.0F) {
        // No natural night component (daylight): report the dark-sky reference.
        out.zenith_sky_mag = airglow_zenith_surface_brightness;
        return out;
    }
    out.zenith_sky_mag = -2.5F * std::log10(total / (night_sky_star_flux_scale * night_sky_reference_pixel_arcsec2));
    return out;
}

} // namespace vice::runtime
