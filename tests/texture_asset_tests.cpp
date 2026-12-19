#include <vice/render/texture_asset.hpp>
#include <vice/render/texture_startup_memory_ledger.hpp>
#include <vice/tools/texture_cooker.hpp>
#include <vice/world/persistent_id.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::uint64_t fnv_offset_basis = 14'695'981'039'346'656'037ULL;
constexpr std::uint64_t fnv_prime = 1'099'511'628'211ULL;
constexpr std::size_t content_fingerprint_offset = 36U;
constexpr std::size_t v2_fingerprint_tail_offset = 44U;
constexpr std::size_t v2_header_size = 61U;
constexpr std::size_t mip_descriptor_size = 32U;

[[nodiscard]] std::vector<std::byte> bytes(const std::string_view text) {
    const auto data = std::as_bytes(std::span{text.data(), text.size()});
    return {data.begin(), data.end()};
}

[[nodiscard]] std::uint64_t fingerprint(const std::span<const std::byte> data) noexcept {
    std::uint64_t hash = fnv_offset_basis;
    for (const auto value : data) {
        hash ^= std::to_integer<std::uint8_t>(value);
        hash *= fnv_prime;
    }
    return hash;
}

void overwrite_u32(
    std::vector<std::byte>& data,
    const std::size_t offset,
    const std::uint32_t value
) {
    assert(offset + sizeof(value) <= data.size());
    for (std::size_t index = 0U; index < sizeof(value); ++index) {
        data[offset + index] = static_cast<std::byte>((value >> (index * 8U)) & 0xFFU);
    }
}

void overwrite_u64(
    std::vector<std::byte>& data,
    const std::size_t offset,
    const std::uint64_t value
) {
    assert(offset + sizeof(value) <= data.size());
    for (std::size_t index = 0U; index < sizeof(value); ++index) {
        data[offset + index] = static_cast<std::byte>((value >> (index * 8U)) & 0xFFU);
    }
}

[[nodiscard]] std::vector<std::byte> make_p6(
    const std::uint32_t width,
    const std::uint32_t height
) {
    const std::string header = "P6\n" + std::to_string(width) + " " +
        std::to_string(height) + "\n255\n";
    auto output = bytes(header);
    output.reserve(output.size() + static_cast<std::size_t>(width) * height * 3U);
    for (std::uint32_t y = 0U; y < height; ++y) {
        for (std::uint32_t x = 0U; x < width; ++x) {
            output.push_back(static_cast<std::byte>((x * 17U + y * 3U) & 0xFFU));
            output.push_back(static_cast<std::byte>((x * 5U + y * 11U) & 0xFFU));
            output.push_back(static_cast<std::byte>((x * 7U + y * 13U) & 0xFFU));
        }
    }
    return output;
}

struct TempCookedTextures {
    const std::filesystem::path root = std::filesystem::temp_directory_path() /
        ("vice-texture-asset-" + vice::world::PersistentId::random().to_string());

    TempCookedTextures() {
        if (!std::filesystem::create_directory(root)) {
            throw std::runtime_error("Could not create temporary cooked-texture fixture directory.");
        }
    }
    ~TempCookedTextures() {
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }
};

void check_file_decode(
    const std::filesystem::path& path,
    const std::span<const std::byte> encoded,
    const bool expected_valid
) {
    {
        std::ofstream output{path, std::ios::binary};
        if (!output || (!encoded.empty() &&
                        !output.write(reinterpret_cast<const char*>(encoded.data()),
                                      static_cast<std::streamsize>(encoded.size())))) {
            throw std::runtime_error("Could not write temporary cooked-texture fixture.");
        }
        output.close();
        if (!output) throw std::runtime_error("Could not close temporary cooked-texture fixture.");
    }
    const auto from_span = vice::render::decode_texture_asset(encoded);
    const auto from_file = vice::render::load_texture_asset(path);
    if (from_span.asset.has_value() != expected_valid ||
        from_file.asset.has_value() != expected_valid ||
        from_file.diagnostics != from_span.diagnostics) {
        throw std::runtime_error("Cooked-texture file and span validation differ.");
    }
    if (expected_valid && !std::ranges::equal(vice::render::encode_texture_asset(*from_file.asset).bytes, encoded)) {
        throw std::runtime_error("Cooked-texture file round trip changed texels or metadata.");
    }
}

