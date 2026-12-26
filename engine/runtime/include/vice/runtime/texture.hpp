#pragma once

#include <vice/render/texture_asset.hpp>
#include <vice/world/resource.hpp>

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vice::runtime {

struct CookedTextureRecord {
    world::ResourceId resource_id{};
    std::filesystem::path path;
    render::TextureAsset asset;
    // Present only for an explicitly indexed (no CPU texel payload) catalog.
    std::optional<render::TextureAssetFileIdentity> indexed_identity{};

    [[nodiscard]] std::uint64_t texel_bytes() const noexcept {
        return indexed_identity ? indexed_identity->texel_bytes :
            static_cast<std::uint64_t>(asset.rgba8.size());
    }
    // V2 mips are canonical and packed consecutively. Charge the exact
    // authored tail, conservatively including NPOT hardware resampling.
    [[nodiscard]] std::optional<std::uint64_t> mip_tail_bytes(std::uint32_t first_mip) const noexcept {
        const auto full = texel_bytes();
        if (asset.version == render::texture_asset_format_version_v1) {
            if (first_mip == 0U && full != 0U) return full;
            return std::nullopt;
        }
        if (asset.version != render::texture_asset_format_version_v2 ||
            first_mip >= asset.mip_levels.size()) return std::nullopt;
        const auto offset = asset.mip_levels[first_mip].payload_offset;
        if (offset >= full) return std::nullopt;
        return full - offset;
    }
};

struct RuntimeTextureResidencyRequest {
    world::ResourceId resource{};
    std::uint32_t first_mip = 0U;
    friend bool operator==(const RuntimeTextureResidencyRequest&, const RuntimeTextureResidencyRequest&) = default;
};

class CookedTextureCatalog final {
public:
    [[nodiscard]] bool load(const std::filesystem::path& content_root);
    [[nodiscard]] bool load_observed(
        const std::filesystem::path& content_root, render::TextureStartupMemoryLedger& ledger
    );
    // Runtime-only lightweight path: fully validate every cooked file while
    // retaining only canonical metadata. Existing load() remains eager.
    [[nodiscard]] bool load_indexed(
        const std::filesystem::path& content_root,
        render::TextureStartupMemoryLedger* ledger = nullptr
    );
    [[nodiscard]] render::TextureAssetDecodeResult load_indexed_payload(
        world::ResourceId resource_id, render::TextureStartupMemoryLedger* ledger = nullptr
    ) const;
    [[nodiscard]] const CookedTextureRecord* find(world::ResourceId resource_id) const noexcept;
    [[nodiscard]] std::span<const CookedTextureRecord> records() const noexcept;
    [[nodiscard]] const std::string& diagnostics() const noexcept;

private:
    [[nodiscard]] bool load_impl(
        const std::filesystem::path& content_root, render::TextureStartupMemoryLedger* ledger, bool indexed
    );
    std::vector<CookedTextureRecord> records_;
    std::string diagnostics_;
};

} // namespace vice::runtime
