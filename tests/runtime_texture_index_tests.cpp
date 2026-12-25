#include <vice/render/texture_asset.hpp>
#include <vice/render/texture_startup_memory_ledger.hpp>
#include <vice/render/virtual_texture_archive.hpp>
#include <vice/runtime/texture.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <vector>

namespace {
using namespace vice;
void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
world::ResourceId id(std::uint8_t last) {
    std::array<std::uint8_t, 16> bytes{};
    bytes.back() = last;
    return {world::PersistentId{bytes}};
}
render::TextureAsset make_asset(world::ResourceId resource, bool v2) {
    render::TextureAsset asset;
    asset.version = v2 ? render::texture_asset_format_version_v2 : render::texture_asset_format_version_v1;
    asset.stable_id = resource.value.bytes(); asset.source_fingerprint = 17U;
    asset.width = 257U; asset.height = 129U; asset.color_space = render::TextureColorSpace::linear;
    auto width = asset.width; auto height = asset.height;
    for (std::uint32_t mip = 0U;; ++mip) {
        const auto offset = asset.rgba8.size();
        const auto count = std::uint64_t{width} * height * 4U;
        asset.rgba8.resize(offset + static_cast<std::size_t>(count));
        for (std::size_t i = offset; i < asset.rgba8.size(); ++i)
            asset.rgba8[i] = static_cast<std::byte>((i + mip * 19U) % 251U);
        if (!v2) break;
        const auto first = static_cast<std::uint32_t>(asset.virtual_tiles.size());
        const auto columns = (width + 127U) / 128U;
        const auto rows = (height + 127U) / 128U;
        for (std::uint32_t y = 0U; y < rows; ++y) for (std::uint32_t x = 0U; x < columns; ++x)
            asset.virtual_tiles.push_back({mip, x, y, std::min(128U, width - x*128U), std::min(128U, height-y*128U)});
        asset.mip_levels.push_back({width, height, offset, count, first, columns * rows});
        if (width == 1U && height == 1U) break;
        width = (width + 1U) / 2U; height = (height + 1U) / 2U;
    }
    return asset;
}
void write(const std::filesystem::path& path, std::span<const std::byte> bytes) {
    std::ofstream out{path, std::ios::binary | std::ios::trunc};
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    require(out.good(), "write generated fixture");
}
std::uint64_t fingerprint(std::span<const std::byte> bytes) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (auto byte : bytes) { hash ^= std::to_integer<std::uint8_t>(byte); hash *= 1099511628211ULL; }
    return hash;
}
void reseal_v2(std::vector<std::byte>& bytes) {
    const auto hash = fingerprint(std::span<const std::byte>{bytes}.subspan(44U));
    for (std::size_t i=0U;i<8U;++i) bytes[36U+i] = static_cast<std::byte>((hash >> (i*8U)) & 255U);
}
struct Directory {
    std::filesystem::path root = std::filesystem::temp_directory_path() /
        ("vice-texture-index-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Directory() { require(std::filesystem::create_directory(root), "unique fixture directory"); }
    ~Directory() { std::error_code error; std::filesystem::remove_all(root,error); }
};
}

