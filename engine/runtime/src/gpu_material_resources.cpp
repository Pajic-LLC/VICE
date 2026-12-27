#include "gpu_material_resources.hpp"
#include "material_pipeline.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <iterator>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace vice::runtime::detail {
namespace {

constexpr std::uint64_t virtual_texture_sampling_budget = 64ULL * 1024ULL * 1024ULL;
constexpr std::uint32_t virtual_texture_bootstrap_extent = 512U;
constexpr std::size_t virtual_texture_feedback_request_limit = 256U;
constexpr std::uint32_t virtual_table_width = 1024U;
constexpr std::uint32_t virtual_table_max_height = 16'384U;

void add_counter(std::uint64_t& counter, const std::uint64_t amount = 1U) noexcept {
    const auto limit = std::numeric_limits<std::uint64_t>::max();
    counter += std::min(amount, limit - counter);
}

void set_diagnostics(std::string* const diagnostics, std::string message) {
    if (diagnostics != nullptr) *diagnostics = std::move(message);
}

[[nodiscard]] render::SamplerDesc sampler_desc(
    const RuntimeGpuMaterialSampler& source
) noexcept {
    render::SamplerDesc desc;
    desc.min_filter = source.min_filter;
    desc.mag_filter = source.mag_filter;
    desc.mip_filter = source.mip_filter;
    desc.address_u = source.address_u;
    desc.address_v = source.address_v;
    desc.address_w = source.address_w;
    desc.max_anisotropy = source.max_anisotropy;
    desc.debug_name = "VICE Runtime indexed material sampler";
    return desc;
}

[[nodiscard]] RuntimeMaterialTextureChannel material_channel(
    const RuntimeGpuMaterialTextureChannel channel
) noexcept {
    switch (channel) {
    case RuntimeGpuMaterialTextureChannel::base_color:
        return RuntimeMaterialTextureChannel::base_color;
    case RuntimeGpuMaterialTextureChannel::normal:
        return RuntimeMaterialTextureChannel::normal;
    case RuntimeGpuMaterialTextureChannel::orm:
        return RuntimeMaterialTextureChannel::orm;
    case RuntimeGpuMaterialTextureChannel::emissive:
        return RuntimeMaterialTextureChannel::emissive;
    case RuntimeGpuMaterialTextureChannel::optical_orm:
        return RuntimeMaterialTextureChannel::optical_orm;
    }
    return RuntimeMaterialTextureChannel::base_color;
}

[[nodiscard]] bool resource_less(
    const world::ResourceId left,
    const world::ResourceId right
) noexcept {
    const auto left_bytes = left.value.bytes();
    const auto right_bytes = right.value.bytes();
    return std::lexicographical_compare(
        left_bytes.begin(), left_bytes.end(), right_bytes.begin(), right_bytes.end()
    );
}

[[nodiscard]] bool key_less(
    const RuntimeVirtualTextureTileKey& left,
    const RuntimeVirtualTextureTileKey& right
) noexcept {
    if (left.texture != right.texture) return resource_less(left.texture, right.texture);
    return std::tie(left.mip_level, left.tile_y, left.tile_x) <
        std::tie(right.mip_level, right.tile_y, right.tile_x);
}

[[nodiscard]] bool refinement_priority_less(
    const RuntimeVirtualTextureTileKey& left,
    const RuntimeVirtualTextureTileKey& right
) noexcept {
    if (left.mip_level != right.mip_level) return left.mip_level > right.mip_level;
    if (left.texture != right.texture) return resource_less(left.texture, right.texture);
    return std::tie(left.tile_y, left.tile_x) < std::tie(right.tile_y, right.tile_x);
}

[[nodiscard]] bool same_material_record(
    const RuntimeGpuMaterialRecord& a, const RuntimeGpuMaterialRecord& b
) noexcept {
    return std::equal(std::begin(a.base_color), std::end(a.base_color), std::begin(b.base_color)) &&
        std::equal(std::begin(a.emissive_color), std::end(a.emissive_color), std::begin(b.emissive_color)) &&
        a.metallic == b.metallic && a.roughness == b.roughness &&
        a.normal_scale == b.normal_scale && a.emissive_intensity == b.emissive_intensity &&
        a.base_color_texture == b.base_color_texture && a.normal_texture == b.normal_texture &&
        a.orm_texture == b.orm_texture && a.emissive_texture == b.emissive_texture &&
        a.sampler == b.sampler &&
        std::equal(std::begin(a.reserved), std::end(a.reserved), std::begin(b.reserved));
}

[[nodiscard]] bool same_conventional_plan(
    const RuntimeGpuMaterialTablePlan& a, const RuntimeGpuMaterialTablePlan& b
) noexcept {
    return a.material_ids == b.material_ids && a.texture_ids == b.texture_ids &&
        a.texture_channels == b.texture_channels && a.samplers == b.samplers &&
        a.records.size() == b.records.size() &&
        std::equal(a.records.begin(), a.records.end(), b.records.begin(), same_material_record);
}

template <typename TextureResolver>
[[nodiscard]] bool resolve_conventional_textures(
    const RuntimeGpuMaterialTablePlan& plan,
    TextureResolver&& resolve_texture,
    std::vector<render::Texture*>& next_textures,
    std::string* const diagnostics
) {
    if (!plan.texture_channels.empty() && plan.texture_channels.size() != plan.texture_ids.size()) {
        set_diagnostics(diagnostics, "Runtime GPU material texture semantic table is misaligned.");
        return false;
    }
    next_textures.clear();
    next_textures.reserve(plan.texture_ids.size());
    for (std::size_t index = 0U; index < plan.texture_ids.size(); ++index) {
        const world::ResourceId resource_id = plan.texture_ids[index];
        const RuntimeGpuMaterialTextureChannel channel = plan.texture_channels.empty()
            ? RuntimeGpuMaterialTextureChannel::base_color
            : plan.texture_channels[index];
        render::Texture* const texture = resolve_texture(resource_id, channel);
        if (texture == nullptr) {
            set_diagnostics(diagnostics, "Runtime GPU material resource table could not resolve texture `" +
                resource_id.value.to_string() + "`.");
            return false;
        }
        next_textures.push_back(texture);
    }
    return true;
}

template <typename TextureResolver>
[[nodiscard]] bool build_resources(
    render::Device& device,
    const RuntimeGpuMaterialTablePlan& plan,
    TextureResolver&& resolve_texture,
    std::vector<render::Texture*>& textures,
    std::vector<std::unique_ptr<render::Sampler>>& owned_samplers,
    std::vector<render::Sampler*>& samplers,
    std::string* const diagnostics
) {
    std::vector<render::Texture*> next_textures;
    if (!resolve_conventional_textures(plan, std::forward<TextureResolver>(resolve_texture),
            next_textures, diagnostics)) return false;

    std::vector<std::unique_ptr<render::Sampler>> next_owned_samplers;
    std::vector<render::Sampler*> next_samplers;
    next_owned_samplers.reserve(plan.samplers.size());
    next_samplers.reserve(plan.samplers.size());
    for (const RuntimeGpuMaterialSampler& source : plan.samplers) {
        const render::SamplerDesc desc = sampler_desc(source);
        if (!render::is_valid(desc)) {
            set_diagnostics(
                diagnostics,
                "Runtime GPU material resource table rejected an invalid sampler descriptor."
            );
            return false;
        }
        auto sampler = device.create_sampler(desc);
        if (!sampler) {
            set_diagnostics(
                diagnostics,
                "Runtime GPU material resource table could not create an indexed material sampler."
            );
            return false;
        }
        next_samplers.push_back(sampler.get());
        next_owned_samplers.push_back(std::move(sampler));
    }

    textures = std::move(next_textures);
    owned_samplers = std::move(next_owned_samplers);
    samplers = std::move(next_samplers);
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

[[nodiscard]] bool virtual_tagged(const std::uint32_t index) noexcept {
    return index != runtime_gpu_resource_unassigned &&
        (index & runtime_gpu_virtual_texture_flag) != 0U;
}

[[nodiscard]] bool record_uses_virtual_texture(const RuntimeGpuMaterialRecord& record) noexcept {
    return virtual_tagged(record.base_color_texture) ||
        virtual_tagged(record.normal_texture) ||
        virtual_tagged(record.orm_texture) ||
        virtual_tagged(record.emissive_texture);
}

[[nodiscard]] std::vector<world::ResourceId> virtual_candidate_textures(
    const RuntimeGpuMaterialTablePlan& plan,
    const CookedTextureCatalog& catalog
) {
    std::vector<bool> used_slots(plan.texture_ids.size(), false);
    const auto mark = [&](const std::uint32_t index) {
        if (index != runtime_gpu_resource_unassigned && index < used_slots.size()) used_slots[index] = true;
    };
    for (const auto& record : plan.records) {
        if (record.sampler == runtime_gpu_resource_unassigned || record.sampler >= plan.samplers.size()) continue;
        const auto& sampler = plan.samplers[record.sampler];
        if (sampler.address_u != render::AddressMode::repeat ||
            sampler.address_v != render::AddressMode::repeat) {
            continue;
        }
        mark(record.base_color_texture);
        mark(record.normal_texture);
        mark(record.orm_texture);
        mark(record.emissive_texture);
    }

    std::vector<world::ResourceId> result;
    for (std::size_t slot = 0U; slot < used_slots.size(); ++slot) {
        if (!used_slots[slot]) continue;
        const auto texture = plan.texture_ids[slot];
        const auto* const record = catalog.find(texture);
        if (record == nullptr || record->asset.version != render::texture_asset_format_version_v2 ||
            record->path.empty() || record->asset.mip_levels.empty() || record->asset.virtual_tiles.empty()) {
            continue;
        }
        auto archive_path = record->path;
        archive_path.replace_extension(".vtilec");
        std::error_code error;
        if (!std::filesystem::is_regular_file(archive_path, error) || error) continue;
        result.push_back(texture);
    }
    std::sort(result.begin(), result.end(), resource_less);
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

[[nodiscard]] std::optional<std::uint64_t> tile_bytes(
    const CookedTextureCatalog& catalog,
    const RuntimeVirtualTextureTileKey& key
) noexcept {
    const auto* const record = catalog.find(key.texture);
    if (record == nullptr || key.mip_level >= record->asset.mip_levels.size()) return std::nullopt;
    const auto& mip = record->asset.mip_levels[key.mip_level];
    const std::uint64_t end = static_cast<std::uint64_t>(mip.first_tile) + mip.tile_count;
    if (end > record->asset.virtual_tiles.size()) return std::nullopt;
    for (std::uint64_t index = mip.first_tile; index < end; ++index) {
        const auto& tile = record->asset.virtual_tiles[static_cast<std::size_t>(index)];
        if (tile.mip_level == key.mip_level && tile.tile_x == key.tile_x && tile.tile_y == key.tile_y) {
            const std::uint64_t pixels = static_cast<std::uint64_t>(tile.width) * tile.height;
            if (pixels > std::numeric_limits<std::uint64_t>::max() / 4U) return std::nullopt;
            return pixels * 4U;
        }
    }
    return std::nullopt;
}

struct FeedbackAdmission {
    std::vector<RuntimeVirtualTextureTileKey> requests;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept { return diagnostics.empty(); }
};

[[nodiscard]] FeedbackAdmission admit_feedback_requests(
    const CookedTextureCatalog& catalog,
    const std::span<const world::ResourceId> candidates,
    const std::span<const RuntimeVirtualTextureTileKey> bootstrap,
    const std::span<const RuntimeVirtualTextureTileKey> feedback,
    const std::uint64_t budget_bytes
) {
    FeedbackAdmission result;
    result.requests.assign(bootstrap.begin(), bootstrap.end());
    std::uint64_t requested_bytes = 0U;
    for (const auto& key : result.requests) {
        const auto bytes = tile_bytes(catalog, key);
        if (!bytes.has_value() || requested_bytes > budget_bytes - std::min(*bytes, budget_bytes)) {
            result.diagnostics = "Runtime virtual texture bootstrap set exceeds its residency budget.";
            result.requests.clear();
            return result;
        }
        requested_bytes += *bytes;
        if (requested_bytes > budget_bytes) {
            result.diagnostics = "Runtime virtual texture bootstrap set exceeds its residency budget.";
            result.requests.clear();
            return result;
        }
    }

    std::vector<RuntimeVirtualTextureTileKey> refinements;
    refinements.reserve(feedback.size());
    for (const auto& key : feedback) {
        if (!key.texture.valid() ||
            !std::binary_search(candidates.begin(), candidates.end(), key.texture, resource_less)) {
            continue;
        }
        refinements.push_back(key);
    }
    std::sort(refinements.begin(), refinements.end(), key_less);
    refinements.erase(std::unique(refinements.begin(), refinements.end()), refinements.end());
    std::sort(refinements.begin(), refinements.end(), refinement_priority_less);

    std::size_t admitted = 0U;
    for (const auto& key : refinements) {
        if (admitted >= virtual_texture_feedback_request_limit) break;
        if (std::binary_search(result.requests.begin(), result.requests.end(), key, key_less)) continue;
        const auto bytes = tile_bytes(catalog, key);
        if (!bytes.has_value()) {
            result.diagnostics = "Runtime virtual texture feedback references an unknown canonical tile.";
            result.requests.clear();
            return result;
        }
        if (*bytes > budget_bytes || requested_bytes > budget_bytes - *bytes) continue;
        result.requests.push_back(key);
        requested_bytes += *bytes;
        ++admitted;
        std::sort(result.requests.begin(), result.requests.end(), key_less);
    }
    result.requests.erase(std::unique(result.requests.begin(), result.requests.end()), result.requests.end());
    return result;
}

[[nodiscard]] std::unique_ptr<render::Texture> create_uint_table_texture(
    render::Device& device,
    const std::span<const std::uint32_t> words,
    const std::string_view debug_name
) {
    if (words.empty()) return nullptr;
    const std::uint64_t height64 =
        (static_cast<std::uint64_t>(words.size()) + virtual_table_width - 1U) /
        virtual_table_width;
    if (height64 == 0U || height64 > virtual_table_max_height) return nullptr;
    const auto height = static_cast<std::uint32_t>(height64);
    const std::uint64_t texel_count = static_cast<std::uint64_t>(virtual_table_width) * height;
    if (texel_count > std::numeric_limits<std::size_t>::max() / 4U) return nullptr;
    std::vector<std::byte> bytes(static_cast<std::size_t>(texel_count * 4U), std::byte{0U});
    for (std::size_t index = 0U; index < words.size(); ++index) {
        const std::uint32_t value = words[index];
        const std::size_t offset = index * 4U;
        bytes[offset + 0U] = static_cast<std::byte>(value & 0xFFU);
        bytes[offset + 1U] = static_cast<std::byte>((value >> 8U) & 0xFFU);
        bytes[offset + 2U] = static_cast<std::byte>((value >> 16U) & 0xFFU);
        bytes[offset + 3U] = static_cast<std::byte>((value >> 24U) & 0xFFU);
    }

    render::TextureDesc desc;
    desc.dimension = render::TextureDimension::d2;
    desc.width = virtual_table_width;
    desc.height = height;
    desc.depth = 1U;
    desc.mip_levels = 1U;
    desc.array_layers = 1U;
    desc.sample_count = 1U;
    desc.format = render::TextureFormat::rgba8_unorm;
    desc.usage = render::TextureUsage::sampled | render::TextureUsage::copy_destination;
    desc.debug_name = debug_name;
    auto texture = device.create_texture(desc);
    if (!texture || !texture->write_2d(bytes, static_cast<std::uint64_t>(virtual_table_width) * 4U, 0U)) {
        return nullptr;
    }
    return texture;
}

struct VirtualBindingBuild {
    std::vector<RuntimeGpuMaterialRecord> records;
    std::vector<render::Texture*> textures;
    RuntimeVirtualTextureSamplingPlan sampling;
    std::unique_ptr<render::Texture> descriptors;
    std::unique_ptr<render::Texture> pages;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept { return diagnostics.empty(); }
};

[[nodiscard]] VirtualBindingBuild build_virtual_bindings(
    render::Device& device,
    const RuntimeGpuMaterialTablePlan& conventional_plan,
    const CookedTextureCatalog& catalog,
    const RuntimeVirtualTextureResidentPool& resident_pool,
    const std::span<const world::ResourceId> candidates,
    const std::span<render::Texture* const> conventional_textures
) {
    VirtualBindingBuild result;
    result.sampling = build_runtime_virtual_texture_sampling_plan(catalog, resident_pool, candidates);
    if (!result.sampling) {
        result.diagnostics = result.sampling.diagnostics;
        return result;
    }

    RuntimeGpuMaterialTablePlan tagged_plan = conventional_plan;
    if (!apply_runtime_virtual_texture_sampling(tagged_plan, result.sampling, &result.diagnostics)) {
        return result;
    }

    const std::uint64_t conventional_count = conventional_textures.size();
    const std::uint64_t physical_count = result.sampling.physical_textures.size();
    if (conventional_count + physical_count + 2U > std::numeric_limits<std::uint32_t>::max()) {
        result.diagnostics = "Runtime virtual texture descriptor table exceeds the bindless index contract.";
        return result;
    }
    const auto descriptor_slot = static_cast<std::uint32_t>(conventional_count + physical_count);
    const auto page_slot = descriptor_slot + 1U;

    std::vector<std::uint32_t> descriptor_words;
    descriptor_words.reserve(result.sampling.textures.size() * 4U);
    for (const auto& descriptor : result.sampling.textures) {
        descriptor_words.push_back(descriptor.width);
        descriptor_words.push_back(descriptor.height);
        descriptor_words.push_back(descriptor.mip_count);
        descriptor_words.push_back(descriptor.first_page);
    }
    std::vector<std::uint32_t> page_words;
    page_words.reserve(result.sampling.pages.size() * 4U);
    for (const auto& page : result.sampling.pages) {
        if (page.physical_slot == runtime_virtual_texture_invalid_index ||
            conventional_count + page.physical_slot > std::numeric_limits<std::uint32_t>::max()) {
            result.diagnostics = "Runtime virtual texture page references an invalid physical slot.";
            return result;
        }
        page_words.push_back(static_cast<std::uint32_t>(conventional_count + page.physical_slot));
        page_words.push_back(page.resolved_mip);
        page_words.push_back(page.resolved_tile_x);
        page_words.push_back(page.resolved_tile_y);
    }

    result.descriptors = create_uint_table_texture(
        device, descriptor_words, "VICE Runtime virtual texture descriptors"
    );
    result.pages = create_uint_table_texture(
        device, page_words, "VICE Runtime virtual texture page table"
    );
    if (!result.descriptors || !result.pages) {
        result.diagnostics = "VICE Runtime could not create virtual texture descriptor/page tables.";
        return result;
    }

    for (auto& record : tagged_plan.records) {
        if (!record_uses_virtual_texture(record)) continue;
        record.reserved[0] = descriptor_slot;
        record.reserved[1] = page_slot;
    }

    result.textures.assign(conventional_textures.begin(), conventional_textures.end());
    result.textures.insert(
        result.textures.end(),
        result.sampling.physical_textures.begin(),
        result.sampling.physical_textures.end()
    );
    result.textures.push_back(result.descriptors.get());
    result.textures.push_back(result.pages.get());
    result.records = std::move(tagged_plan.records);
    return result;
}

} // namespace

RuntimeVirtualTextureBootstrapPlan plan_runtime_virtual_texture_bootstrap(
    const CookedTextureCatalog& catalog,
    const std::span<const world::ResourceId> candidates,
    const std::uint64_t budget_bytes,
    const std::uint32_t preferred_extent
) {
    RuntimeVirtualTextureBootstrapPlan result;
    std::vector<world::ResourceId> unique(candidates.begin(), candidates.end());
    std::sort(unique.begin(), unique.end(), resource_less);
    unique.erase(std::unique(unique.begin(), unique.end()), unique.end());

    struct TextureTail {
        const CookedTextureRecord* record = nullptr;
        std::vector<std::uint64_t> bytes;
    };
    std::vector<TextureTail> admitted;
    std::uint64_t root_bytes = 0U;
    for (const auto id : unique) {
        const auto* const record = catalog.find(id);
        if (record == nullptr || record->asset.version != render::texture_asset_format_version_v2 ||
            record->asset.mip_levels.empty()) {
            result.conventional_fallbacks.push_back(id);
            continue;
        }

        // The catalog already validates the canonical layout. Retain explicit
        // bounds and byte checks here so no incomplete mip tail can be tagged.
        const auto& asset = record->asset;
        TextureTail tail{.record = record, .bytes = std::vector<std::uint64_t>(asset.mip_levels.size())};
        bool valid = true;
        std::uint64_t bytes = 0U;
        for (std::size_t i = asset.mip_levels.size(); i > 0U; --i) {
            const auto& mip = asset.mip_levels[i - 1U];
            const std::uint64_t end = static_cast<std::uint64_t>(mip.first_tile) + mip.tile_count;
            if (mip.tile_count == 0U || end > asset.virtual_tiles.size() ||
                mip.payload_size == 0U || mip.payload_size > std::numeric_limits<std::uint64_t>::max() - bytes) {
                valid = false;
                break;
            }
            bytes += mip.payload_size;
            tail.bytes[i - 1U] = bytes;
        }
        const auto& terminal = asset.mip_levels.back();
        if (!valid || terminal.width != 1U || terminal.height != 1U || terminal.tile_count != 1U ||
            terminal.payload_size != 4U || terminal.first_tile >= asset.virtual_tiles.size()) {
            result.conventional_fallbacks.push_back(id);
            continue;
        }
        const auto& root = asset.virtual_tiles[terminal.first_tile];
        if (root.mip_level != asset.mip_levels.size() - 1U || root.tile_x != 0U || root.tile_y != 0U ||
            root.width != 1U || root.height != 1U || tail.bytes.back() > budget_bytes - root_bytes) {
            result.conventional_fallbacks.push_back(id);
            continue;
        }
        root_bytes += tail.bytes.back();
        result.textures.push_back(id);
        admitted.push_back(std::move(tail));
    }
    if (admitted.empty()) return result;

    // Reserve all admitted terminal tiles before upgrading any texture.
    // Choose a shared mip extent, leaving one quarter of the fixed pool
    // available for feedback-driven nearby refinements whenever possible.
    // Never discard an otherwise affordable root merely for this soft reserve.
    const std::uint64_t bootstrap_budget = std::max(root_bytes, budget_bytes - budget_bytes / 4U);
    std::uint32_t extent = std::max(preferred_extent, 1U);
    const auto first_for_extent = [](const TextureTail& tail, const std::uint32_t max_extent) {
        const auto& levels = tail.record->asset.mip_levels;
        std::size_t first = 0U;
        while (first + 1U < levels.size() &&
            (levels[first].width > max_extent || levels[first].height > max_extent)) {
            ++first;
        }
        return first;
    };
    for (;;) {
        std::uint64_t bytes = 0U;
        bool fits = true;
        for (const auto& tail : admitted) {
            const auto requested = tail.bytes[first_for_extent(tail, extent)];
            if (requested > bootstrap_budget - bytes) {
                fits = false;
                break;
            }
            bytes += requested;
        }
        if (fits) {
            result.requested_bytes = bytes;
            result.maximum_extent = extent;
            break;
        }
        // At extent one only the previously admitted roots remain.
        extent = std::max(extent / 2U, 1U);
    }

    for (const auto& tail : admitted) {
        const auto& asset = tail.record->asset;
        for (std::size_t level = first_for_extent(tail, extent); level < asset.mip_levels.size(); ++level) {
            const auto& mip = asset.mip_levels[level];
            const auto end = static_cast<std::uint64_t>(mip.first_tile) + mip.tile_count;
            for (std::uint64_t index = mip.first_tile; index < end; ++index) {
                const auto& tile = asset.virtual_tiles[static_cast<std::size_t>(index)];
                result.requests.push_back(RuntimeVirtualTextureTileKey{
                    .texture = tail.record->resource_id,
                    .mip_level = tile.mip_level,
                    .tile_x = tile.tile_x,
                    .tile_y = tile.tile_y,
                });
            }
        }
    }
    std::sort(result.requests.begin(), result.requests.end(), key_less);
    return result;
}

void RuntimeGpuMaterialResourceTable::clear() noexcept {
    textures_.clear();
    samplers_.clear();
    owned_samplers_.clear();
    material_records_.clear();
    conventional_texture_count_ = 0U;
    conventional_plan_ = {};
    content_generation_.reset();
    material_library_ = nullptr;
    conventional_refresh_available_ = false;
    virtual_candidate_textures_.clear();
    virtual_bootstrap_requests_.clear();
    virtual_texture_descriptors_.reset();
    virtual_texture_pages_.reset();
    virtual_sampling_plan_ = {};
    virtual_resident_pool_.reset();
    cache_telemetry_.virtual_resident_tiles = 0U;
    cache_telemetry_.virtual_resident_logical_bytes = 0U;
    cache_telemetry_.virtual_pool_budget_bytes = 0U;
    cache_telemetry_.virtual_last_staging_peak_logical_bytes = 0U;
}

void RuntimeGpuMaterialResourceTable::record_pool_update(
    const RuntimeVirtualTextureResidentPoolUpdateResult& update
) noexcept {
    add_counter(cache_telemetry_.virtual_committed_tile_uploads, update.loaded);
    add_counter(cache_telemetry_.virtual_lru_evictions, update.evicted);
}

void RuntimeGpuMaterialResourceTable::record_retained_pool(
    const RuntimeVirtualTextureResidentPoolUpdateResult& update
) noexcept {
    cache_telemetry_.virtual_resident_tiles = virtual_resident_pool_->tiles().size();
    cache_telemetry_.virtual_resident_logical_bytes = update.committed_resident_logical_bytes;
    cache_telemetry_.virtual_pool_budget_bytes = virtual_resident_pool_->budget_bytes();
    cache_telemetry_.virtual_last_staging_peak_logical_bytes = update.successful_staging_peak_logical_bytes;
}

bool RuntimeGpuMaterialResourceTable::initialize(
    render::Device& device,
    const RuntimeGpuMaterialTablePlan& plan,
    const RuntimeTextureLibrary& texture_library,
    std::string* const diagnostics
) {
    clear();
    material_records_ = plan.records;
    if (!build_resources(
            device,
            plan,
            [&](const world::ResourceId resource_id, const RuntimeGpuMaterialTextureChannel channel) {
                return texture_library.resolve(resource_id, material_channel(channel));
            },
            textures_,
            owned_samplers_,
            samplers_,
            diagnostics
        )) {
        return false;
    }
    conventional_texture_count_ = textures_.size();
    add_counter(cache_telemetry_.full_table_initializations);
    return true;
}

bool RuntimeGpuMaterialResourceTable::initialize(
    render::Device& device,
    const RuntimeGpuMaterialTablePlan& plan,
    const RuntimeMaterialLibrary& material_library,
    std::string* const diagnostics
) {
    clear();
    const auto generation = material_library.content_generation();
    if (!generation || generation->device != &device) {
        set_diagnostics(diagnostics, "GPU material resource table has no initialized content for this device.");
        return false;
    }
    material_records_ = plan.records;
    if (!build_resources(
            device,
            plan,
            [&](const world::ResourceId resource_id, const RuntimeGpuMaterialTextureChannel channel) {
                return material_library.resolve_texture(resource_id, material_channel(channel));
            },
            textures_,
            owned_samplers_,
            samplers_,
            diagnostics
        )) {
        return false;
    }
    conventional_texture_count_ = textures_.size();
    add_counter(cache_telemetry_.full_table_initializations);
    // Keep the complete untagged immutable plan for an exact refresh guard;
    // virtual-tagged material records are separate and never used as a source.
    conventional_plan_ = plan;
    material_library_ = &material_library;
    content_generation_ = generation;
    const auto candidates = virtual_candidate_textures(plan, material_library.texture_catalog());
    auto bootstrap = plan_runtime_virtual_texture_bootstrap(
        material_library.texture_catalog(), candidates,
        virtual_texture_sampling_budget, virtual_texture_bootstrap_extent
    );
    // Unadmitted candidates keep their existing conventional binding. All
    // tagged candidates have a complete resident authored parent tail.
    virtual_candidate_textures_ = std::move(bootstrap.textures);
    virtual_bootstrap_requests_ = std::move(bootstrap.requests);
    if (virtual_bootstrap_requests_.empty()) {
        conventional_refresh_available_ = true;
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    auto next_pool = std::make_unique<RuntimeVirtualTextureResidentPool>(virtual_texture_sampling_budget);
    const auto update = next_pool->update(
        device, material_library.texture_catalog(), virtual_bootstrap_requests_
    );
    if (!update) {
        virtual_candidate_textures_.clear();
        virtual_bootstrap_requests_.clear();
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }
    record_pool_update(update);
    const auto conventional = std::span<render::Texture* const>{
        textures_.data(), conventional_texture_count_
    };
    auto bindings = build_virtual_bindings(
        device,
        plan,
        material_library.texture_catalog(),
        *next_pool,
        virtual_candidate_textures_,
        conventional
    );
    if (!bindings) {
        virtual_candidate_textures_.clear();
        virtual_bootstrap_requests_.clear();
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    material_records_ = std::move(bindings.records);
    textures_ = std::move(bindings.textures);
    virtual_sampling_plan_ = std::move(bindings.sampling);
    virtual_texture_descriptors_ = std::move(bindings.descriptors);
    virtual_texture_pages_ = std::move(bindings.pages);
    virtual_resident_pool_ = std::move(next_pool);
    record_retained_pool(update);
    add_counter(cache_telemetry_.virtual_binding_rebuilds);
    conventional_refresh_available_ = true;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeGpuMaterialResourceTable::refresh(
    render::Device& device,
    const RuntimeGpuMaterialTablePlan& plan,
    const RuntimeMaterialLibrary& material_library,
    std::string* const diagnostics
) {
    const auto generation = material_library.content_generation();
    if (!conventional_refresh_available_ || !generation ||
        generation->device != &device || generation != content_generation_ ||
        &material_library != material_library_ ||
        !same_conventional_plan(conventional_plan_, plan) ||
        conventional_texture_count_ != plan.texture_ids.size() ||
        conventional_texture_count_ > textures_.size()) {
        return initialize(device, plan, material_library, diagnostics);
    }

    std::vector<render::Texture*> rebound;
    if (!resolve_conventional_textures(plan,
            [&](const world::ResourceId resource_id, const RuntimeGpuMaterialTextureChannel channel) {
                return material_library.resolve_texture(resource_id, material_channel(channel));
            }, rebound, diagnostics)) return false;

    // Slot numbering is fixed: [conventional prefix][resident physical tiles]
    // [descriptor table][page table]. Conventional eviction can invalidate
    // old prefix pointers, so replace them without dereferencing them. The
    // tagged records, samplers, pool, refined tiles and page bindings still
    // describe exactly the same immutable catalog and slot numbering.
    std::copy(rebound.begin(), rebound.end(), textures_.begin());
    add_counter(cache_telemetry_.conventional_prefix_refreshes);
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeGpuMaterialResourceTable::apply_virtual_texture_feedback(
    render::Device& device,
    const RuntimeGpuMaterialTablePlan& plan,
    const RuntimeMaterialLibrary& material_library,
    const std::span<const RuntimeVirtualTextureTileKey> requests,
    std::string* const diagnostics
) {
    if (requests.empty() || virtual_resident_pool_ == nullptr ||
        virtual_candidate_textures_.empty() || conventional_texture_count_ > textures_.size()) {
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    const auto generation = material_library.content_generation();
    if (!generation || generation->device != &device || generation != content_generation_ ||
        &material_library != material_library_ || !same_conventional_plan(conventional_plan_, plan)) {
        conventional_refresh_available_ = false;
        set_diagnostics(diagnostics, "Runtime virtual texture feedback content changed before refresh.");
        return false;
    }
    const auto admitted = admit_feedback_requests(
        material_library.texture_catalog(),
        virtual_candidate_textures_,
        virtual_bootstrap_requests_,
        requests,
        virtual_resident_pool_->budget_bytes()
    );
    if (!admitted) {
        set_diagnostics(diagnostics, admitted.diagnostics);
        return false;
    }
    const auto update = virtual_resident_pool_->update(
        device,
        material_library.texture_catalog(),
        admitted.requests
    );
    if (!update) {
        conventional_refresh_available_ = false;
        set_diagnostics(diagnostics, update.diagnostics);
        return false;
    }
    record_pool_update(update);
    record_retained_pool(update);
    if (update.loaded == 0U && update.evicted == 0U) {
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    const auto conventional = std::span<render::Texture* const>{
        textures_.data(), conventional_texture_count_
    };
    auto bindings = build_virtual_bindings(
        device,
        plan,
        material_library.texture_catalog(),
        *virtual_resident_pool_,
        virtual_candidate_textures_,
        conventional
    );
    if (!bindings) {
        conventional_refresh_available_ = false;
        textures_.resize(conventional_texture_count_);
        material_records_ = plan.records;
        virtual_sampling_plan_ = {};
        virtual_texture_descriptors_.reset();
        virtual_texture_pages_.reset();
        set_diagnostics(
            diagnostics,
            "Runtime virtual texture feedback residency changed, but page-table rebuild failed closed: " +
                bindings.diagnostics
        );
        return false;
    }

    material_records_ = std::move(bindings.records);
    textures_ = std::move(bindings.textures);
    virtual_sampling_plan_ = std::move(bindings.sampling);
    virtual_texture_descriptors_ = std::move(bindings.descriptors);
    virtual_texture_pages_ = std::move(bindings.pages);
    add_counter(cache_telemetry_.virtual_binding_rebuilds);
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

RuntimeGpuMaterialResourceTableView RuntimeGpuMaterialResourceTable::view() const noexcept {
    return RuntimeGpuMaterialResourceTableView{
        .textures = textures_,
        .samplers = samplers_,
    };
}

std::span<const RuntimeGpuMaterialRecord> RuntimeGpuMaterialResourceTable::material_records() const noexcept {
    return material_records_;
}

const RuntimeVirtualTextureSamplingPlan&
RuntimeGpuMaterialResourceTable::virtual_sampling_plan() const noexcept {
    return virtual_sampling_plan_;
}

} // namespace vice::runtime::detail
