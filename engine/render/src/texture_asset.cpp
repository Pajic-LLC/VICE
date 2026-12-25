#include <vice/render/texture_asset.hpp>
#include <vice/render/texture_startup_memory_ledger.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace vice::render {
namespace {

constexpr std::array<std::byte, texture_asset_magic_size> texture_magic{
    std::byte{'V'}, std::byte{'I'}, std::byte{'C'}, std::byte{'E'},
    std::byte{'T'}, std::byte{'E'}, std::byte{'X'}, std::byte{'R'},
};
constexpr std::size_t common_prefix_size = texture_asset_magic_size + sizeof(std::uint32_t) +
    texture_stable_id_size + sizeof(std::uint64_t) * 2U;
constexpr std::size_t v1_header_size = common_prefix_size + sizeof(std::uint32_t) * 2U + 1U;
constexpr std::size_t v2_header_size = v1_header_size + sizeof(std::uint32_t) * 2U;
constexpr std::size_t mip_descriptor_size = sizeof(std::uint32_t) * 4U + sizeof(std::uint64_t) * 2U;
constexpr std::size_t tile_descriptor_size = sizeof(std::uint32_t) * 5U;
constexpr std::uint32_t max_texture_dimension = 16'384U;
constexpr std::uint64_t max_texture_bytes = 512ULL * 1024ULL * 1024ULL;
constexpr std::uint32_t max_texture_mip_levels = 32U;
constexpr std::uint64_t fnv_offset_basis = 14'695'981'039'346'656'037ULL;
constexpr std::uint64_t fnv_prime = 1'099'511'628'211ULL;

[[nodiscard]] std::uint64_t fingerprint(const std::span<const std::byte> bytes) noexcept {
    std::uint64_t hash = fnv_offset_basis;
    for (const std::byte value : bytes) {
        hash ^= std::to_integer<std::uint8_t>(value);
        hash *= fnv_prime;
    }
    return hash;
}

[[nodiscard]] bool valid_color_space(const TextureColorSpace value) noexcept {
    return value == TextureColorSpace::linear || value == TextureColorSpace::srgb;
}

[[nodiscard]] bool mip_payload_size(
    const std::uint32_t width,
    const std::uint32_t height,
    std::uint64_t& size
) noexcept {
    if (width == 0U || height == 0U || width > max_texture_dimension ||
        height > max_texture_dimension) {
        return false;
    }
    const std::uint64_t pixels = static_cast<std::uint64_t>(width) * height;
    if (pixels > max_texture_bytes / 4U) return false;
    size = pixels * 4U;
    return true;
}

[[nodiscard]] constexpr std::uint32_t next_mip_extent(const std::uint32_t extent) noexcept {
    return extent > 1U ? (extent + 1U) / 2U : 1U;
}

// Square maximum dimensions bound descriptor counts and the mip payloads;
// the per-mip payload limit separately caps their possible byte counts.
[[nodiscard]] constexpr std::uint64_t max_cooked_texture_file_bytes() noexcept {
    std::uint64_t bytes = v2_header_size;
    for (auto extent = max_texture_dimension;; extent = next_mip_extent(extent)) {
        const std::uint64_t tiles = (extent + virtual_texture_tile_extent - 1U) / virtual_texture_tile_extent;
        bytes += std::min(max_texture_bytes, std::uint64_t{4U} * extent * extent) +
            mip_descriptor_size + tiles * tiles * tile_descriptor_size;
        if (extent == 1U) return bytes;
    }
}

[[nodiscard]] std::uint32_t expected_mip_count(
    std::uint32_t width,
    std::uint32_t height
) noexcept {
    if (width == 0U || height == 0U || width > max_texture_dimension || height > max_texture_dimension) {
        return 0U;
    }
    std::uint32_t count = 1U;
    while (width != 1U || height != 1U) {
        if (count >= max_texture_mip_levels) return 0U;
        width = next_mip_extent(width);
        height = next_mip_extent(height);
        ++count;
    }
    return count;
}

[[nodiscard]] bool expected_virtual_tile_count(
    std::uint32_t width,
    std::uint32_t height,
    const std::uint32_t mip_count,
    std::uint64_t& tile_count
) noexcept {
    tile_count = 0U;
    for (std::uint32_t mip = 0U; mip < mip_count; ++mip) {
        const std::uint64_t columns =
            (static_cast<std::uint64_t>(width) + virtual_texture_tile_extent - 1U) /
            virtual_texture_tile_extent;
        const std::uint64_t rows =
            (static_cast<std::uint64_t>(height) + virtual_texture_tile_extent - 1U) /
            virtual_texture_tile_extent;
        if (columns == 0U || rows == 0U || columns > std::numeric_limits<std::uint32_t>::max() ||
            rows > std::numeric_limits<std::uint32_t>::max() ||
            rows > std::numeric_limits<std::uint64_t>::max() / columns ||
            tile_count > std::numeric_limits<std::uint64_t>::max() - columns * rows) {
            return false;
        }
        tile_count += columns * rows;
        width = next_mip_extent(width);
        height = next_mip_extent(height);
    }
    return tile_count <= std::numeric_limits<std::uint32_t>::max();
}

[[nodiscard]] bool validate_v2_layout(const TextureAsset& asset, const std::uint64_t payload_bytes) noexcept {
    if (asset.version != texture_asset_format_version_v2 || asset.mip_levels.empty() ||
        asset.mip_levels.size() > max_texture_mip_levels ||
        asset.mip_levels.size() > std::numeric_limits<std::uint32_t>::max() ||
        asset.virtual_tiles.size() > std::numeric_limits<std::uint32_t>::max()) {
        return false;
    }
    const std::uint32_t canonical_mips = expected_mip_count(asset.width, asset.height);
    if (canonical_mips == 0U || asset.mip_levels.size() != canonical_mips) return false;
    std::uint64_t canonical_tiles = 0U;
    if (!expected_virtual_tile_count(asset.width, asset.height, canonical_mips, canonical_tiles) ||
        asset.virtual_tiles.size() != canonical_tiles) {
        return false;
    }

    std::uint32_t width = asset.width;
    std::uint32_t height = asset.height;
    std::uint64_t payload_offset = 0U;
    std::uint32_t first_tile = 0U;
    std::size_t tile_cursor = 0U;
    for (std::uint32_t mip = 0U; mip < canonical_mips; ++mip) {
        std::uint64_t payload_size = 0U;
        if (!mip_payload_size(width, height, payload_size)) return false;
        const std::uint32_t columns = (width + virtual_texture_tile_extent - 1U) /
            virtual_texture_tile_extent;
        const std::uint32_t rows = (height + virtual_texture_tile_extent - 1U) /
            virtual_texture_tile_extent;
        const std::uint64_t mip_tile_count_64 = static_cast<std::uint64_t>(columns) * rows;
        if (mip_tile_count_64 > std::numeric_limits<std::uint32_t>::max() ||
            static_cast<std::uint64_t>(first_tile) + mip_tile_count_64 >
                std::numeric_limits<std::uint32_t>::max()) {
            return false;
        }
        const std::uint32_t mip_tile_count = static_cast<std::uint32_t>(mip_tile_count_64);
        const auto& descriptor = asset.mip_levels[mip];
        if (descriptor.width != width || descriptor.height != height ||
            descriptor.payload_offset != payload_offset || descriptor.payload_size != payload_size ||
            descriptor.first_tile != first_tile || descriptor.tile_count != mip_tile_count) {
            return false;
        }

        for (std::uint32_t tile_y = 0U; tile_y < rows; ++tile_y) {
            for (std::uint32_t tile_x = 0U; tile_x < columns; ++tile_x) {
                if (tile_cursor >= asset.virtual_tiles.size()) return false;
                const std::uint32_t pixel_x = tile_x * virtual_texture_tile_extent;
                const std::uint32_t pixel_y = tile_y * virtual_texture_tile_extent;
                const auto& tile = asset.virtual_tiles[tile_cursor++];
                if (tile.mip_level != mip || tile.tile_x != tile_x || tile.tile_y != tile_y ||
                    tile.width != std::min(virtual_texture_tile_extent, width - pixel_x) ||
                    tile.height != std::min(virtual_texture_tile_extent, height - pixel_y)) {
                    return false;
                }
            }
        }

        if (payload_offset > std::numeric_limits<std::uint64_t>::max() - payload_size) return false;
        payload_offset += payload_size;
        first_tile += mip_tile_count;
        width = next_mip_extent(width);
        height = next_mip_extent(height);
    }
    return tile_cursor == asset.virtual_tiles.size() &&
        payload_offset == payload_bytes;
}

void append_u8(std::vector<std::byte>& bytes, const std::uint8_t value) {
    bytes.push_back(static_cast<std::byte>(value));
}

void append_u32(std::vector<std::byte>& bytes, const std::uint32_t value) {
    for (std::size_t index = 0U; index < sizeof(value); ++index) {
        bytes.push_back(static_cast<std::byte>((value >> (index * 8U)) & 0xFFU));
    }
}

void append_u64(std::vector<std::byte>& bytes, const std::uint64_t value) {
    for (std::size_t index = 0U; index < sizeof(value); ++index) {
        bytes.push_back(static_cast<std::byte>((value >> (index * 8U)) & 0xFFU));
    }
}

class Reader final {
public:
    explicit Reader(const std::span<const std::byte> bytes) noexcept : bytes_{bytes} {}