void check_startup_memory_ledger(
    const std::filesystem::path& path,
    const std::span<const std::byte> encoded,
    const bool shared_allocation
) {
    check_file_decode(path, encoded, true);
    vice::render::TextureStartupMemoryLedger ledger;
    std::uint64_t input_bytes = 0;
    const auto result = vice::render::load_texture_asset_observed(path, ledger, input_bytes);
    const auto reference = vice::render::decode_texture_asset(encoded);
    assert(result && reference && result.asset->rgba8 == reference.asset->rgba8);
    assert(input_bytes == encoded.size());
    const auto& m = ledger.snapshot();
    const auto decoded = result.asset->rgba8.capacity();
    assert(m.peak_encoded_vector_capacity_bytes >= input_bytes);
    const auto witnessed_peak = m.peak_encoded_vector_capacity_bytes + (shared_allocation ? 0U : decoded);
    assert(m.peak_catalog_and_decode_capacity_bytes == witnessed_peak);
    assert(m.textures_committed == 0U && m.retained_texel_capacity_bytes == 0U);
    ledger.commit_texture(input_bytes, decoded, 0U);
    assert(m.textures_committed == 1U && m.retained_texel_capacity_bytes == decoded);
    assert(m.peak_catalog_and_decode_capacity_bytes == witnessed_peak);
}

void check_scoped_upload_observer() {
    using Scope = vice::render::ScopedTextureStartupUploadObservation;
    vice::render::TextureStartupMemoryLedger ledger;
    const int a = 0;
    const int b = 0;
    assert(!Scope::current_for(&a, 0U));
    {
        Scope outer{&a, 0U, ledger, 0U};
        assert(Scope::current_for(&a, 0U) == &outer);
        assert(!Scope::current_for(&a, 1U) && !Scope::current_for(&b, 0U));
        {
            Scope nested{&b, 1U, ledger, 4U};
            assert(!Scope::current_for(&a, 0U) && Scope::current_for(&b, 1U) == &nested);
            nested.note_native_staging_request(256U, 270000U);
            nested.finish(true);
            nested.finish(true);
        }
        assert(Scope::current_for(&a, 0U) == &outer);
        outer.note_native_staging_request(768U, 258000U);
        outer.finish(true);
    }
    assert(!Scope::current_for(&a, 0U));
    {
        Scope failed{&a, 1U, ledger, 4096U};
        failed.note_native_staging_request(65536U, 900000U);
        failed.finish(false);
    }
    {
        Scope ambiguous{&a, 1U, ledger, 0U};
        ambiguous.note_native_staging_request(4096U, 900000U);
        ambiguous.note_native_staging_request(8192U, 900000U);
        ambiguous.finish(true);
    }
    const auto& m = ledger.snapshot();
    assert(m.conversion_samples == 3U && m.upload_samples == 2U);
    assert(m.peak_cpu_upload_conversion_capacity_bytes == 4U);
    assert(m.peak_backend_upload_staging_requested_bytes == 768U);
    assert(m.peak_backend_allocated_at_upload_sample == 270000U);
}

} // namespace

int main() {
    using namespace vice;

    constexpr std::string_view source = R"(
vice-texture-source 1
id 71000000-0000-4000-8000-000000000001
image "textures/checker.ppm"
color_space srgb
)";
    const auto parsed = tools::texture_cooker::parse_source_manifest(source);
    assert(parsed.source.has_value());
    assert(parsed.diagnostics.empty());
    assert(parsed.source->image_source.generic_string() == "textures/checker.ppm");
    assert(parsed.source->color_space == render::TextureColorSpace::srgb);

    constexpr std::string_view ppm_p3 = R"(P3
