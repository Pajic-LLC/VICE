#include <vice/render/environment_asset.hpp>
#include <vice/tools/environment_cooker.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>
#include <string>

int main() {
    using namespace vice;

    const std::string manifest =
        "vice-environment 1\n"
        "id 72000000-0000-4000-8000-000000000001\n"
        "image \"textures/environment.ppm\"\n"
        "color_space srgb\n"
        "scope local\n"
        "intensity 1.5\n"
        "rotation_degrees 25\n"
        "irradiance_size 4 2\n"
        "specular_size 8 4\n"
        "specular_mips 4\n"
        "brdf_lut_size 8\n"
        "samples 16\n";
    const auto parsed = tools::environment_cooker::parse_source_manifest(manifest);
    assert(parsed.source.has_value());
    assert(parsed.source->irradiance_width == 4U);
    assert(parsed.source->specular_mip_levels == 4U);
    assert(parsed.source->sample_count == 16U);

    const std::string ppm =
        "P3\n4 2\n255\n"
        "255 80 40  255 180 90  80 140 255  30 50 120\n"
        "20 30 60   60 100 160  180 120 80  255 220 180\n";
    const auto image_bytes = std::as_bytes(std::span<const char>{ppm.data(), ppm.size()});
    const auto cooked = tools::environment_cooker::cook(*parsed.source, image_bytes);
    assert(cooked.success);
    assert(!cooked.bytes.empty());

    const auto decoded = render::decode_environment_asset(cooked.bytes);
    assert(decoded.asset.has_value());
    assert(decoded.asset->irradiance_width == 4U);
    assert(decoded.asset->irradiance_height == 2U);
    assert(decoded.asset->specular_width == 8U);
    assert(decoded.asset->specular_height == 4U);
    assert(decoded.asset->specular_mip_levels == 4U);
    assert(decoded.asset->brdf_lut_size == 8U);
    assert(decoded.asset->scope == render::EnvironmentScope::local_probe);
    assert(decoded.asset->irradiance_rgba16f.size() == 4U * 2U * 8U);
    assert(decoded.asset->specular_rgba16f.size() == (8U * 4U + 4U * 2U + 2U * 1U + 1U) * 8U);
    assert(decoded.asset->brdf_lut_rgba16f.size() == 8U * 8U * 8U);

    auto legacy = cooked.bytes;
    constexpr std::size_t v2_scope_offset = 76U;
    assert(legacy.size() > v2_scope_offset);
    legacy[8] = std::byte{1U};
    legacy[9] = std::byte{0U};
    legacy[10] = std::byte{0U};
    legacy[11] = std::byte{0U};
    legacy.erase(legacy.begin() + static_cast<std::ptrdiff_t>(v2_scope_offset));
    const auto legacy_decoded = render::decode_environment_asset(legacy);
    assert(legacy_decoded.asset.has_value());
    assert(legacy_decoded.asset->version == render::environment_asset_format_version_v1);
    assert(legacy_decoded.asset->scope == render::EnvironmentScope::global);
    assert(legacy_decoded.asset->background_intensity == 0.0F);
    assert(decoded.asset->background_intensity == 0.0F);

    auto global_manifest = manifest;
    global_manifest.replace(global_manifest.find("scope local"), std::string{"scope local"}.size(), "scope global");
    global_manifest += "background_intensity 0.65\n";
    const auto panorama_source = tools::environment_cooker::parse_source_manifest(global_manifest);
    assert(panorama_source.source.has_value());
    const auto panorama = tools::environment_cooker::cook(*panorama_source.source, image_bytes);
    assert(panorama.success);
    const auto panorama_asset = render::decode_environment_asset(panorama.bytes);
    assert(panorama_asset.asset.has_value());
    assert(panorama_asset.asset->version == render::environment_asset_format_version_v3);
    assert(panorama_asset.asset->background_intensity == 0.65F);
    assert(panorama_asset.asset->intensity == decoded.asset->intensity);
    assert(panorama_asset.asset->specular_rgba16f == decoded.asset->specular_rgba16f);
    assert(!tools::environment_cooker::parse_source_manifest(manifest + "background_intensity 1\n").source.has_value());
    assert(!tools::environment_cooker::parse_source_manifest(global_manifest + "background_intensity 1\n").source.has_value());

    // Old versions have no atmospheric override. Explicit zero is a real,
    // lossless override, not a way to accidentally re-enable default haze.
    assert(!legacy_decoded.asset->aerial_density_per_meter);
    assert(decoded.asset->version == render::environment_asset_format_version_v2);
    assert(!decoded.asset->aerial_density_per_meter && !panorama_asset.asset->aerial_density_per_meter);
    auto &parse = tools::environment_cooker::parse_source_manifest;
    for (const std::string invalid : {"aerial_density_per_meter -1", "aerial_density_per_meter nan",
         "aerial_density_per_meter inf", "aerial_density_per_meter 0 1",
         "aerial_density_per_meter 0\naerial_density_per_meter 0.1"}) {
        assert(!parse(global_manifest + invalid + "\n").source);
    }
    assert(!parse(manifest + "aerial_density_per_meter 0\n").source); // local reflection probe
    for (const float density : {0.0F, 0.0009F}) {
        const auto authored = parse(global_manifest + "aerial_density_per_meter " + std::to_string(density) + "\n");
        assert(authored.source && authored.source->aerial_density_per_meter == density);
        const auto result = tools::environment_cooker::cook(*authored.source, image_bytes);
        assert(result.success && result.bytes.size() == panorama.bytes.size() + sizeof(float));
        const auto readback = render::decode_environment_asset(result.bytes);
        assert(readback && readback.asset->version == render::environment_asset_format_version_v4);
        assert(readback.asset->aerial_density_per_meter == density);
        assert(readback.asset->background_intensity == panorama_asset.asset->background_intensity);
        assert(readback.asset->irradiance_rgba16f == panorama_asset.asset->irradiance_rgba16f);
        assert(readback.asset->specular_rgba16f == panorama_asset.asset->specular_rgba16f);
        assert(readback.asset->brdf_lut_rgba16f == panorama_asset.asset->brdf_lut_rgba16f);
        assert(render::encode_environment_asset(*readback.asset).bytes == result.bytes);
        auto broken = *readback.asset;
        broken.scope = render::EnvironmentScope::local_probe;
        assert(!render::encode_environment_asset(broken));
        broken = *readback.asset;
        broken.version = render::environment_asset_format_version_v3;
        assert(!render::encode_environment_asset(broken));
        broken = *readback.asset;
        broken.aerial_density_per_meter.reset();
        assert(!render::encode_environment_asset(broken));
        auto nonfinite = result.bytes;
        constexpr std::size_t density_offset = v2_scope_offset + 1 + sizeof(float);
        for (std::size_t n = density_offset; n < density_offset + sizeof(float); ++n)
            nonfinite[n] = std::byte{0xff};
        assert(!render::decode_environment_asset(nonfinite));
        nonfinite.resize(density_offset + 1);
        assert(!render::decode_environment_asset(nonfinite));
    }

    // A sun-sized HDR source retains its sharp background texel. Its rough
    // reflection spreads that energy over a wider area without overflowing half floats.
    auto hdr_source = *panorama_source.source;
    hdr_source.image_source = "sky.hdr";
    hdr_source.color_space = render::TextureColorSpace::linear;
    hdr_source.specular_width = 64U;
    hdr_source.specular_height = 32U;
    std::string hdr = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 32 +X 64\n";
    const char ambient[] = {char(128), char(128), char(128), char(129)};
    const char sun[] = {char(128), char(128), char(128), char(146)};
    constexpr std::size_t sun_texel = 15U * 64U + 40U;
    for (std::size_t texel = 0U; texel < 64U * 32U; ++texel) {
        hdr.append(texel == sun_texel ? sun : ambient, sizeof(sun));
    }
    const auto hdr_cooked = tools::environment_cooker::cook(
        hdr_source, std::as_bytes(std::span<const char>{hdr.data(), hdr.size()})
    );
    assert(hdr_cooked.success);
    const auto hdr_decoded = render::decode_environment_asset(hdr_cooked.bytes);
    assert(hdr_decoded.asset.has_value());
    const auto& specular = hdr_decoded.asset->specular_rgba16f;
    const auto red_bits = [&](const std::size_t texel) {
        return std::to_integer<unsigned>(specular[texel * 8U]) |
            (std::to_integer<unsigned>(specular[texel * 8U + 1U]) << 8U);
    };
    assert(red_bits(sun_texel) == 0x7bffU); // Maximum finite binary16.
    for (std::size_t texel = 64U * 32U; texel < specular.size() / 8U; ++texel) {
        assert(red_bits(texel) >= 0x3c00U && red_bits(texel) < 0x7400U); // [1, 16384).
    }

    // A direct, scene-linear cook of one bright source: even at 4:1 reduction
    // its flux must survive when its centre misses the destination's sample.
    for (const unsigned factor : {2U, 4U}) {
        auto downsampled_source = hdr_source;
        downsampled_source.specular_width = 64U / factor;
        downsampled_source.specular_height = 32U / factor;
        const auto downsampled = tools::environment_cooker::cook(
            downsampled_source, std::as_bytes(std::span<const char>{hdr.data(), hdr.size()})
        );
        assert(downsampled.success);
        const auto asset = render::decode_environment_asset(downsampled.bytes);
        assert(asset.asset.has_value());
        const auto& pixels = asset.asset->specular_rgba16f;
        const auto row = 15U / factor;
        const auto offset = (row * downsampled_source.specular_width + 40U / factor) * 8U;
        const unsigned half = std::to_integer<unsigned>(pixels[offset]) |
            (std::to_integer<unsigned>(pixels[offset + 1U]) << 8U);
        assert(half > 0x3c00U && half < 0x7bffU);
        const double value = std::ldexp(1.0 + static_cast<double>(half & 1023U) / 1024.0,
                                        static_cast<int>(half >> 10U) - 15);
        const double step = std::numbers::pi / 32.0;
        const double expected = 1.0 + (131072.0 - 1.0) *
            (std::cos(15.0 * step) - std::cos(16.0 * step)) /
            ((std::cos(row * factor * step) - std::cos((row + 1U) * factor * step)) * factor);
        assert(std::abs(value - expected) / expected < 0.001);
    }

    std::string sun_manifest = global_manifest;
    sun_manifest.replace(sun_manifest.find("textures/environment.ppm"),
                         std::string{"textures/environment.ppm"}.size(), "sky.hdr");
    sun_manifest.replace(sun_manifest.find("srgb"), 4U, "linear");
    const auto disk_manifest = sun_manifest + "lighting_sun_disk .6328125 .484375 8\n";
    assert(tools::environment_cooker::parse_source_manifest(disk_manifest).source.has_value());
    assert(!tools::environment_cooker::parse_source_manifest(
        disk_manifest + "lighting_sun_disk .5 .5 3\n").source.has_value());
    assert(!tools::environment_cooker::parse_source_manifest(
        sun_manifest + "lighting_sun_disk 2 .5 3\n").source.has_value());
    assert(!tools::environment_cooker::parse_source_manifest(
        global_manifest + "lighting_sun_disk .5 .5 3\n").source.has_value());

    hdr_source.lighting_sun_disk = tools::environment_cooker::EnvironmentSunDisk{
        .u = 40.5F / 64.0F, .v = 15.5F / 32.0F, .radius_degrees = 8.0F,
    };
    const auto separated = tools::environment_cooker::cook(
        hdr_source, std::as_bytes(std::span<const char>{hdr.data(), hdr.size()})
    );
    assert(separated.success);
    const auto separated_asset = render::decode_environment_asset(separated.bytes);
    assert(separated_asset.asset.has_value());
    constexpr std::size_t background_size = 64U * 32U * 8U;
    const auto& separated_specular = separated_asset.asset->specular_rgba16f;
    assert(std::equal(specular.begin(), specular.begin() + background_size, separated_specular.begin()));
    assert(!std::equal(specular.begin() + background_size, specular.end(),
                       separated_specular.begin() + background_size));

    // A global environment may omit its image and carry only weather.
    const std::string weather_only =
        "vice-environment 1\n"
        "id 72000000-0000-4000-8000-000000000010\n"
        "scope global\n"
        "weather overcast\n";
    const auto weather_only_source = tools::environment_cooker::parse_source_manifest(weather_only);
    assert(weather_only_source.source.has_value());
    assert(weather_only_source.source->image_source.empty());
    assert(weather_only_source.source->weather_preset == std::uint8_t{2U});
    const auto weather_only_cooked = tools::environment_cooker::cook(*weather_only_source.source, {});
    assert(weather_only_cooked.success);
    const auto weather_only_asset = render::decode_environment_asset(weather_only_cooked.bytes);
    assert(weather_only_asset.asset.has_value());
    assert(weather_only_asset.asset->scope == render::EnvironmentScope::global);
    assert(weather_only_asset.asset->weather_preset == std::uint8_t{2U});
    assert(!weather_only_asset.asset->irradiance_rgba16f.empty());
    assert(!weather_only_asset.asset->specular_rgba16f.empty());
    assert(!weather_only_asset.asset->brdf_lut_rgba16f.empty());
    const auto weather_only_again = tools::environment_cooker::cook(*weather_only_source.source, {});
    assert(weather_only_again.success && weather_only_again.bytes == weather_only_cooked.bytes);

    const std::string local_without_image =
        "vice-environment 1\n"
        "id 72000000-0000-4000-8000-000000000011\n"
        "scope local\n";
    assert(!tools::environment_cooker::parse_source_manifest(local_without_image).source.has_value());
    assert(!tools::environment_cooker::parse_source_manifest(
        "vice-environment 1\nid 72000000-0000-4000-8000-000000000012\nimage \"sky.ppm\"\nscope global\n"
    ).source.has_value());

    const auto cooked_again = tools::environment_cooker::cook(*parsed.source, image_bytes);
    assert(cooked_again.success);
    assert(cooked_again.bytes == cooked.bytes);

    auto corrupted = cooked.bytes;
    corrupted.back() ^= std::byte{0x01U};
    assert(!render::decode_environment_asset(corrupted).asset.has_value());

    const std::string invalid =
        "vice-environment 1\n"
        "id 72000000-0000-4000-8000-000000000002\n"
        "image \"textures/environment.ppm\"\n"
        "color_space linear\n"
        "specular_size 4 2\n"
        "specular_mips 8\n";
    assert(!tools::environment_cooker::parse_source_manifest(invalid).source.has_value());

    return 0;
}
