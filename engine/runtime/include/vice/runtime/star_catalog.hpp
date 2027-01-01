#pragma once

#include <vice/math/math.hpp>
#include <vice/runtime/astronomy.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vice::runtime {

// Compact 8-byte binary representation of a bright star in the J2000 inertial
// equatorial frame (Yale Bright Star Catalog, 5th Revised Edition, public domain).
// Stored sorted ascending by visual magnitude (brightest first) so limiting
// magnitude culling is a simple binary search on the prefix.
struct PackedStarRecord {
    std::uint16_t ra_norm = 0U;   // [0, 65535] -> [0, 2*pi) radians (~19.8 arcsec step)
    std::int16_t dec_norm = 0;    // [-32767, +32767] -> [-pi/2, +pi/2] radians (~9.9 arcsec step)
    std::int16_t vmag_milli = 0;  // visual apparent magnitude * 1000
    std::int16_t bv_milli = 0;    // Johnson B-V color index * 1000
};

static_assert(sizeof(PackedStarRecord) == 8U);

struct CatalogStar {
    float ra_radians = 0.0F;
    float dec_radians = 0.0F;
    math::Vec3 equatorial_direction{1.0F, 0.0F, 0.0F};
    float vmag = 0.0F;
    float bv = 0.0F;
    float temperature_k = 5800.0F;
    math::Vec3 linear_rgb{1.0F, 1.0F, 1.0F};
    float relative_flux = 1.0F;
};

// GPU-ready per-star instance data uploaded once to a static storage buffer.
struct GpuStarInstance {
    float dir_x = 1.0F;
    float dir_y = 0.0F;
    float dir_z = 0.0F;
    float vmag = 0.0F;
    float color_r = 1.0F;
    float color_g = 1.0F;
    float color_b = 1.0F;
    float phase_seed = 0.0F;
};

static_assert(sizeof(GpuStarInstance) == 32U);

// Embedded public-domain Yale Bright Star Catalog (Vmag <= 6.55), sorted by
// visual magnitude ascending.
[[nodiscard]] std::span<const PackedStarRecord> bright_star_catalog() noexcept;

[[nodiscard]] CatalogStar unpack_catalog_star(const PackedStarRecord& record) noexcept;

// Ballesteros (2012) correlated color temperature in Kelvin from Johnson B-V.
[[nodiscard]] float star_temperature_from_bv(float bv) noexcept;

// Planckian blackbody chromaticity converted to linear Rec.709 RGB and
// normalized to unit photopic luminance so Vmag governs perceived brightness.
[[nodiscard]] math::Vec3 star_linear_rgb_from_bv(float bv) noexcept;

// Transforms a J2000 equatorial unit vector into VICE's local tangent frame
// (+X east, +Y up, +Z south) using the celestial frame's latitude and LST.
[[nodiscard]] math::Vec3 equatorial_to_local_direction(
    math::Vec3 equatorial,
    const RuntimeCelestialFrame& celestial
) noexcept;

// Kasten-Young (1989) atmospheric airmass at apparent altitude (radians).
[[nodiscard]] float atmospheric_airmass(float altitude_radians) noexcept;

// Wavelength-dependent Rayleigh + aerosol extinction for starlight near the horizon.
[[nodiscard]] math::Vec3 atmospheric_star_extinction(float altitude_radians) noexcept;

// Effective naked-eye limiting magnitude accounting for twilight/daylight,
// lunar sky glow, Bortle light-pollution class [1, 9], and Low-tier cap.
[[nodiscard]] float star_limiting_magnitude(
    float star_visibility,
    float moon_ambient_intensity,
    float bortle_class = 1.0F,
    bool low_quality_tier = false
) noexcept;

// Number of catalog stars brighter than or equal to limiting_magnitude.
[[nodiscard]] std::size_t star_count_for_limiting_magnitude(
    float limiting_magnitude
) noexcept;

// Unpacks the full catalog into GPU-ready instances (sorted brightest first).
void build_gpu_star_instances(std::vector<GpuStarInstance>& out);

} // namespace vice::runtime