    bool read_u8(std::uint8_t& value) noexcept {
        if (remaining() < 1U) return false;
        value = std::to_integer<std::uint8_t>(bytes_[position_++]);
        return true;
    }

    bool read_u32(std::uint32_t& value) noexcept {
        if (remaining() < sizeof(value)) return false;
        value = 0U;
        for (std::size_t index = 0U; index < sizeof(value); ++index) {
            value |= static_cast<std::uint32_t>(
                std::to_integer<std::uint8_t>(bytes_[position_ + index])
            ) << (index * 8U);
        }
        position_ += sizeof(value);
        return true;
    }

    bool read_u64(std::uint64_t& value) noexcept {
        if (remaining() < sizeof(value)) return false;
        value = 0U;
        for (std::size_t index = 0U; index < sizeof(value); ++index) {
            value |= static_cast<std::uint64_t>(
                std::to_integer<std::uint8_t>(bytes_[position_ + index])
            ) << (index * 8U);
        }
        position_ += sizeof(value);
        return true;
    }

    [[nodiscard]] std::size_t remaining() const noexcept {
        return bytes_.size() - position_;
    }

    [[nodiscard]] std::size_t position() const noexcept {
        return position_;
    }

private:
    std::span<const std::byte> bytes_;
    std::size_t position_ = 0U;
};

// Same reader contract as the contiguous decoder, but metadata is consumed
// incrementally from a seekable cooked file. No size-dependent pixel buffer.
class FileLayoutReader final {
public:
    FileLayoutReader(std::ifstream& input, const std::uint64_t remaining) noexcept
        : input_{input}, size_{remaining} {}
    bool read_u8(std::uint8_t& value) { return read_scalar<1U>([&](Reader& r){ return r.read_u8(value); }); }
    bool read_u32(std::uint32_t& value) { return read_scalar<4U>([&](Reader& r){ return r.read_u32(value); }); }
    bool read_u64(std::uint64_t& value) { return read_scalar<8U>([&](Reader& r){ return r.read_u64(value); }); }
    [[nodiscard]] std::uint64_t remaining() const noexcept { return size_ - position_; }
private:
    template<std::size_t N, typename Read>
    bool read_scalar(Read read) {
        std::array<std::byte, N> bytes;
        if (remaining() < N || !input_.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(N))) return false;
        Reader reader{bytes};
        if (!read(reader)) return false;
        position_ += N;
        return true;
    }
    std::ifstream& input_;
    std::uint64_t size_ = 0U;
    std::uint64_t position_ = 0U;
};

} // namespace