# simple two pixel image
2 1
255
255 0 0  0 128 255
)";
    const auto p3 = tools::texture_cooker::decode_ppm(bytes(ppm_p3));
    assert(p3.image.has_value());
    assert(p3.image->width == 2U);
    assert(p3.image->height == 1U);
    assert(p3.image->rgba8.size() == 8U);
    assert(std::to_integer<unsigned int>(p3.image->rgba8[0]) == 255U);
    assert(std::to_integer<unsigned int>(p3.image->rgba8[5]) == 128U);
    assert(std::to_integer<unsigned int>(p3.image->rgba8[6]) == 255U);
    assert(std::to_integer<unsigned int>(p3.image->rgba8[7]) == 255U);

    std::vector<std::byte> p6 = bytes("P6\n2 1\n255\n");
    const std::byte p6_pixels[]{
        std::byte{255U}, std::byte{0U}, std::byte{0U},
        std::byte{0U}, std::byte{128U}, std::byte{255U},
    };
    p6.insert(p6.end(), std::begin(p6_pixels), std::end(p6_pixels));
    const auto decoded_p6 = tools::texture_cooker::decode_ppm(p6);
    assert(decoded_p6.image.has_value());
    assert(decoded_p6.image->rgba8 == p3.image->rgba8);

    const auto cooked = tools::texture_cooker::cook(*parsed.source, bytes(ppm_p3));
    assert(cooked.success);
    assert(cooked.source_fingerprint != 0U);
    assert(!cooked.bytes.empty());
    const auto cooked_again = tools::texture_cooker::cook(*parsed.source, bytes(ppm_p3));
    assert(cooked_again.success);
    assert(cooked_again.bytes == cooked.bytes);

    const auto decoded = render::decode_texture_asset(cooked.bytes);
    assert(decoded.asset.has_value());
    assert(decoded.asset->version == render::texture_asset_format_version_v2);
    assert(decoded.asset->width == 2U);
    assert(decoded.asset->height == 1U);
    assert(decoded.asset->color_space == render::TextureColorSpace::srgb);
    assert(render::texture_mip_count(*decoded.asset) == 2U);
    assert(decoded.asset->mip_levels.size() == 2U);
    assert(decoded.asset->virtual_tiles.size() == 2U);
    const auto base_mip = render::texture_mip_rgba8(*decoded.asset, 0U);
    assert(base_mip.size() == p3.image->rgba8.size());
    assert(std::equal(base_mip.begin(), base_mip.end(), p3.image->rgba8.begin()));
    const auto final_mip = render::texture_mip_rgba8(*decoded.asset, 1U);
    assert(final_mip.size() == 4U);
    assert(std::to_integer<unsigned int>(final_mip[0]) == 188U);
    assert(std::to_integer<unsigned int>(final_mip[1]) == 92U);
    assert(std::to_integer<unsigned int>(final_mip[2]) == 188U);
    assert(std::to_integer<unsigned int>(final_mip[3]) == 255U);
    assert(decoded.asset->mip_levels[0].payload_offset == 0U);
    assert(decoded.asset->mip_levels[0].payload_size == 8U);
    assert(decoded.asset->mip_levels[1].payload_offset == 8U);
    assert(decoded.asset->mip_levels[1].payload_size == 4U);

    const auto odd_source = make_p6(257U, 129U);
    const auto odd_cooked = tools::texture_cooker::cook(*parsed.source, odd_source);
    const auto odd_repeat = tools::texture_cooker::cook(*parsed.source, odd_source);
    assert(odd_cooked.success);
    assert(odd_repeat.success);
    assert(odd_repeat.bytes == odd_cooked.bytes);
    const auto odd = render::decode_texture_asset(odd_cooked.bytes);
    assert(odd.asset.has_value());
    assert(render::texture_mip_count(*odd.asset) == 10U);
    assert(odd.asset->mip_levels.front().width == 257U);
    assert(odd.asset->mip_levels.front().height == 129U);
    assert(odd.asset->mip_levels.back().width == 1U);
    assert(odd.asset->mip_levels.back().height == 1U);
    assert(odd.asset->virtual_tiles.size() == 16U);
    assert(odd.asset->mip_levels[0].first_tile == 0U);
    assert(odd.asset->mip_levels[0].tile_count == 6U);
    const render::VirtualTextureTile expected_edge_tile{
        .mip_level = 0U,
        .tile_x = 2U,
        .tile_y = 1U,
        .width = 1U,
        .height = 1U,
    };
    assert(odd.asset->virtual_tiles[5] == expected_edge_tile);
    assert(odd.asset->mip_levels[1].first_tile == 6U);
    assert(odd.asset->mip_levels[1].tile_count == 2U);
    assert(odd.asset->virtual_tiles[7].width == 1U);
    assert(odd.asset->virtual_tiles[7].height == 65U);
    for (std::size_t index = 1U; index < odd.asset->mip_levels.size(); ++index) {
        const auto& previous = odd.asset->mip_levels[index - 1U];
        const auto& current = odd.asset->mip_levels[index];
        assert(current.payload_offset == previous.payload_offset + previous.payload_size);
        assert(current.first_tile == previous.first_tile + previous.tile_count);
    }
    assert(render::texture_mip_rgba8(*odd.asset, 9U).size() == 4U);

    render::TextureAsset legacy;
    legacy.version = render::texture_asset_format_version_v1;
    legacy.stable_id = parsed.source->stable_id;
    legacy.source_fingerprint = 123U;
    legacy.width = 2U;
    legacy.height = 1U;
    legacy.color_space = render::TextureColorSpace::srgb;
    legacy.rgba8 = p3.image->rgba8;
    const auto legacy_encoded = render::encode_texture_asset(legacy);
    assert(legacy_encoded);
    const auto legacy_decoded = render::decode_texture_asset(legacy_encoded.bytes);
    assert(legacy_decoded.asset.has_value());
    assert(legacy_decoded.asset->version == render::texture_asset_format_version_v1);
    assert(render::texture_mip_count(*legacy_decoded.asset) == 1U);
    assert(legacy_decoded.asset->mip_levels.empty());
    assert(legacy_decoded.asset->virtual_tiles.empty());
    assert(render::texture_mip_rgba8(*legacy_decoded.asset, 0U).size() == 8U);

    auto corrupted = cooked.bytes;
    corrupted.back() ^= std::byte{0x01U};
    assert(!render::decode_texture_asset(corrupted).asset.has_value());

    auto semantic_corruption = cooked.bytes;
    const std::size_t first_tile_width = v2_header_size +
        decoded.asset->mip_levels.size() * mip_descriptor_size + sizeof(std::uint32_t) * 3U;
    overwrite_u32(semantic_corruption, first_tile_width, 1U);
    overwrite_u64(
        semantic_corruption,
        content_fingerprint_offset,
        fingerprint(std::span<const std::byte>{semantic_corruption}.subspan(v2_fingerprint_tail_offset))
    );
    assert(!render::decode_texture_asset(semantic_corruption).asset.has_value());

    constexpr std::string_view traversal = R"(
