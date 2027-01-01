#include <vice/runtime/star_catalog.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace vice::runtime {
namespace {

#include "star_catalog_data.inc"

constexpr float pi_f = std::numbers::pi_v<float>;
constexpr float two_pi_f = 2.0F * pi_f;
constexpr float half_pi_f = 0.5F * pi_f;

// Approximate CIE 1931 xy chromaticity of a Planckian radiator (Kang et al. 2002).
[[nodiscard]] void planckian_xy(float temp_k, float& out_x, float& out_y) noexcept {
    const float t = std::clamp(temp_k, 1667.0F, 25000.0F);
    const float inv_t = 1000.0F / t;
    const float inv_t2 = inv_t * inv_t;
    const float inv_t3 = inv_t2 * inv_t;
    if (t <= 4000.0F) {
        out_x = -0.2661239F * inv_t3 - 0.2343589F * inv_t2 + 0.8776956F * inv_t + 0.179910F;
    } else {
        out_x = -3.0258469F * inv_t3 + 2.1070379F * inv_t2 + 0.2226347F * inv_t + 0.240390F;
    }
    const float x2 = out_x * out_x;
    const float x3 = x2 * out_x;
    if (t <= 2222.0F) {
        out_y = -1.1063814F * x3 - 1.34811020F * x2 + 2.18555832F * out_x - 0.20219683F;
    } else if (t <= 4000.0F) {
        out_y = -0.9549476F * x3 - 1.37418593F * x2 + 2.09137015F * out_x - 0.16748867F;
    } else {
        out_y = 3.0817580F * x3 - 5.87338670F * x2 + 3.75112997F * out_x - 0.37001483F;
    }
}

[[nodiscard]] float hash_seed(std::size_t index) noexcept {
    std::uint32_t x = static_cast<std::uint32_t>(index) * 747796405U + 2891336453U;
    x = ((x >> ((x >> 28U) + 4U)) ^ x) * 277803737U;
    x = (x >> 22U) ^ x;
    return static_cast<float>(x & 0x00FFFFFFU) / static_cast<float>(0x01000000U);
}

} // namespace

std::span<const PackedStarRecord> bright_star_catalog() noexcept {
    return kBrightStarCatalog;
}

float star_temperature_from_bv(const float bv) noexcept {
    const float c = std::clamp(bv, -0.4F, 2.0F);
    const float term_a = 1.0F / (0.92F * c + 1.7F);
    const float term_b = 1.0F / (0.92F * c + 0.62F);
    return std::clamp(4600.0F * (term_a + term_b), 2000.0F, 30000.0F);
}

math::Vec3 star_linear_rgb_from_bv(const float bv) noexcept {
    const float temp_k = star_temperature_from_bv(bv);
    float x = 0.3127F;
    float y = 0.3290F;
    planckian_xy(temp_k, x, y);
    y = std::max(y, 1.0e-4F);
    const float X = x / y;
    const float Y = 1.0F;
    const float Z = std::max(1.0F - x - y, 0.0F) / y;

    // CIE XYZ -> linear Rec.709 / sRGB.
    float r = std::max( 3.2404542F * X - 1.5371385F * Y - 0.4985314F * Z, 0.0F);
    float g = std::max(-0.9692660F * X + 1.8760108F * Y + 0.0415560F * Z, 0.0F);
    float b = std::max( 0.0556434F * X - 0.2040259F * Y + 1.0572252F * Z, 0.0F);

    // Normalize to unit photopic luminance so Vmag directly scales brightness.
    const float luma = std::max(0.2126F * r + 0.7152F * g + 0.0722F * b, 1.0e-4F);
    return {r / luma, g / luma, b / luma};
}

CatalogStar unpack_catalog_star(const PackedStarRecord& record) noexcept {
    CatalogStar star;
    star.ra_radians = (static_cast<float>(record.ra_norm) / 65536.0F) * two_pi_f;
    star.dec_radians = std::clamp(
        (static_cast<float>(record.dec_norm) / 32767.0F) * half_pi_f,
        -half_pi_f,
        half_pi_f
    );
    const float cos_dec = std::cos(star.dec_radians);
    star.equatorial_direction = {
        cos_dec * std::cos(star.ra_radians),
        cos_dec * std::sin(star.ra_radians),
        std::sin(star.dec_radians),
    };
    star.vmag = static_cast<float>(record.vmag_milli) * 0.001F;
    star.bv = static_cast<float>(record.bv_milli) * 0.001F;
    star.temperature_k = star_temperature_from_bv(star.bv);
    star.linear_rgb = star_linear_rgb_from_bv(star.bv);
    star.relative_flux = std::pow(10.0F, -0.4F * star.vmag);
    return star;
}

