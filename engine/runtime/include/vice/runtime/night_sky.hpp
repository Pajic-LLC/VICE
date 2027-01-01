#pragma once

#include <vice/math/math.hpp>
#include <vice/runtime/astronomy.hpp>

namespace vice::runtime {

// Milky Way and airglow (ADR 0062). Both are evaluated from the same celestial
// frame as the stars (ADR 0059), so they follow sidereal time and latitude.

// IAU J2000 galactic frame: north galactic pole and the galactic centre (l = 0, b = 0),
// which lies toward Sagittarius A*.
inline constexpr double galactic_pole_ra_degrees = 192.85948;
inline constexpr double galactic_pole_dec_degrees = 27.12825;
inline constexpr double galactic_center_ra_degrees = 266.4051;
inline constexpr double galactic_center_dec_degrees = -28.936175;

// Intrinsic surface brightness of the Milky Way bulge around the galactic centre,
// and of the airglow layer at the zenith (V band, magnitudes per square arcsecond).
inline constexpr float milky_way_core_surface_brightness = 20.6F;
inline constexpr float airglow_zenith_surface_brightness = 22.0F;

// Star-field radiance scale (flux_scale in the star pass, ADR 0059) and the
// solid angle of one pixel at the 1280x720 / 60 degree reference view, in square
// arcseconds. Extended sources use radiance = flux_scale * pixel_area * 10^(-0.4 SB).
inline constexpr float night_sky_star_flux_scale = 0.045F;
inline constexpr float night_sky_reference_pixel_arcsec2 = 109430.0F;

struct RuntimeGalacticHorizontal {
    math::Vec3 local_direction{0.0F, 0.0F, -1.0F};
    float altitude_degrees = 0.0F;
    float azimuth_degrees = 0.0F; // compass azimuth, 0 north, 90 east
};

// J2000 equatorial unit vector (x toward RA 0, z toward the north celestial pole).
[[nodiscard]] math::Vec3 galactic_center_equatorial_direction() noexcept;

[[nodiscard]] RuntimeGalacticHorizontal evaluate_galactic_center(
    const RuntimeCelestialFrame& celestial
) noexcept;

// Galactic longitude and latitude (degrees) of a J2000 equatorial direction.
struct RuntimeGalacticCoordinates {
    float longitude_degrees = 0.0F; // [-180, 180], 0 at the galactic centre
    float latitude_degrees = 0.0F;
};
[[nodiscard]] RuntimeGalacticCoordinates equatorial_to_galactic(math::Vec3 equatorial) noexcept;

// Procedural Milky Way surface brightness in mag/arcsec^2 at galactic (l, b),
// before extinction. Returns a large value (>= 40) where the glow is negligible.
[[nodiscard]] float milky_way_surface_brightness(
    float longitude_degrees,
    float latitude_degrees
) noexcept;

// Fraction of the Milky Way radiance that survives twilight and moonlight.
// 1 on a dark moonless night, ~0 in daylight, and a few percent under a full moon.
[[nodiscard]] float milky_way_visibility_factor(
    float star_visibility,
    float moon_ambient_intensity
) noexcept;

// van Rhijn enhancement of a thin emission layer at layer_height_km.
[[nodiscard]] float airglow_van_rhijn(float altitude_radians, float layer_height_km = 95.0F) noexcept;

// Airglow surface brightness at the zenith, mag/arcsec^2, with a small
// deterministic solar-cycle and seasonal variation derived from the Julian day.
[[nodiscard]] float airglow_zenith_surface_brightness_at(double julian_day) noexcept;

// Converts a V-band surface brightness (mag/arcsec^2) to engine HDR radiance
// through the star magnitude-to-flux path.
[[nodiscard]] float surface_brightness_to_radiance(float mag_per_arcsec2) noexcept;

struct RuntimeNightSkyBrightness {
    float milky_way_factor = 0.0F;          // milky_way_visibility_factor
    float milky_way_core_radiance = 0.0F;   // core radiance above the atmosphere-free core SB, after factor
    float airglow_zenith_mag = airglow_zenith_surface_brightness;
    float airglow_zenith_radiance = 0.0F;
    float milky_way_zenith_radiance = 0.0F; // Milky Way radiance toward the zenith after factor
    float zenith_sky_mag = 22.0F;           // combined natural zenith brightness, mag/arcsec^2
    float bortle_added_radiance = 0.0F;     // reserved for the light-pollution term (later PR)
};

// bortle_added_radiance lets a later Bortle/light-pollution model add sky glow on top.
[[nodiscard]] RuntimeNightSkyBrightness evaluate_night_sky_brightness(
    const RuntimeCelestialFrame& celestial,
    float moon_ambient_intensity,
    float bortle_added_radiance = 0.0F
) noexcept;

} // namespace vice::runtime