std::uint32_t texture_mip_count(const TextureAsset& asset) noexcept {
    if (asset.version == texture_asset_format_version_v1) return 1U;
    if (asset.version == texture_asset_format_version_v2 &&
        asset.mip_levels.size() <= std::numeric_limits<std::uint32_t>::max()) {
        return static_cast<std::uint32_t>(asset.mip_levels.size());
    }
    return 0U;
}

std::span<const std::byte> texture_mip_rgba8(
    const TextureAsset& asset,
    const std::uint32_t mip_level
) noexcept {
    if (asset.version == texture_asset_format_version_v1) {
        if (mip_level != 0U) return {};
        std::uint64_t expected = 0U;
        if (!mip_payload_size(asset.width, asset.height, expected) ||
            expected != static_cast<std::uint64_t>(asset.rgba8.size())) {
            return {};
        }
        return asset.rgba8;
    }
    if (asset.version != texture_asset_format_version_v2 || mip_level >= asset.mip_levels.size()) {
        return {};
    }
    const auto& mip = asset.mip_levels[mip_level];
    const std::uint64_t payload_bytes = static_cast<std::uint64_t>(asset.rgba8.size());
    if (mip.payload_offset > payload_bytes || mip.payload_size > payload_bytes - mip.payload_offset ||
        mip.payload_offset > std::numeric_limits<std::size_t>::max() ||
        mip.payload_size > std::numeric_limits<std::size_t>::max()) {
        return {};
    }
    return std::span<const std::byte>{asset.rgba8}.subspan(
        static_cast<std::size_t>(mip.payload_offset),
        static_cast<std::size_t>(mip.payload_size)
    );
}

