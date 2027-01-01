#include "procedural_sky_ibl.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace vice::runtime::detail {
namespace {

constexpr float pi = 3.14159265358979323846F;

struct Vec3 {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
};

struct FloatImage {
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    std::vector<Vec3> pixels;
};

[[nodiscard]] Vec3 operator+(const Vec3 left, const Vec3 right) noexcept {
    return {left.x + right.x, left.y + right.y, left.z + right.z};
}

[[nodiscard]] Vec3 operator-(const Vec3 left, const Vec3 right) noexcept {
    return {left.x - right.x, left.y - right.y, left.z - right.z};
}

[[nodiscard]] Vec3 operator*(const Vec3 value, const float scalar) noexcept {
    return {value.x * scalar, value.y * scalar, value.z * scalar};
}

Vec3& operator+=(Vec3& left, const Vec3 right) noexcept {
    left = left + right;
    return left;
}

[[nodiscard]] float dot(const Vec3 left, const Vec3 right) noexcept {
    return left.x * right.x + left.y * right.y + left.z * right.z;
}

[[nodiscard]] Vec3 cross(const Vec3 left, const Vec3 right) noexcept {
    return {
        left.y * right.z - left.z * right.y,
        left.z * right.x - left.x * right.z,
        left.x * right.y - left.y * right.x,
    };
}

[[nodiscard]] Vec3 normalize(const Vec3 value) noexcept {
    const float length_squared = dot(value, value);
    if (!std::isfinite(length_squared) || length_squared <= 1.0e-12F) return {0.0F, 1.0F, 0.0F};
    const float inverse = 1.0F / std::sqrt(length_squared);
    return value * inverse;
}

[[nodiscard]] std::uint32_t mip_extent(std::uint32_t extent, std::uint32_t level) noexcept {
    while (level-- > 0U && extent > 1U) extent /= 2U;
    return extent == 0U ? 1U : extent;
}

[[nodiscard]] Vec3 direction_from_uv(const float u, const float v) noexcept {
    const float phi = (u * 2.0F - 1.0F) * pi;
    const float theta = std::clamp(v, 0.0F, 1.0F) * pi;
    const float sin_theta = std::sin(theta);
    return normalize({
        sin_theta * std::cos(phi),
        std::cos(theta),
        sin_theta * std::sin(phi),
    });
}

[[nodiscard]] std::array<float, 2U> environment_uv(const Vec3 direction) noexcept {
    const Vec3 n = normalize(direction);
    const float longitude = std::atan2(n.z, n.x) / (2.0F * pi) + 0.5F;
    return {longitude - std::floor(longitude), std::acos(std::clamp(n.y, -1.0F, 1.0F)) / pi};
}

[[nodiscard]] Vec3 sample_environment_uv(const FloatImage& image, const float u, const float v) noexcept {
    const float x = u * static_cast<float>(image.width) - 0.5F;
    const float y = v * static_cast<float>(image.height) - 0.5F;
    const int x0_raw = static_cast<int>(std::floor(x));
    const int y0_raw = static_cast<int>(std::floor(y));
    const float tx = x - std::floor(x);
    const float ty = y - std::floor(y);
    const auto wrap_x = [&](const int value) {
        const int width = static_cast<int>(image.width);
        const int wrapped = value % width;
        return wrapped < 0 ? wrapped + width : wrapped;
    };
    const auto clamp_y = [&](const int value) {
        return std::clamp(value, 0, static_cast<int>(image.height) - 1);
    };
    const auto pixel = [&](const int px, const int py) -> Vec3 {
        return image.pixels[
            static_cast<std::size_t>(clamp_y(py)) * image.width +
            static_cast<std::size_t>(wrap_x(px))
        ];
    };
    const Vec3 top = pixel(x0_raw, y0_raw) * (1.0F - tx) + pixel(x0_raw + 1, y0_raw) * tx;
    const Vec3 bottom = pixel(x0_raw, y0_raw + 1) * (1.0F - tx) +
        pixel(x0_raw + 1, y0_raw + 1) * tx;
    return top * (1.0F - ty) + bottom * ty;
}

[[nodiscard]] Vec3 sample_environment(const FloatImage& image, const Vec3 direction) noexcept {
    const auto [u, v] = environment_uv(direction);
    return sample_environment_uv(image, u, v);
}

[[nodiscard]] FloatImage resample_environment_area(
    const FloatImage& source,
    const std::uint32_t width,
    const std::uint32_t height
) {
    FloatImage next{.width = width, .height = height, .pixels = {}};
    next.pixels.reserve(static_cast<std::size_t>(next.width) * next.height);
    const auto width_ratio = static_cast<float>(source.width) / static_cast<float>(next.width);
    const auto height_ratio = static_cast<float>(source.height) / static_cast<float>(next.height);
    const auto row_angle = pi / static_cast<float>(source.height);
    for (std::uint32_t y = 0U; y < next.height; ++y) {
        const float top = static_cast<float>(y) * height_ratio;
        const float bottom = std::min(static_cast<float>(y + 1U) * height_ratio,
                                      static_cast<float>(source.height));
        for (std::uint32_t x = 0U; x < next.width; ++x) {
            const float left = static_cast<float>(x) * width_ratio;
            const float right = std::min(static_cast<float>(x + 1U) * width_ratio,
                                         static_cast<float>(source.width));
            Vec3 sum{};
            float weight = 0.0F;
            for (auto sy = static_cast<std::uint32_t>(top); static_cast<float>(sy) < bottom; ++sy) {
                const float row_top = std::max(top, static_cast<float>(sy));
                const float row_bottom = std::min(bottom, static_cast<float>(sy + 1U));
                const float row_weight = 2.0F * std::sin((row_top + row_bottom) * row_angle * 0.5F) *
                    std::sin((row_bottom - row_top) * row_angle * 0.5F);
                for (auto sx = static_cast<std::uint32_t>(left); static_cast<float>(sx) < right; ++sx) {
                    const float column_width = std::min(right, static_cast<float>(sx + 1U)) -
                                               std::max(left, static_cast<float>(sx));
                    const float coverage = row_weight * column_width;
                    sum += source.pixels[static_cast<std::size_t>(sy) * source.width + sx] * coverage;
                    weight += coverage;
                }
            }
            next.pixels.push_back(weight > 0.0F ? sum * (1.0F / weight) : Vec3{});
        }
    }
    return next;
}

[[nodiscard]] std::vector<FloatImage> build_environment_mips(const FloatImage& source) {
    std::vector<FloatImage> mips;
    const FloatImage* previous = &source;
    while (previous->width > 1U || previous->height > 1U) {
        auto next = resample_environment_area(
            *previous, std::max(1U, previous->width / 2U), std::max(1U, previous->height / 2U)
        );
        mips.push_back(std::move(next));
        previous = &mips.back();
    }
    return mips;
}

[[nodiscard]] float radical_inverse_vdc(std::uint32_t bits) noexcept {
    bits = (bits << 16U) | (bits >> 16U);
    bits = ((bits & 0x55555555U) << 1U) | ((bits & 0xAAAAAAAAU) >> 1U);
    bits = ((bits & 0x33333333U) << 2U) | ((bits & 0xCCCCCCCCU) >> 2U);
    bits = ((bits & 0x0F0F0F0FU) << 4U) | ((bits & 0xF0F0F0F0U) >> 4U);
    bits = ((bits & 0x00FF00FFU) << 8U) | ((bits & 0xFF00FF00U) >> 8U);
    return static_cast<float>(bits) * 2.3283064365386963e-10F;
}

[[nodiscard]] std::array<float, 2U> hammersley(
    const std::uint32_t index,
    const std::uint32_t count
) noexcept {
    return {
        static_cast<float>(index) / static_cast<float>(count),
        radical_inverse_vdc(index),
    };
}

struct Basis {
    Vec3 tangent{};
    Vec3 normal{};
    Vec3 bitangent{};
};

[[nodiscard]] Basis basis_from_normal(const Vec3 normal) noexcept {
    const Vec3 n = normalize(normal);
    const Vec3 reference = std::abs(n.y) < 0.999F ? Vec3{0.0F, 1.0F, 0.0F} : Vec3{1.0F, 0.0F, 0.0F};
    const Vec3 tangent = normalize(cross(reference, n));
    return {tangent, n, cross(n, tangent)};
}

[[nodiscard]] Vec3 from_basis(const Basis& basis, const Vec3 local) noexcept {
    return normalize(
        basis.tangent * local.x + basis.normal * local.y + basis.bitangent * local.z
    );
}

[[nodiscard]] Vec3 cosine_hemisphere(
    const std::array<float, 2U> xi,
    const Vec3 normal
) noexcept {
    const float radius = std::sqrt(xi[0]);
    const float phi = 2.0F * pi * xi[1];
    return from_basis(basis_from_normal(normal), {
        radius * std::cos(phi),
        std::sqrt(std::max(0.0F, 1.0F - xi[0])),
        radius * std::sin(phi),
    });
}

[[nodiscard]] Vec3 importance_sample_ggx(
    const std::array<float, 2U> xi,
    const float roughness,
    const Vec3 normal
) noexcept {
    const float alpha = std::max(0.001F, roughness * roughness);
    const float alpha_squared = alpha * alpha;
    const float phi = 2.0F * pi * xi[0];
    const float cosine = std::sqrt(
        std::max(0.0F, (1.0F - xi[1]) / (1.0F + (alpha_squared - 1.0F) * xi[1]))
    );
    const float sine = std::sqrt(std::max(0.0F, 1.0F - cosine * cosine));
    return from_basis(
        basis_from_normal(normal),
        {sine * std::cos(phi), cosine, sine * std::sin(phi)}
    );
}

[[nodiscard]] float visibility_smith_ggx(
    const float ndotv,
    const float ndotl,
    const float alpha
) noexcept {
    const float alpha_squared = alpha * alpha;
    const float view_term = ndotl * std::sqrt(std::lerp(ndotv * ndotv, 1.0F, alpha_squared));
    const float light_term = ndotv * std::sqrt(std::lerp(ndotl * ndotl, 1.0F, alpha_squared));
    return 0.5F / std::max(view_term + light_term, 1.0e-5F);
}

[[nodiscard]] std::uint16_t float_to_half(const float input) noexcept {
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(input);
    const std::uint32_t sign = (bits >> 16U) & 0x8000U;
    const std::uint32_t exponent_bits = (bits >> 23U) & 0xFFU;
    const std::uint32_t mantissa = bits & 0x7FFFFFU;
    if (exponent_bits == 0xFFU) {
        return static_cast<std::uint16_t>(sign | (mantissa == 0U ? 0x7C00U : 0x7E00U));
    }
    int exponent = static_cast<int>(exponent_bits) - 127 + 15;
    if (exponent >= 31) return static_cast<std::uint16_t>(sign | 0x7C00U);
    if (exponent <= 0) {
        if (exponent < -10) return static_cast<std::uint16_t>(sign);
        std::uint32_t value = mantissa | 0x800000U;
        const std::uint32_t shift = static_cast<std::uint32_t>(14 - exponent);
        const std::uint32_t rounding = (1U << (shift - 1U));
        value = (value + rounding - 1U + ((value >> shift) & 1U)) >> shift;
        return static_cast<std::uint16_t>(sign | value);
    }
    std::uint32_t rounded = mantissa + 0xFFFU + ((mantissa >> 13U) & 1U);
    if ((rounded & 0x800000U) != 0U) {
        rounded = 0U;
        ++exponent;
        if (exponent >= 31) return static_cast<std::uint16_t>(sign | 0x7C00U);
    }
    return static_cast<std::uint16_t>(
        sign | (static_cast<std::uint32_t>(exponent) << 10U) | (rounded >> 13U)
    );
}

void append_half(std::vector<std::byte>& bytes, const float value) {
    const std::uint16_t half = float_to_half(std::min(value, 65'504.0F));
    bytes.push_back(static_cast<std::byte>(half & 0xFFU));
    bytes.push_back(static_cast<std::byte>((half >> 8U) & 0xFFU));
}

void append_rgba16f(
    std::vector<std::byte>& bytes,
    const float red,
    const float green,
    const float blue,
    const float alpha
) {
    append_half(bytes, red);
    append_half(bytes, green);
    append_half(bytes, blue);
    append_half(bytes, alpha);
}

[[nodiscard]] FloatImage build_lighting_panorama(
    const RuntimeAtmosphereFrame& atmosphere,
    const std::uint32_t width,
    const std::uint32_t height
) {
    FloatImage image{.width = width, .height = height, .pixels = {}};
    image.pixels.resize(static_cast<std::size_t>(width) * height);
    for (std::uint32_t y = 0U; y < height; ++y) {
        for (std::uint32_t x = 0U; x < width; ++x) {
            const Vec3 direction = direction_from_uv(
                (static_cast<float>(x) + 0.5F) / static_cast<float>(width),
                (static_cast<float>(y) + 0.5F) / static_cast<float>(height)
            );
            const math::Vec3 radiance = evaluate_runtime_sky_lighting_radiance(
                {direction.x, direction.y, direction.z}, atmosphere
            );
            image.pixels[static_cast<std::size_t>(y) * width + x] = {
                radiance.x, radiance.y, radiance.z
            };
        }
    }
    return image;
}

[[nodiscard]] std::vector<std::byte> build_irradiance(
    const FloatImage& source,
    const ProceduralSkyIblDesc& desc
) {
    std::vector<std::byte> result;
    result.reserve(static_cast<std::size_t>(desc.irradiance_width) * desc.irradiance_height * 8U);
    for (std::uint32_t y = 0U; y < desc.irradiance_height; ++y) {
        for (std::uint32_t x = 0U; x < desc.irradiance_width; ++x) {
            const Vec3 normal = direction_from_uv(
                (static_cast<float>(x) + 0.5F) / static_cast<float>(desc.irradiance_width),
                (static_cast<float>(y) + 0.5F) / static_cast<float>(desc.irradiance_height)
            );
            Vec3 accumulated{};
            for (std::uint32_t sample = 0U; sample < desc.sample_count; ++sample) {
                accumulated += sample_environment(
                    source, cosine_hemisphere(hammersley(sample, desc.sample_count), normal)
                );
            }
            const Vec3 irradiance = accumulated * (pi / static_cast<float>(desc.sample_count));
            append_rgba16f(result, irradiance.x, irradiance.y, irradiance.z, 1.0F);
        }
    }
    return result;
}

[[nodiscard]] std::vector<std::byte> build_specular(
    const FloatImage& source,
    const ProceduralSkyIblDesc& desc
) {
    std::vector<std::byte> result;
    const auto source_mips = desc.specular_mip_levels > 1U
        ? build_environment_mips(source) : std::vector<FloatImage>{};
    const float equatorial_texel_solid_angle =
        (2.0F * pi * pi) / (static_cast<float>(source.width) * static_cast<float>(source.height));
    for (std::uint32_t mip = 0U; mip < desc.specular_mip_levels; ++mip) {
        const std::uint32_t width = mip_extent(desc.specular_width, mip);
        const std::uint32_t height = mip_extent(desc.specular_height, mip);
        const float roughness = desc.specular_mip_levels > 1U
            ? static_cast<float>(mip) / static_cast<float>(desc.specular_mip_levels - 1U)
            : 0.0F;
        const float alpha = std::max(0.001F, roughness * roughness);
        const float alpha_squared = alpha * alpha;
        for (std::uint32_t y = 0U; y < height; ++y) {
            for (std::uint32_t x = 0U; x < width; ++x) {
                const Vec3 normal = direction_from_uv(
                    (static_cast<float>(x) + 0.5F) / static_cast<float>(width),
                    (static_cast<float>(y) + 0.5F) / static_cast<float>(height)
                );
                if (roughness <= 0.0001F) {
                    const Vec3 radiance = sample_environment(source, normal);
                    append_rgba16f(result, radiance.x, radiance.y, radiance.z, 1.0F);
                    continue;
                }
                const Vec3 view = normal;
                Vec3 accumulated{};
                float weight = 0.0F;
                for (std::uint32_t sample = 0U; sample < desc.sample_count; ++sample) {
                    const Vec3 half_vector = importance_sample_ggx(
                        hammersley(sample, desc.sample_count), roughness, normal
                    );
                    const float ndoth = std::max(dot(view, half_vector), 0.0F);
                    const Vec3 light = normalize(half_vector * (2.0F * ndoth) - view);
                    const float ndotl = std::max(dot(normal, light), 0.0F);
                    if (ndotl <= 0.0F) continue;
                    const float denominator =
                        std::max(0.0F, 1.0F - ndoth * ndoth) + ndoth * ndoth * alpha_squared;
                    const float sample_solid_angle = (4.0F * pi * denominator * denominator) /
                        (alpha_squared * static_cast<float>(desc.sample_count));
                    const float latitude_scale = std::max(
                        std::sqrt(std::max(0.0F, 1.0F - light.y * light.y)),
                        1.0F / static_cast<float>(source.height)
                    );
                    const float lod = std::clamp(
                        0.5F * std::log2(sample_solid_angle / (equatorial_texel_solid_angle * latitude_scale)),
                        0.0F, static_cast<float>(source_mips.size())
                    );
                    const auto low = static_cast<std::size_t>(lod);
                    const auto high = std::min(low + 1U, source_mips.size());
                    const float blend = lod - static_cast<float>(low);
                    const auto [u, v] = environment_uv(light);
                    const auto& low_image = low == 0U ? source : source_mips[low - 1U];
                    const auto& high_image = high == 0U ? source : source_mips[high - 1U];
                    const Vec3 filtered = sample_environment_uv(low_image, u, v) * (1.0F - blend) +
                                          sample_environment_uv(high_image, u, v) * blend;
                    accumulated += filtered * ndotl;
                    weight += ndotl;
                }
                const Vec3 radiance = weight > 0.0F ? accumulated * (1.0F / weight) : Vec3{};
                append_rgba16f(result, radiance.x, radiance.y, radiance.z, 1.0F);
            }
        }
    }
    return result;
}

[[nodiscard]] std::array<float, 2U> integrate_brdf(
    const float ndotv,
    const float roughness,
    const std::uint32_t sample_count
) noexcept {
    const Vec3 normal{0.0F, 0.0F, 1.0F};
    const Vec3 view{
        std::sqrt(std::max(0.0F, 1.0F - ndotv * ndotv)),
        0.0F,
        ndotv,
    };
    float a = 0.0F;
    float b = 0.0F;
    for (std::uint32_t sample = 0U; sample < sample_count; ++sample) {
        const Vec3 half_vector = importance_sample_ggx(
            hammersley(sample, sample_count), roughness, normal
        );
        const Vec3 light = normalize(half_vector * (2.0F * dot(view, half_vector)) - view);
        const float ndotl = std::max(light.z, 0.0F);
        const float ndoth = std::max(half_vector.z, 0.0F);
        const float vdoth = std::max(dot(view, half_vector), 0.0F);
        if (ndotl <= 0.0F || ndoth <= 0.0F || ndotv <= 0.0F) continue;
        const float visibility = 4.0F * ndotl * visibility_smith_ggx(ndotv, ndotl, roughness * roughness) *
            vdoth / std::max(ndoth, 1.0e-5F);
        const float fresnel = std::pow(1.0F - vdoth, 5.0F);
        a += (1.0F - fresnel) * visibility;
        b += fresnel * visibility;
    }
    const float inverse = 1.0F / static_cast<float>(sample_count);
    return {a * inverse, b * inverse};
}

[[nodiscard]] std::vector<std::byte> build_brdf_lut(const ProceduralSkyIblDesc& desc) {
    std::vector<std::byte> result;
    result.reserve(static_cast<std::size_t>(desc.brdf_lut_size) * desc.brdf_lut_size * 8U);
    for (std::uint32_t y = 0U; y < desc.brdf_lut_size; ++y) {
        const float roughness = (static_cast<float>(y) + 0.5F) /
            static_cast<float>(desc.brdf_lut_size);
        for (std::uint32_t x = 0U; x < desc.brdf_lut_size; ++x) {
            const float ndotv = (static_cast<float>(x) + 0.5F) /
                static_cast<float>(desc.brdf_lut_size);
            const auto integrated = integrate_brdf(ndotv, roughness, desc.sample_count);
            append_rgba16f(result, integrated[0], integrated[1], 0.0F, 1.0F);
        }
    }
    return result;
}

[[nodiscard]] std::uint64_t mix_fingerprint(std::uint64_t hash, const float value) noexcept {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    hash ^= bits + 0x9e3779b97f4a7c15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

} // namespace

std::uint64_t procedural_sky_ibl_fingerprint(const RuntimeAtmosphereFrame& atmosphere) noexcept {
    std::uint64_t hash = 14'695'981'039'346'656'037ULL;
    // The visible solar disc tracks every simulation frame. The expensive
    // diffuse/specular environment bake only refreshes after the sun moves by
    // roughly one degree, rather than rebuilding CPU/GPU IBL every frame.
    const auto quantize_solar_direction = [](const float value) {
        return std::round(value * 64.0F) / 64.0F;
    };
    hash = mix_fingerprint(hash, quantize_solar_direction(atmosphere.sun_direction.x));
    hash = mix_fingerprint(hash, quantize_solar_direction(atmosphere.sun_direction.y));
    hash = mix_fingerprint(hash, quantize_solar_direction(atmosphere.sun_direction.z));
    hash = mix_fingerprint(hash, atmosphere.sun_color.x);
    hash = mix_fingerprint(hash, atmosphere.sun_color.y);
    hash = mix_fingerprint(hash, atmosphere.sun_color.z);
    hash = mix_fingerprint(hash, atmosphere.sun_intensity);
    hash = mix_fingerprint(hash, quantize_solar_direction(atmosphere.moon_direction.x));
    hash = mix_fingerprint(hash, quantize_solar_direction(atmosphere.moon_direction.y));
    hash = mix_fingerprint(hash, quantize_solar_direction(atmosphere.moon_direction.z));
    hash = mix_fingerprint(hash, atmosphere.moon_color.x);
    hash = mix_fingerprint(hash, atmosphere.moon_color.y);
    hash = mix_fingerprint(hash, atmosphere.moon_color.z);
    hash = mix_fingerprint(hash, std::round(atmosphere.moon_direct_intensity * 256.0F) / 256.0F);
    hash = mix_fingerprint(hash, std::round(atmosphere.moon_ambient_intensity * 256.0F) / 256.0F);
    hash = mix_fingerprint(hash,
        std::round(atmosphere.artificial_skyglow_zenith_nits * 32.0F) / 32.0F);
    hash = mix_fingerprint(hash,
        std::round(atmosphere.artificial_ground_illuminance_lux));
    hash = mix_fingerprint(hash,
        std::round(atmosphere.artificial_skyglow_color.x * 16.0F) / 16.0F);
    hash = mix_fingerprint(hash,
        std::round(atmosphere.artificial_skyglow_color.y * 16.0F) / 16.0F);
    hash = mix_fingerprint(hash,
        std::round(atmosphere.artificial_skyglow_color.z * 16.0F) / 16.0F);
    hash = mix_fingerprint(hash, atmosphere.settings.rayleigh_strength);
    hash = mix_fingerprint(hash, atmosphere.settings.mie_strength);
    hash = mix_fingerprint(hash, atmosphere.settings.mie_anisotropy);
    hash = mix_fingerprint(hash, atmosphere.settings.sun_angular_radius);
    hash = mix_fingerprint(hash, atmosphere.settings.horizon_falloff);
    hash = mix_fingerprint(hash, atmosphere.settings.ground_albedo.x);
    hash = mix_fingerprint(hash, atmosphere.settings.ground_albedo.y);
    hash = mix_fingerprint(hash, atmosphere.settings.ground_albedo.z);
    return hash == 0U ? 1U : hash;
}

ProceduralSkyIblMaps build_procedural_sky_ibl(
    const RuntimeAtmosphereFrame& atmosphere,
    const ProceduralSkyIblDesc& desc
) {
    ProceduralSkyIblMaps maps;
    maps.desc = desc;
    const FloatImage panorama = build_lighting_panorama(
        atmosphere, desc.panorama_width, desc.panorama_height
    );
    maps.irradiance_rgba16f = build_irradiance(panorama, desc);
    maps.specular_rgba16f = build_specular(panorama, desc);
    maps.brdf_lut_rgba16f = build_brdf_lut(desc);
    return maps;
}

} // namespace vice::runtime::detail