int main() {
    Directory dir;
    const auto legacy = make_asset(id(1U), false);
    const auto modern = make_asset(id(2U), true);
    const auto old = render::encode_texture_asset(legacy);
    const auto fresh = render::encode_texture_asset(modern);
    require(old && fresh && fresh.bytes.size() > 2U*64U*1024U, "genuine multi-block v1/v2 fixtures encode");
    const auto legacy_path = dir.root/"v1.vtexc";
    const auto modern_path = dir.root/"v2.vtexc";
    write(legacy_path, old.bytes); write(modern_path, fresh.bytes);

    for (const auto& path : {legacy_path, modern_path}) {
        const auto full = render::load_texture_asset(path);
        const auto metadata = render::load_texture_asset_metadata(path);
        require(full && metadata, "both decoder paths validate generated file");
        const auto& layout = metadata.metadata->layout;
        const auto& identity = metadata.metadata->identity;
        require(layout.rgba8.empty() && layout.rgba8.capacity()==0U &&
            identity.texel_bytes == full.asset->rgba8.size() &&
            identity.file_bytes == std::filesystem::file_size(path) &&
            identity.payload_offset + identity.texel_bytes == identity.file_bytes &&
            layout.stable_id == full.asset->stable_id && layout.version == full.asset->version &&
            layout.source_fingerprint == full.asset->source_fingerprint &&
            layout.color_space == full.asset->color_space && layout.width == full.asset->width &&
            layout.height == full.asset->height && layout.mip_levels == full.asset->mip_levels &&
            layout.virtual_tiles == full.asset->virtual_tiles, "metadata retains canonical layout, no pixels");
        const auto decoded = render::load_texture_asset_matching(path, layout, identity);
        require(decoded && decoded.asset->rgba8 == full.asset->rgba8, "exact lazy decode equals original");
        if (layout.version == render::texture_asset_format_version_v2) {
            const auto archive = render::encode_virtual_texture_archive(*full.asset);
            require(bool(archive), "real tile archive encodes");
            const auto archive_path = dir.root/"v2.vtilec";
            write(archive_path, archive.bytes);
            const auto directory = render::load_virtual_texture_archive_directory(archive_path);
            require(directory.directory && render::virtual_texture_archive_matches_asset(*directory.directory,layout),
                "tile archive identity and descriptors match metadata-only layout");
        }
    }

    runtime::CookedTextureCatalog eager, indexed;
    render::TextureStartupMemoryLedger ledger;
    require(eager.load(dir.root) && indexed.load_indexed(dir.root,&ledger), "normal and indexed catalog load");
    require(eager.records().size()==2U && indexed.records().size()==2U, "same stable IDs");
    for (const auto resource : {id(1U),id(2U)}) {
        const auto* e=eager.find(resource); const auto* i=indexed.find(resource);
        require(e && i && !e->indexed_identity && i->indexed_identity &&
            e->texel_bytes()==i->texel_bytes() && i->asset.rgba8.capacity()==0U,
            "budget accounting is identical with no persistent CPU pixels");
    }
    require(ledger.snapshot().textures_committed==2U &&
        ledger.snapshot().encoded_file_bytes_committed==old.bytes.size()+fresh.bytes.size() &&
        ledger.snapshot().retained_texel_capacity_bytes==0U &&
        ledger.snapshot().peak_encoded_vector_capacity_bytes==0U, "indexed ledger records zero retained payload capacity");
    const auto lazy=indexed.load_indexed_payload(id(2U),&ledger);
    require(lazy && lazy.asset->rgba8==modern.rgba8 && ledger.snapshot().retained_texel_capacity_bytes==0U &&
        ledger.snapshot().peak_encoded_vector_capacity_bytes>=fresh.bytes.size() &&
        indexed.find(id(2U))->asset.rgba8.empty(), "only admitted payload decoded; catalog remains metadata-only");
    require(!indexed.load_indexed_payload(id(3U)) && !eager.load_indexed_payload(id(2U)),
        "missing indexed resource and misuse rejected");

    // Cold source removed after initial complete validation: another admitted
    // asset still loads because admission must not read unrelated pixels.
    std::filesystem::remove(legacy_path);
    require(indexed.load_indexed_payload(id(2U)) && !indexed.load_indexed_payload(id(1U)),
        "unrequested missing source untouched; requested missing fails");
    write(legacy_path,old.bytes);
    // V1 checksums cover pixel bytes rather than layout. A valid swapped
    // shape has the same file extent and content hash but must still fail
    // the separately recorded canonical layout comparison at admission.
    auto reshaped=legacy;std::swap(reshaped.width,reshaped.height);
    const auto shape_replacement=render::encode_texture_asset(reshaped);
    require(bool(shape_replacement) && shape_replacement.bytes.size()==old.bytes.size(),
        "v1 same extent/different shape fixture");
    write(legacy_path,shape_replacement.bytes);
    require(render::load_texture_asset(legacy_path) && !indexed.load_indexed_payload(id(1U)),
        "valid same-checksum v1 layout change rejected");
    write(legacy_path,old.bytes);

    auto changed = modern; changed.rgba8.back() ^= std::byte{1U};
    const auto valid_replacement=render::encode_texture_asset(changed);
    require(bool(valid_replacement),"changed valid replacement encodes");
    write(modern_path,valid_replacement.bytes);
    require(render::load_texture_asset(modern_path) && !indexed.load_indexed_payload(id(2U)),
        "valid re-encoded same ID/source/layout but different fingerprint rejected");
    auto corrupt=fresh.bytes; corrupt.back()^=std::byte{1U};
    write(modern_path,corrupt);
    require(!render::load_texture_asset_metadata(modern_path) && !indexed.load_indexed_payload(id(2U)),
        "corrupt payload fails streaming validation and requested decode");
    runtime::CookedTextureCatalog cold;
    require(!cold.load_indexed(dir.root), "even cold/unrequested corrupt source fails initial full validation");
    require(bool(indexed.load_indexed_payload(id(1U))), "already-indexed unaffected healthy source still decodes");
    auto layout_corrupt=fresh.bytes; layout_corrupt[61U]^=std::byte{1U}; reseal_v2(layout_corrupt);
    write(modern_path,layout_corrupt);
    require(!render::load_texture_asset_metadata(modern_path) &&
        !render::load_texture_asset(modern_path), "re-fingerprinted noncanonical descriptor fails both decoders");
    auto truncated = fresh.bytes; truncated.pop_back(); write(modern_path,truncated);
    require(!render::load_texture_asset_metadata(modern_path) && !indexed.load_indexed_payload(id(2U)),
        "truncated extent fails");
    auto appended=fresh.bytes; appended.push_back(std::byte{0U});write(modern_path,appended);
    require(!render::load_texture_asset_metadata(modern_path),"trailing bytes fail canonical extent");
    write(modern_path,fresh.bytes);
    write(dir.root/"duplicate.vtexc",fresh.bytes);
    require(!cold.load_indexed(dir.root) && cold.diagnostics().find("Duplicate")!=std::string::npos,
        "all file identities globally duplicate-validated");
    std::cout << "PASS canonical v1/v2 streaming texture index, exact admitted pixels and byte budgets, virtual tiles, corruption and global duplicate checks\n";
}