TextureAssetEncodeResult encode_texture_asset(const TextureAsset& asset) {
    TextureAssetEncodeResult result;
    if (!valid_texture_id(asset.stable_id) || asset.source_fingerprint == 0U ||
        !valid_color_space(asset.color_space)) {
        result.diagnostics = "Texture asset contains invalid identity, source fingerprint, or color space.";
        return result;
    }

    if (asset.version == texture_asset_format_version_v1) {
        std::uint64_t expected = 0U;
        if (!mip_payload_size(asset.width, asset.height, expected) ||
            static_cast<std::uint64_t>(asset.rgba8.size()) != expected ||
            !asset.mip_levels.empty() || !asset.virtual_tiles.empty()) {
            result.diagnostics = "Texture v1 asset contains invalid dimensions, pixel data, or virtual metadata.";
            return result;
        }
        result.bytes.reserve(v1_header_size + asset.rgba8.size());
        result.bytes.insert(result.bytes.end(), texture_magic.begin(), texture_magic.end());
        append_u32(result.bytes, texture_asset_format_version_v1);
        for (const std::uint8_t value : asset.stable_id) append_u8(result.bytes, value);
        append_u64(result.bytes, asset.source_fingerprint);
        append_u64(result.bytes, fingerprint(asset.rgba8));
        append_u32(result.bytes, asset.width);
        append_u32(result.bytes, asset.height);
        append_u8(result.bytes, static_cast<std::uint8_t>(asset.color_space));
        result.bytes.insert(result.bytes.end(), asset.rgba8.begin(), asset.rgba8.end());
        return result;
    }

    if (!validate_v2_layout(asset, asset.rgba8.size())) {
        result.diagnostics = "Texture v2 asset contains non-canonical mip, tile, or pixel metadata.";
        return result;
    }

    std::vector<std::byte> tail;
    const std::size_t descriptor_bytes = asset.mip_levels.size() * mip_descriptor_size +
        asset.virtual_tiles.size() * tile_descriptor_size;
    tail.reserve(v2_header_size - common_prefix_size + descriptor_bytes + asset.rgba8.size());
    append_u32(tail, asset.width);
    append_u32(tail, asset.height);
    append_u8(tail, static_cast<std::uint8_t>(asset.color_space));
    append_u32(tail, static_cast<std::uint32_t>(asset.mip_levels.size()));
    append_u32(tail, static_cast<std::uint32_t>(asset.virtual_tiles.size()));
    for (const auto& mip : asset.mip_levels) {
        append_u32(tail, mip.width);
        append_u32(tail, mip.height);
        append_u64(tail, mip.payload_offset);
        append_u64(tail, mip.payload_size);
        append_u32(tail, mip.first_tile);
        append_u32(tail, mip.tile_count);
    }
    for (const auto& tile : asset.virtual_tiles) {
        append_u32(tail, tile.mip_level);
        append_u32(tail, tile.tile_x);
        append_u32(tail, tile.tile_y);
        append_u32(tail, tile.width);
        append_u32(tail, tile.height);
    }
    tail.insert(tail.end(), asset.rgba8.begin(), asset.rgba8.end());

    result.bytes.reserve(common_prefix_size + tail.size());
    result.bytes.insert(result.bytes.end(), texture_magic.begin(), texture_magic.end());
    append_u32(result.bytes, texture_asset_format_version_v2);
    for (const std::uint8_t value : asset.stable_id) append_u8(result.bytes, value);
    append_u64(result.bytes, asset.source_fingerprint);
    append_u64(result.bytes, fingerprint(tail));
    result.bytes.insert(result.bytes.end(), tail.begin(), tail.end());
    return result;
}