math::Vec3 equatorial_to_local_direction(
    const math::Vec3 equatorial,
    const RuntimeCelestialFrame& celestial
) noexcept {
    const float sin_lat = celestial.sin_latitude;
    const float cos_lat = celestial.cos_latitude;
    const float sin_lst = celestial.sin_local_sidereal;
    const float cos_lst = celestial.cos_local_sidereal;

    // Exact transpose of vice_equatorial_star_direction:
    // +X = east, +Y = up, +Z = south (-north).
    const float east = -sin_lst * equatorial.x + cos_lst * equatorial.y;
    const float north =
        -sin_lat * cos_lst * equatorial.x -
        sin_lat * sin_lst * equatorial.y +
        cos_lat * equatorial.z;
    const float up =
        cos_lat * cos_lst * equatorial.x +
        cos_lat * sin_lst * equatorial.y +
        sin_lat * equatorial.z;
    return math::normalize(math::Vec3{east, up, -north});
}

float atmospheric_airmass(const float altitude_radians) noexcept {
    const float alt_deg = std::clamp(altitude_radians * (180.0F / pi_f), 0.0F, 90.0F);
    const float sin_alt = std::sin(std::max(altitude_radians, 0.0F));
    const float denom = sin_alt + 0.50572F * std::pow(alt_deg + 6.07995F, -1.6364F);
    return std::clamp(1.0F / std::max(denom, 1.0e-3F), 1.0F, 38.0F);
}

math::Vec3 atmospheric_star_extinction(const float altitude_radians) noexcept {
    if (altitude_radians <= -0.05F) {
        return {0.0F, 0.0F, 0.0F};
    }
    const float airmass = atmospheric_airmass(std::max(altitude_radians, 0.0F));
    // Wavelength-dependent optical depth per airmass (R, G, B):
    // blue scatters more strongly than red near the horizon.
    const float horizon_fade = std::clamp((altitude_radians + 0.015F) / 0.035F, 0.0F, 1.0F);
    return {
        std::exp(-0.14F * airmass) * horizon_fade,
        std::exp(-0.20F * airmass) * horizon_fade,
        std::exp(-0.31F * airmass) * horizon_fade,
    };
}

float star_limiting_magnitude(
    const float star_visibility,
    const float moon_ambient_intensity,
    const float bortle_class,
    const bool low_quality_tier
) noexcept {
    const float vis = std::clamp(star_visibility, 0.0F, 1.0F);
    if (vis <= 0.001F) {
        return -2.0F;
    }
    // Bortle 1 -> 6.55 mag, Bortle 9 -> ~3.35 mag (roughly 0.4 mag per Bortle step).
    const float bortle = std::clamp(bortle_class, 1.0F, 9.0F);
    float mag_limit = 6.55F - 0.40F * (bortle - 1.0F);

    // Moonlight raises the sky background and washes out faint stars (~1.2-1.8 mag at full moon).
    const float lunar = std::max(moon_ambient_intensity, 0.0F);
    const float lunar_loss = 1.65F * std::clamp(lunar / (lunar + 0.0012F), 0.0F, 1.0F);
    mag_limit -= lunar_loss;

    // Twilight / daylight washout.
    mag_limit -= 6.5F * (1.0F - vis);

    if (low_quality_tier) {
        mag_limit = std::min(mag_limit, 4.50F);
    }
    return std::clamp(mag_limit, -2.0F, 6.55F);
}

std::size_t star_count_for_limiting_magnitude(const float limiting_magnitude) noexcept {
    if (limiting_magnitude < -2.0F) {
        return 0U;
    }
    const auto limit_milli = static_cast<std::int16_t>(
        std::clamp(std::floor(limiting_magnitude * 1000.0F), -30000.0F, 30000.0F)
    );
    const auto it = std::upper_bound(
        kBrightStarCatalog.begin(),
        kBrightStarCatalog.end(),
        limit_milli,
        [](const std::int16_t value, const PackedStarRecord& record) {
            return value < record.vmag_milli;
        }
    );
    return static_cast<std::size_t>(it - kBrightStarCatalog.begin());
}

void build_gpu_star_instances(std::vector<GpuStarInstance>& out) {
    out.clear();
    out.reserve(kBrightStarCatalog.size());
    for (std::size_t i = 0; i < kBrightStarCatalog.size(); ++i) {
        const CatalogStar star = unpack_catalog_star(kBrightStarCatalog[i]);
        out.push_back(GpuStarInstance{
            .dir_x = star.equatorial_direction.x,
            .dir_y = star.equatorial_direction.y,
            .dir_z = star.equatorial_direction.z,
            .vmag = star.vmag,
            .color_r = star.linear_rgb.x,
            .color_g = star.linear_rgb.y,
            .color_b = star.linear_rgb.z,
            .phase_seed = hash_seed(i) * two_pi_f,
        });
    }
}

} // namespace vice::runtime