vice-texture-source 1
id 71000000-0000-4000-8000-000000000001
image "../checker.ppm"
color_space srgb
)";
    assert(!tools::texture_cooker::parse_source_manifest(traversal).source.has_value());

    constexpr std::string_view png_manifest = R"(
vice-texture-source 1
id 71000000-0000-4000-8000-000000000002
image "textures/packed.png"
color_space linear
)";
    // Two RGBA pixels with different channel values, including partial alpha.
    constexpr std::uint8_t png[]{
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
        0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01,
        0x08, 0x06, 0x00, 0x00, 0x00, 0xf4, 0x22, 0x7f, 0x8a, 0x00, 0x00, 0x00,
        0x11, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xe0, 0xd5, 0x98, 0x66,
        0x5e, 0x75, 0x42, 0xfa, 0x3f, 0x00, 0x0b, 0x95, 0x03, 0x5f, 0x6b, 0x2b,
        0xde, 0x83, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42,
        0x60, 0x82,
    };
    constexpr std::uint8_t expected_pixels[]{13, 40, 150, 55, 122, 200, 27, 255};
    const auto png_source = tools::texture_cooker::parse_source_manifest(png_manifest);
    assert(png_source.source.has_value());
    const auto png_bytes = std::as_bytes(std::span{png});
    const auto png_cook = tools::texture_cooker::cook(*png_source.source, png_bytes);
    assert(png_cook.success);
    assert(tools::texture_cooker::cook(*png_source.source, png_bytes).bytes == png_cook.bytes);
    const auto png_asset = render::decode_texture_asset(png_cook.bytes);
    assert(png_asset.asset.has_value());
    assert(png_asset.asset->width == 2U && png_asset.asset->height == 1U);
    assert(png_asset.asset->color_space == render::TextureColorSpace::linear);
    assert(render::texture_mip_count(*png_asset.asset) == 2U);
    assert(std::ranges::equal(render::texture_mip_rgba8(*png_asset.asset, 0U),
                              std::as_bytes(std::span{expected_pixels})));
    const auto linear_final = render::texture_mip_rgba8(*png_asset.asset, 1U);
    assert(std::to_integer<unsigned>(linear_final[0]) == 68U);
    assert(std::to_integer<unsigned>(linear_final[1]) == 120U);
    assert(std::to_integer<unsigned>(linear_final[2]) == 89U);
    assert(std::to_integer<unsigned>(linear_final[3]) == 155U);

    for (const auto invalid : {"0", "1", "nan", "-0.1", "0.5 extra", "0.5\nalpha_coverage 0.5"}) {
        assert(!tools::texture_cooker::parse_source_manifest(
            std::string(png_manifest) + "\nalpha_coverage " + invalid).source);
    }
    const auto masked_source = tools::texture_cooker::parse_source_manifest(
        std::string(png_manifest) + "\nalpha_coverage 0.5");
    assert(masked_source.source && masked_source.source->alpha_coverage_cutoff == 0.5F);
    const auto masked_asset = render::decode_texture_asset(
        tools::texture_cooker::cook(*masked_source.source, png_bytes).bytes);
    assert(masked_asset.asset);
    assert(std::ranges::equal(render::texture_mip_rgba8(*masked_asset.asset, 0U),
                              std::as_bytes(std::span{expected_pixels})));
    const auto masked_final = render::texture_mip_rgba8(*masked_asset.asset, 1U);
    assert(std::to_integer<unsigned>(masked_final[0]) == 103U);
    assert(std::to_integer<unsigned>(masked_final[1]) == 172U);
    assert(std::to_integer<unsigned>(masked_final[2]) == 49U);

    // Four source texels pass. Both unadjusted 2×2 averages would fail.
    // Corrected coverage keeps exactly one mip texel and excludes the fully
    // transparent magenta padding from its RGB.
    constexpr std::uint8_t coverage_png[]{
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
        0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x02,
        0x08, 0x06, 0x00, 0x00, 0x00, 0x7f, 0xa8, 0x7d, 0x63, 0x00, 0x00, 0x00,
        0x17, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x60, 0xdd, 0x22, 0xd3,
        0x00, 0xc3, 0xff, 0x19, 0xfe, 0x33, 0x30, 0xc0, 0x18, 0x30, 0x08, 0x00,
        0xd1, 0x53, 0x0d, 0x4d, 0x1d, 0xe6, 0xb5, 0x5f, 0x00, 0x00, 0x00, 0x00,
        0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
    };
    const auto coverage_bytes = std::as_bytes(std::span{coverage_png});
    const auto mask_mips = render::decode_texture_asset(
        tools::texture_cooker::cook(*masked_source.source, coverage_bytes).bytes);
    const auto plain_mips = render::decode_texture_asset(
        tools::texture_cooker::cook(*png_source.source, coverage_bytes).bytes);
    assert(mask_mips.asset && plain_mips.asset);
    const auto masked_mip = render::texture_mip_rgba8(*mask_mips.asset, 1U);
    const auto plain_mip = render::texture_mip_rgba8(*plain_mips.asset, 1U);
    assert(masked_mip.size() == 8U && plain_mip.size() == 8U);
    assert(std::to_integer<unsigned>(plain_mip[3]) == 96U);
    assert(std::to_integer<unsigned>(plain_mip[7]) == 32U);
    assert(std::to_integer<unsigned>(masked_mip[3]) >= 128U);
    assert(std::to_integer<unsigned>(masked_mip[7]) < 128U);
    assert(masked_mip[0] == std::byte{5} && masked_mip[1] == std::byte{180} &&
           masked_mip[2] == std::byte{28});

    assert(!tools::texture_cooker::cook(*png_source.source, png_bytes.first(40)).success);
    assert(!tools::texture_cooker::cook(*png_source.source, bytes(ppm_p3)).success);

    assert(!tools::texture_cooker::decode_ppm(bytes("P6\n2 2\n255\nabc")).image.has_value());
    assert(!tools::texture_cooker::decode_ppm(bytes("P3\n1 1\n100\n1 2 3\n")).image.has_value());
    assert(!tools::texture_cooker::decode_ppm(bytes("P3\n1 1\n255\n1 2 3 4\n")).image.has_value());

    // Cover tiny files and files where the loader can retain the original
    // buffer, including v2 edge tiles and odd mip dimensions.
    const TempCookedTextures textures;
    const auto texture_path = textures.root / "fixture.vtexc";
    check_file_decode(texture_path, legacy_encoded.bytes, true);
    check_file_decode(texture_path, cooked.bytes, true);
    const auto large_image = make_p6(397U, 251U);
    const auto large_legacy_pixels = tools::texture_cooker::decode_ppm(large_image);
    if (!large_legacy_pixels.image) throw std::runtime_error("Could not make v1 fixture pixels.");
    auto large_legacy = legacy;
    large_legacy.width = large_legacy_pixels.image->width;
    large_legacy.height = large_legacy_pixels.image->height;
    large_legacy.rgba8 = large_legacy_pixels.image->rgba8;
    const auto large_v1 = render::encode_texture_asset(large_legacy);
    check_file_decode(texture_path, large_v1.bytes, true);
    check_startup_memory_ledger(texture_path, legacy_encoded.bytes, false);
    check_startup_memory_ledger(texture_path, large_v1.bytes, true);
    check_scoped_upload_observer();
    const auto file_v2 = tools::texture_cooker::cook(*parsed.source, large_image);
    check_file_decode(texture_path, file_v2.bytes, true);
    check_file_decode(texture_path, corrupted, false);
    check_file_decode(texture_path, semantic_corruption, false);
    check_file_decode(texture_path, std::span{file_v2.bytes}.first(file_v2.bytes.size() - 1U), false);
    auto surplus = file_v2.bytes;
    surplus.push_back(std::byte{0U});
    check_file_decode(texture_path, surplus, false);
    check_file_decode(texture_path, {}, false);

    render::TextureAsset invalid = *decoded.asset;
    invalid.width = 0U;
    assert(!render::encode_texture_asset(invalid));
    invalid = *decoded.asset;
    invalid.virtual_tiles.front().width = 1U;
    assert(!render::encode_texture_asset(invalid));

    return 0;
}