namespace {

// One canonical layout parser serves span/full-file decoding and indexed
// streaming validation, so supported versions and descriptor bounds agree.
template<typename LayoutReader>
TextureAssetMetadataResult decode_texture_layout(LayoutReader& reader, const std::uint64_t file_bytes) {
    TextureAssetMetadataResult result;
    TextureAsset asset;
    std::uint64_t stored_payload_fingerprint = 0U;
    if (!reader.read_u32(asset.version)) {
        result.diagnostics = "Texture asset version is incomplete.";
        return result;
    }
    for (std::uint8_t& value : asset.stable_id) {
        if (!reader.read_u8(value)) {
            result.diagnostics = "Texture asset stable identity is incomplete.";
            return result;
        }
    }
    if (!reader.read_u64(asset.source_fingerprint) || !reader.read_u64(stored_payload_fingerprint)) {
        result.diagnostics = "Texture asset fingerprint metadata is incomplete.";
        return result;
    }
    if (!valid_texture_id(asset.stable_id) || asset.source_fingerprint == 0U) {
        result.diagnostics = "Texture asset identity or source fingerprint is invalid.";
        return result;
    }

    std::uint8_t color_space = 0U;
    if (asset.version == texture_asset_format_version_v1) {
        if (file_bytes < v1_header_size || !reader.read_u32(asset.width) ||
            !reader.read_u32(asset.height) || !reader.read_u8(color_space)) {
            result.diagnostics = "Texture v1 metadata is incomplete.";
            return result;
        }
        asset.color_space = static_cast<TextureColorSpace>(color_space);
        std::uint64_t expected = 0U;
        if (!valid_color_space(asset.color_space) ||
            !mip_payload_size(asset.width, asset.height, expected) || reader.remaining() != expected) {
            result.diagnostics = "Texture v1 metadata or payload size is invalid.";
            return result;
        }
        result.metadata = TextureAssetMetadata{std::move(asset),
            {file_bytes, v1_header_size, expected, stored_payload_fingerprint}};
        return result;
    }

    if (asset.version != texture_asset_format_version_v2 || file_bytes < v2_header_size) {
        result.diagnostics = "Texture asset version is unsupported.";
        return result;
    }

    std::uint32_t mip_count = 0U;
    std::uint32_t tile_count = 0U;
    if (!reader.read_u32(asset.width) || !reader.read_u32(asset.height) ||
        !reader.read_u8(color_space) || !reader.read_u32(mip_count) || !reader.read_u32(tile_count)) {
        result.diagnostics = "Texture v2 metadata is incomplete.";
        return result;
    }
    asset.color_space = static_cast<TextureColorSpace>(color_space);
    const std::uint32_t canonical_mips = expected_mip_count(asset.width, asset.height);
    std::uint64_t canonical_tiles = 0U;
    if (!valid_color_space(asset.color_space) || canonical_mips == 0U || mip_count != canonical_mips ||
        !expected_virtual_tile_count(asset.width, asset.height, canonical_mips, canonical_tiles) ||
        tile_count != canonical_tiles) {
        result.diagnostics = "Texture v2 mip or tile counts are invalid.";
        return result;
    }

    const std::uint64_t descriptor_bytes = static_cast<std::uint64_t>(mip_count) * mip_descriptor_size +
        static_cast<std::uint64_t>(tile_count) * tile_descriptor_size;
    if (descriptor_bytes > reader.remaining()) {
        result.diagnostics = "Texture v2 descriptors are truncated.";
        return result;
    }
    asset.mip_levels.reserve(mip_count);
    for (std::uint32_t mip_index = 0U; mip_index < mip_count; ++mip_index) {
        TextureMipLevel mip;
        if (!reader.read_u32(mip.width) || !reader.read_u32(mip.height) ||
            !reader.read_u64(mip.payload_offset) || !reader.read_u64(mip.payload_size) ||
            !reader.read_u32(mip.first_tile) || !reader.read_u32(mip.tile_count)) {
            result.diagnostics = "Texture v2 mip descriptors are incomplete.";
            return result;
        }
        asset.mip_levels.push_back(mip);
    }
    asset.virtual_tiles.reserve(tile_count);
    for (std::uint32_t tile_index = 0U; tile_index < tile_count; ++tile_index) {
        VirtualTextureTile tile;
        if (!reader.read_u32(tile.mip_level) || !reader.read_u32(tile.tile_x) ||
            !reader.read_u32(tile.tile_y) || !reader.read_u32(tile.width) ||
            !reader.read_u32(tile.height)) {
            result.diagnostics = "Texture v2 tile descriptors are incomplete.";
            return result;
        }
        asset.virtual_tiles.push_back(tile);
    }

    std::uint64_t expected_payload = 0U;
    for (const auto& mip : asset.mip_levels) {
        if (mip.payload_size > std::numeric_limits<std::uint64_t>::max() - expected_payload) {
            result.diagnostics = "Texture v2 payload size overflowed.";
            return result;
        }
        expected_payload += mip.payload_size;
    }
    if (expected_payload > std::numeric_limits<std::size_t>::max() || reader.remaining() != expected_payload) {
        result.diagnostics = "Texture v2 pixel payload size is invalid.";
        return result;
    }
    if (!validate_v2_layout(asset, expected_payload)) {
        result.diagnostics = "Texture v2 mip or tile layout is non-canonical.";
        return result;
    }

    result.metadata = TextureAssetMetadata{std::move(asset),
        {file_bytes, file_bytes - reader.remaining(), expected_payload, stored_payload_fingerprint}};
    return result;
}

[[nodiscard]] bool matching_layout(const TextureAsset& a, const TextureAsset& b) noexcept {
    return a.version == b.version && a.stable_id == b.stable_id &&
        a.source_fingerprint == b.source_fingerprint && a.width == b.width &&
        a.height == b.height && a.color_space == b.color_space &&
        a.mip_levels == b.mip_levels && a.virtual_tiles == b.virtual_tiles;
}

[[nodiscard]] std::uint64_t checksum_offset(const TextureAssetMetadata& metadata) noexcept {
    return metadata.layout.version == texture_asset_format_version_v1
        ? metadata.identity.payload_offset : common_prefix_size;
}

[[nodiscard]] const char* checksum_failure(const TextureAssetMetadata& metadata) noexcept {
    return metadata.layout.version == texture_asset_format_version_v1
        ? "Texture v1 pixel fingerprint does not match." : "Texture v2 content fingerprint does not match.";
}

TextureAssetDecodeResult decode_texture_asset_impl(
    const std::span<const std::byte> bytes,
    std::vector<std::byte>* const owned_file,
    TextureStartupMemoryLedger* const ledger,
    const TextureAsset* indexed_layout = nullptr,
    const TextureAssetFileIdentity* indexed_identity = nullptr
) {
    // A regular cooked file already owns the source. Reuse it once its checksum
    // has passed; span callers never relinquish ownership and must still copy.
    const auto take_pixels = [&](TextureAsset& asset, std::span<const std::byte> pixels) {
        const auto owned_capacity = ledger && owned_file ? owned_file->capacity() : 0U;
        const auto descriptors = ledger
            ? asset.mip_levels.capacity() * sizeof(TextureMipLevel) +
              asset.virtual_tiles.capacity() * sizeof(VirtualTextureTile)
            : 0U;

        // Tiny assets can have descriptors larger than their texels. Do not
        // hold an oversized vector for their entire time in the catalog.
        if (owned_file && owned_file->capacity() - pixels.size() <= pixels.size() / 256U) {
            // The vector owns the same allocation before and after the move.
            // Never report it simultaneously as encoded and decoded.
            if (ledger) ledger->observe_decode(owned_capacity, 0U, descriptors);
            const auto count = pixels.size();
            if (count) std::memmove(owned_file->data(), pixels.data(), count);
            owned_file->resize(count);
            asset.rgba8 = std::move(*owned_file);
            if (ledger) ledger->observe_decode(0U, asset.rgba8.capacity(), descriptors);
        } else {
            asset.rgba8.assign(pixels.begin(), pixels.end());
            if (ledger) ledger->observe_decode(owned_capacity, asset.rgba8.capacity(), descriptors);
        }
    };
    TextureAssetDecodeResult result;
    if (bytes.size() < common_prefix_size ||
        !std::equal(texture_magic.begin(), texture_magic.end(), bytes.begin())) {
        result.diagnostics = "Texture asset header is invalid.";
        return result;
    }
    Reader reader{bytes.subspan(texture_asset_magic_size)};
    auto parsed = decode_texture_layout(reader, bytes.size());
    if (!parsed) {
        result.diagnostics = std::move(parsed.diagnostics);
        return result;
    }
    auto& metadata = *parsed.metadata;
    if ((indexed_identity && metadata.identity != *indexed_identity) ||
        (indexed_layout && !matching_layout(metadata.layout, *indexed_layout))) {
        result.diagnostics = "Cooked texture identity or canonical layout changed since indexing.";
        return result;
    }
    if (fingerprint(bytes.subspan(static_cast<std::size_t>(checksum_offset(metadata)))) !=
        metadata.identity.content_fingerprint) {
        result.diagnostics = checksum_failure(metadata);
        return result;
    }
    const auto pixels = bytes.subspan(static_cast<std::size_t>(metadata.identity.payload_offset),
        static_cast<std::size_t>(metadata.identity.texel_bytes));
    take_pixels(metadata.layout, pixels);
    result.asset = std::move(metadata.layout);
    return result;
}

TextureAssetDecodeResult load_texture_asset_impl(
    const std::filesystem::path& path, TextureStartupMemoryLedger* const ledger,
    std::uint64_t* const input_bytes,
    const TextureAsset* indexed_layout = nullptr,
    const TextureAssetFileIdentity* indexed_identity = nullptr
) {
    if (input_bytes) *input_bytes = 0U;
    TextureAssetDecodeResult result;
    std::ifstream input{path, std::ios::binary};
    if (!input) {
        result.diagnostics = "Could not open cooked texture asset: " + path.string();
        return result;
    }
    input.seekg(0, std::ios::end);
    const std::streamoff length = input.tellg();
    std::vector<std::byte> raw;
    const auto decode_file = [&] {
        if (input_bytes) *input_bytes = raw.size();
        if (ledger) ledger->observe_decode(raw.capacity(), 0U, 0U);
        return decode_texture_asset_impl(raw, &raw, ledger, indexed_layout, indexed_identity);
    };
    if (indexed_identity && (length < 0 || static_cast<std::uint64_t>(length) != indexed_identity->file_bytes)) {
        result.diagnostics = "Cooked texture file extent changed since indexing.";
        return result;
    }
    if (length < 0) {
        // Nonseekable streams used to work, too. Read in bounded blocks
        // without growing the allocation beyond the cooked-format limit.
        input.clear();
        const auto limit = static_cast<std::size_t>(
            std::min<std::uintmax_t>(raw.max_size(), max_cooked_texture_file_bytes())
        );
        std::array<char, 16U * 1024U> chunk;
        while (input.read(chunk.data(), static_cast<std::streamsize>(chunk.size())) || input.eof()) {
            if (input.bad()) break;
            const auto count = static_cast<std::size_t>(input.gcount());
            if (count > limit - raw.size()) break;
            const auto next_size = raw.size() + count;
            if (next_size > raw.capacity()) {
                const auto grown = std::min(raw.capacity(), limit / 2U) * 2U;
                raw.reserve(std::max(grown, next_size));
            }
            const auto bytes = std::as_bytes(std::span{chunk}.first(count));
            raw.insert(raw.end(), bytes.begin(), bytes.end());
            if (input.eof()) return decode_file();
        }
        result.diagnostics = "Could not read cooked texture asset: " + path.string();
        return result;
    }
    const auto file_bytes = static_cast<std::uintmax_t>(length);
    if (file_bytes > max_cooked_texture_file_bytes() ||
        file_bytes > raw.max_size() ||
        file_bytes > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
        result.diagnostics = "Cooked texture asset file is too large: " + path.string();
        return result;
    }
    if (!input.seekg(0, std::ios::beg)) {
        result.diagnostics = "Could not read cooked texture asset: " + path.string();
        return result;
    }
    raw.resize(static_cast<std::size_t>(file_bytes));
    if ((!raw.empty() &&
         !input.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(file_bytes))) ||
        input.peek() != std::char_traits<char>::eof() || input.bad()) {
        result.diagnostics = "Could not read cooked texture asset: " + path.string();
        return result;
    }
    return decode_file();
}
} // namespace

