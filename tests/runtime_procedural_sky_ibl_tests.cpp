#include "../engine/runtime/src/environment_pipeline.hpp"
#include "../engine/runtime/src/procedural_sky_ibl.hpp"

#include <vice/render/rhi.hpp>
#include <vice/runtime/scene.hpp>

#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <span>
#include <string>

#define CHECK(c) do { if (!(c)) { std::cerr << "Failed line " << __LINE__ << ": " #c << '\n'; return __LINE__; } } while (false)

namespace {

float half_to_float(const std::uint16_t half) {
    const std::uint32_t sign = static_cast<std::uint32_t>(half & 0x8000U) << 16U;
    std::uint32_t exponent = (half >> 10U) & 0x1FU;
    std::uint32_t mantissa = half & 0x3FFU;
    std::uint32_t bits = 0;
    if (exponent == 0U) {
        if (mantissa == 0U) {
            bits = sign;
        } else {
            exponent = 127U - 15U + 1U;
            while ((mantissa & 0x400U) == 0U) {
                mantissa <<= 1U;
                --exponent;
            }
            mantissa &= 0x3FFU;
            bits = sign | (exponent << 23U) | (mantissa << 13U);
        }
    } else if (exponent == 31U) {
        bits = sign | 0x7F800000U | (mantissa << 13U);
    } else {
        bits = sign | ((exponent + 127U - 15U) << 23U) | (mantissa << 13U);
    }
    return std::bit_cast<float>(bits);
}

float sample_red(const std::span<const std::byte> bytes, const std::size_t index) {
    const auto* halfs = reinterpret_cast<const std::uint16_t*>(bytes.data());
    return half_to_float(halfs[index * 4U]);
}

} // namespace