TextureAssetMetadataResult load_texture_asset_metadata(const std::filesystem::path& path) {
    TextureAssetMetadataResult result;
    std::ifstream input{path, std::ios::binary | std::ios::ate};
    if (!input) {
        result.diagnostics = "Could not open indexed cooked texture: " + path.string();
        return result;
    }
    const auto extent = input.tellg();
    if (extent < static_cast<std::streamoff>(common_prefix_size) ||
        static_cast<std::uintmax_t>(extent) > max_cooked_texture_file_bytes() ||
        !input.seekg(0, std::ios::beg)) {
        result.diagnostics = "Indexed cooked texture file extent is invalid.";
        return result;
    }
    std::array<std::byte, texture_asset_magic_size> magic;
    if (!input.read(reinterpret_cast<char*>(magic.data()), static_cast<std::streamsize>(magic.size())) ||
        magic != texture_magic) {
        result.diagnostics = "Texture asset header is invalid.";
        return result;
    }
    const auto file_bytes = static_cast<std::uint64_t>(extent);
    FileLayoutReader reader{input, file_bytes - texture_asset_magic_size};
    auto parsed = decode_texture_layout(reader, file_bytes);
    if (!parsed) return parsed;

    const auto offset = checksum_offset(*parsed.metadata);
    if (!input.seekg(static_cast<std::streamoff>(offset), std::ios::beg)) {
        result.diagnostics = "Could not read indexed texture fingerprint range.";
        return result;
    }
    std::array<std::byte, 64U * 1024U> scratch;
    std::uint64_t remaining = file_bytes - offset;
    std::uint64_t hash = fnv_offset_basis;
    while (remaining != 0U) {
        const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(remaining, scratch.size()));
        if (!input.read(reinterpret_cast<char*>(scratch.data()), static_cast<std::streamsize>(count))) {
            result.diagnostics = "Indexed texture fingerprint range is truncated.";
            return result;
        }
        for (const auto byte : std::span<const std::byte>{scratch}.first(count)) {
            hash ^= std::to_integer<std::uint8_t>(byte);
            hash *= fnv_prime;
        }
        remaining -= count;
    }
    if (input.peek() != std::char_traits<char>::eof() || input.bad()) {
        result.diagnostics = "Indexed texture extent changed during validation.";
        return result;
    }
    if (hash != parsed.metadata->identity.content_fingerprint) {
        result.diagnostics = checksum_failure(*parsed.metadata);
        return result;
    }
    return parsed;
}

TextureAssetDecodeResult load_texture_asset_matching(
    const std::filesystem::path& path, const TextureAsset& layout,
    const TextureAssetFileIdentity& identity, TextureStartupMemoryLedger* ledger
) {
    return load_texture_asset_impl(path, ledger, nullptr, &layout, &identity);
}

TextureAssetDecodeResult decode_texture_asset(std::span<const std::byte> bytes) {
    return decode_texture_asset_impl(bytes, nullptr, nullptr);
}

TextureAssetDecodeResult load_texture_asset(const std::filesystem::path& path) {
    return load_texture_asset_impl(path, nullptr, nullptr);
}

TextureAssetDecodeResult load_texture_asset_observed(
    const std::filesystem::path& path, TextureStartupMemoryLedger& ledger, std::uint64_t& input_bytes
) {
    return load_texture_asset_impl(path, &ledger, &input_bytes);
}

} // namespace vice::render