int main() {
    using namespace vice;
    const auto atmosphere = runtime::runtime_atmosphere_frame({});
    const auto maps = runtime::detail::build_procedural_sky_ibl(atmosphere);
    CHECK(maps.irradiance_rgba16f.size() == 32U * 16U * 8U);
    CHECK(maps.brdf_lut_rgba16f.size() == 64U * 64U * 8U);
    CHECK(!maps.specular_rgba16f.empty());

    const float sky_irradiance = sample_red(maps.irradiance_rgba16f, 8U);
    const float ground_irradiance = sample_red(maps.irradiance_rgba16f, 32U * 15U + 8U);
    CHECK(std::isfinite(sky_irradiance) && sky_irradiance > 0.05F);
    CHECK(std::isfinite(ground_irradiance) && ground_irradiance >= 0.0F);
    CHECK(sky_irradiance > ground_irradiance);

    const auto toward_sun = runtime::evaluate_runtime_sky_radiance(atmosphere.sun_direction, atmosphere);
    const auto lighting = runtime::evaluate_runtime_sky_lighting_radiance(atmosphere.sun_direction, atmosphere);
    CHECK(toward_sun.x > lighting.x);
    CHECK(lighting.x >= 0.0F && lighting.y >= 0.0F && lighting.z >= 0.0F);
    auto tiny_solar_change = atmosphere;
    tiny_solar_change.sun_direction.x += 0.0001F;
    CHECK(runtime::detail::procedural_sky_ibl_fingerprint(tiny_solar_change) ==
          runtime::detail::procedural_sky_ibl_fingerprint(atmosphere));
    auto large_solar_change = atmosphere;
    large_solar_change.sun_direction = {0.0F, 1.0F, 0.0F};
    CHECK(runtime::detail::procedural_sky_ibl_fingerprint(large_solar_change) !=
          runtime::detail::procedural_sky_ibl_fingerprint(atmosphere));

    auto night_base = atmosphere;
    night_base.sun_intensity = 0.0F;
    night_base.moon_ambient_intensity = 0.0F;
    auto city_lit = night_base;
    city_lit.artificial_skyglow_zenith_nits = 0.08F;
    city_lit.artificial_skyglow_color = {1.0F, 0.72F, 0.48F};
    city_lit.artificial_ground_illuminance_lux = 1.5F;
    CHECK(runtime::detail::procedural_sky_ibl_fingerprint(city_lit) !=
          runtime::detail::procedural_sky_ibl_fingerprint(night_base));
    const auto baseline_horizon = runtime::evaluate_runtime_sky_lighting_radiance(
        {1.0F, 0.0F, 0.0F}, night_base
    );
    const auto city_horizon = runtime::evaluate_runtime_sky_lighting_radiance(
        {1.0F, 0.0F, 0.0F}, city_lit
    );
    CHECK(city_horizon.x > baseline_horizon.x);
    const auto baseline_ground = runtime::evaluate_runtime_sky_lighting_radiance(
        {0.0F, -1.0F, 0.0F}, night_base
    );
    const auto city_ground = runtime::evaluate_runtime_sky_lighting_radiance(
        {0.0F, -1.0F, 0.0F}, city_lit
    );
    CHECK(city_ground.x > baseline_ground.x);

    const auto& atmosphere_settings = atmosphere.settings;
    CHECK(std::abs(runtime::runtime_atmosphere_density_scale(0.0F, atmosphere_settings) - 1.0F) < 1e-6F);
    CHECK(std::abs(runtime::runtime_atmosphere_density_scale(
        atmosphere_settings.rayleigh_scale_height_m, atmosphere_settings
    ) - std::exp(-1.0F)) < 1e-5F);
    CHECK(runtime::runtime_atmosphere_density_scale(100'000.0F, atmosphere_settings) < 1e-5F);
    CHECK(std::abs(runtime::runtime_atmosphere_horizon_dip(0.0F, atmosphere_settings)) < 1e-6F);
    const float space_horizon_dip = runtime::runtime_atmosphere_horizon_dip(100'000.0F, atmosphere_settings);
    CHECK(space_horizon_dip > 0.16F && space_horizon_dip < 0.19F);
    auto smaller_planet = atmosphere_settings;
    smaller_planet.planetary_radius_m = 3'000'000.0F;
    CHECK(runtime::runtime_atmosphere_horizon_dip(100'000.0F, smaller_planet) > space_horizon_dip);
    auto thicker_atmosphere = atmosphere_settings;
    thicker_atmosphere.rayleigh_scale_height_m = 10'000.0F;
    CHECK(std::abs(runtime::runtime_atmosphere_density_scale(
        10'000.0F, thicker_atmosphere
    ) - std::exp(-1.0F)) < 1e-5F);

    const auto sea_level_sky = runtime::evaluate_runtime_sky_radiance({0.0F, 1.0F, 0.0F}, atmosphere);
    const auto high_altitude_sky = runtime::evaluate_runtime_sky_radiance(
        {0.0F, 1.0F, 0.0F}, atmosphere, 100'000.0F
    );
    CHECK(high_altitude_sky.x < sea_level_sky.x * 0.001F);
    const auto high_altitude_sun = runtime::evaluate_runtime_sky_radiance(
        atmosphere.sun_direction, atmosphere, 100'000.0F
    );
    CHECK(high_altitude_sun.x > 0.0F);

    auto device = render::Device::create();
    CHECK(device);
    const auto root = std::filesystem::temp_directory_path() / "vice-procedural-sky-ibl-empty";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    CHECK(std::filesystem::create_directory(root, error) && !error);
    runtime::detail::RuntimeEnvironment environment;
    std::string diagnostics;
    CHECK(environment.initialize(*device, root, &diagnostics));
    const auto binding = environment.binding();
    CHECK(binding.available);
    CHECK(!binding.authored);
    CHECK(binding.irradiance != nullptr);
    CHECK(binding.specular != nullptr);
    CHECK(binding.brdf_lut != nullptr);
    CHECK(binding.sampler != nullptr);
    CHECK(binding.intensity == 1.0F);
    CHECK(binding.background_intensity == 0.0F);
    runtime::RuntimeAtmosphereFrame moved = atmosphere;
    moved.sun_direction = {0.0F, 1.0F, 0.0F};
    CHECK(environment.sync_procedural_sky(moved, &diagnostics));
    std::filesystem::remove_all(root, error);
    std::cout << "procedural sky irradiance=" << sky_irradiance << " ground=" << ground_irradiance << '\n';
    return 0;
}
