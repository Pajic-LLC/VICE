#include "texture_pipeline.hpp"

#include <vice/render/texture_startup_memory_ledger.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string_view>
#include <filesystem>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace vice::runtime {

bool CookedTextureCatalog::load(const std::filesystem::path& content_root) {
    return load_impl(content_root, nullptr, false);
}

bool CookedTextureCatalog::load_observed(
    const std::filesystem::path& content_root, render::TextureStartupMemoryLedger& ledger
) {
    return load_impl(content_root, &ledger, false);
}

bool CookedTextureCatalog::load_indexed(
    const std::filesystem::path& content_root, render::TextureStartupMemoryLedger* const ledger
) {
    return load_impl(content_root, ledger, true);
}

render::TextureAssetDecodeResult CookedTextureCatalog::load_indexed_payload(
    const world::ResourceId resource_id, render::TextureStartupMemoryLedger* const ledger
) const {
    const auto* const record = find(resource_id);
    if (record == nullptr || !record->indexed_identity) {
        return {{}, "Runtime texture is missing or not indexed."};
    }
    return render::load_texture_asset_matching(record->path, record->asset, *record->indexed_identity, ledger);
}

bool CookedTextureCatalog::load_impl(
    const std::filesystem::path& content_root, render::TextureStartupMemoryLedger* const ledger,
    const bool indexed
) {
    records_.clear();
    diagnostics_.clear();

    std::error_code error;
    if (content_root.empty() || !std::filesystem::is_directory(content_root, error)) {
        diagnostics_ = error
            ? "Could not inspect runtime content root: " + error.message()
            : "Runtime content root is not available.";
        return false;
    }

    std::unordered_set<world::ResourceId, world::ResourceIdHash> seen;
    std::filesystem::recursive_directory_iterator iterator{
        content_root,
        indexed ? std::filesystem::directory_options::none :
            std::filesystem::directory_options::skip_permission_denied,
        error,
    };
    const std::filesystem::recursive_directory_iterator end;
    if (error) {
        diagnostics_ = "Could not enumerate runtime textures: " + error.message();
        return false;
    }

    for (; iterator != end; iterator.increment(error)) {
        if (error) {
            diagnostics_ = "Could not enumerate runtime textures: " + error.message();
            return false;
        }
        if (iterator->path().extension() != ".vtexc") continue;
        const bool regular = iterator->is_regular_file(error);
        if (error) {
            diagnostics_ = "Could not inspect runtime texture path: " + error.message();
            return false;
        }
        if (!regular) continue;

        std::uint64_t input_bytes = 0U;
        render::TextureAsset asset;
        std::optional<render::TextureAssetFileIdentity> identity;
        if (indexed) {
            auto loaded = render::load_texture_asset_metadata(iterator->path());
            if (!loaded) {
                diagnostics_ = "Could not index cooked runtime texture `" +
                    iterator->path().generic_string() + "`: " + loaded.diagnostics;
                return false;
            }
            identity = loaded.metadata->identity;
            input_bytes = identity->file_bytes;
            asset = std::move(loaded.metadata->layout);
        } else {
            auto loaded = ledger != nullptr
                ? render::load_texture_asset_observed(iterator->path(), *ledger, input_bytes)
                : render::load_texture_asset(iterator->path());
            if (!loaded) {
                diagnostics_ = "Could not load cooked runtime texture `" +
                    iterator->path().generic_string() + "`: " + loaded.diagnostics;
                return false;
            }
            asset = std::move(*loaded.asset);
        }
        const world::ResourceId resource{world::PersistentId{asset.stable_id}};
        if (!resource.valid()) {
            diagnostics_ = "Cooked runtime texture has no stable ID: " +
                iterator->path().generic_string();
            return false;
        }
        if (!seen.insert(resource).second) {
            diagnostics_ = "Duplicate cooked runtime texture stable ID `" +
                resource.value.to_string() + "`.";
            return false;
        }
        records_.push_back(CookedTextureRecord{
            .resource_id = resource,
            .path = iterator->path(),
            .asset = std::move(asset),
            .indexed_identity = identity,
        });
        if (ledger != nullptr) {
            const auto& retained = records_.back().asset;
            ledger->commit_texture(input_bytes, retained.rgba8.capacity(),
                retained.mip_levels.capacity() * sizeof(render::TextureMipLevel) +
                retained.virtual_tiles.capacity() * sizeof(render::VirtualTextureTile));
        }
    }
    if (error) {
        diagnostics_ = "Could not enumerate runtime textures: " + error.message();
        return false;
    }
    return true;
}

const CookedTextureRecord* CookedTextureCatalog::find(const world::ResourceId resource_id) const noexcept {
    const auto found = std::find_if(records_.begin(), records_.end(), [resource_id](const auto& record) {
        return record.resource_id == resource_id;
    });
    return found == records_.end() ? nullptr : &*found;
}

std::span<const CookedTextureRecord> CookedTextureCatalog::records() const noexcept {
    return records_;
}

const std::string& CookedTextureCatalog::diagnostics() const noexcept {
    return diagnostics_;
}

namespace detail {
namespace {

[[nodiscard]] std::vector<std::byte> resample_native_mip(
    std::span<const std::byte> source,
    std::uint32_t source_width,
    std::uint32_t source_height,
    std::uint32_t width,
    std::uint32_t height
) {
    std::vector<std::byte> pixels(static_cast<std::size_t>(width) * height * 4U);
    const std::uint64_t weight = static_cast<std::uint64_t>(source_width) * source_height;
    for (std::uint32_t y = 0U; y < height; ++y) {
        const auto top = static_cast<std::uint64_t>(y) * source_height;
        const auto bottom = top + source_height;
        for (std::uint32_t x = 0U; x < width; ++x) {
            const auto left = static_cast<std::uint64_t>(x) * source_width;
            const auto right = left + source_width;
            std::array<std::uint64_t, 4U> sum{};
            for (auto sy = top / height; sy <= (bottom - 1U) / height; ++sy) {
                const auto overlap_y = std::min(bottom, (sy + 1U) * height) - std::max(top, sy * height);
                for (auto sx = left / width; sx <= (right - 1U) / width; ++sx) {
                    const auto overlap_x = std::min(right, (sx + 1U) * width) - std::max(left, sx * width);
                    const auto source_offset = (sy * source_width + sx) * 4U;
                    for (std::size_t channel = 0U; channel < sum.size(); ++channel) {
                        sum[channel] += std::to_integer<std::uint64_t>(source[source_offset + channel]) *
                            overlap_x * overlap_y;
                    }
                }
            }
            const auto offset = (static_cast<std::size_t>(y) * width + x) * 4U;
            for (std::size_t channel = 0U; channel < sum.size(); ++channel) {
                pixels[offset + channel] = static_cast<std::byte>((sum[channel] + weight / 2U) / weight);
            }
        }
    }
    return pixels;
}

[[nodiscard]] std::unique_ptr<render::Texture> create_texture(
    render::Device& device,
    const render::TextureAsset& asset,
    const std::uint32_t first_mip,
    render::TextureStartupMemoryLedger* const ledger
) {
    const std::uint32_t mip_count = render::texture_mip_count(asset);
    if (first_mip >= mip_count) return nullptr;

    render::TextureDesc desc;
    desc.dimension = render::TextureDimension::d2;
    desc.width = asset.version == render::texture_asset_format_version_v2
        ? asset.mip_levels[first_mip].width : asset.width;
    desc.height = asset.version == render::texture_asset_format_version_v2
        ? asset.mip_levels[first_mip].height : asset.height;
    desc.depth = 1U;
    // Virtual texture tiles keep round-up extents. Hardware images use round-down extents.
    const auto native_mips = static_cast<std::uint32_t>(std::bit_width(std::max(desc.width, desc.height)));
    desc.mip_levels = std::min(mip_count - first_mip, native_mips);
    desc.array_layers = 1U;
    desc.sample_count = 1U;
    desc.format = asset.color_space == render::TextureColorSpace::srgb
        ? render::TextureFormat::rgba8_unorm_srgb
        : render::TextureFormat::rgba8_unorm;
    desc.usage = render::TextureUsage::sampled | render::TextureUsage::copy_destination;
    desc.debug_name = "VICE Runtime project texture";
    auto texture = device.create_texture(desc);
    if (!texture) return nullptr;

    for (std::uint32_t mip_level = 0U; mip_level < desc.mip_levels; ++mip_level) {
        const auto source_mip = first_mip + mip_level;
        auto pixels = render::texture_mip_rgba8(asset, source_mip);
        const std::uint32_t cooked_width = asset.version == render::texture_asset_format_version_v2
            ? asset.mip_levels[source_mip].width
            : asset.width;
        const std::uint32_t cooked_height = asset.version == render::texture_asset_format_version_v2
            ? asset.mip_levels[source_mip].height
            : asset.height;
        const std::uint64_t expected_size = static_cast<std::uint64_t>(cooked_width) * cooked_height * 4U;
        if (pixels.empty() || pixels.size() != expected_size) return nullptr;

        const auto width = std::max(1U, desc.width >> mip_level);
        const auto height = std::max(1U, desc.height >> mip_level);
        std::vector<std::byte> native_pixels;
        if (cooked_width != width || cooked_height != height) {
            native_pixels = resample_native_mip(pixels, cooked_width, cooked_height, width, height);
            pixels = native_pixels;
        }
        const auto pitch = static_cast<std::uint64_t>(width) * 4U;
        if (ledger != nullptr) {
            render::ScopedTextureStartupUploadObservation observation{
                texture.get(), mip_level, *ledger, native_pixels.capacity(),
            };
            const bool completed = texture->write_2d(pixels, pitch, mip_level);
            observation.finish(completed);
            if (!completed) return nullptr;
        } else if (!texture->write_2d(pixels, pitch, mip_level)) {
            return nullptr;
        }
    }
    return texture;
}

[[nodiscard]] std::unique_ptr<render::Texture> create_fallback(
    render::Device& device,
    const RuntimeMaterialTextureChannel channel
) {
    render::TextureDesc desc;
    desc.dimension = render::TextureDimension::d2;
    desc.width = 1U;
    desc.height = 1U;
    desc.depth = 1U;
    desc.mip_levels = 1U;
    desc.array_layers = 1U;
    desc.sample_count = 1U;
    desc.format = channel == RuntimeMaterialTextureChannel::normal ||
            channel == RuntimeMaterialTextureChannel::orm ||
            channel == RuntimeMaterialTextureChannel::optical_orm
        ? render::TextureFormat::rgba8_unorm
        : render::TextureFormat::rgba8_unorm_srgb;
    desc.usage = render::TextureUsage::sampled | render::TextureUsage::copy_destination;
    desc.debug_name = "VICE Runtime material residency fallback";
    auto texture = device.create_texture(desc);
    if (!texture) return nullptr;

    std::array<std::byte, 4U> texel{};
    switch (channel) {
    case RuntimeMaterialTextureChannel::base_color:
        texel = {std::byte{255U}, std::byte{255U}, std::byte{255U}, std::byte{255U}};
        break;
    case RuntimeMaterialTextureChannel::normal:
        texel = {std::byte{128U}, std::byte{128U}, std::byte{255U}, std::byte{255U}};
        break;
    case RuntimeMaterialTextureChannel::orm:
        texel = {std::byte{255U}, std::byte{255U}, std::byte{0U}, std::byte{255U}};
        break;
    case RuntimeMaterialTextureChannel::emissive:
        texel = {std::byte{0U}, std::byte{0U}, std::byte{0U}, std::byte{255U}};
        break;
    case RuntimeMaterialTextureChannel::optical_orm:
        // The least transmissive authored thickness, not metallic ORM's
        // zero-blue fallback, when a conventional leaf texture is evicted.
        texel = {std::byte{255U}, std::byte{255U}, std::byte{255U}, std::byte{255U}};
        break;
    }
    if (!texture->write_2d(texel, 4U)) return nullptr;
    return texture;
}

[[nodiscard]] bool trace_texture_startup() noexcept {
    const auto* const text = std::getenv("VICE_TEXTURE_STARTUP_MEMORY");
    return text && std::string_view{text} == "1";
}

[[nodiscard]] std::optional<std::uint64_t> texture_backend_sample(const render::Device& device) noexcept {
    // Only Metal exposes an actual device-wide count in this tree.
    if (device.backend() != render::Backend::metal) return std::nullopt;
    return device.allocated_memory_bytes();
}

void emit_texture_startup_memory(const render::TextureStartupMemorySnapshot& m) noexcept {
    // Single versioned row. These are distinct non-additive ownership/capacity
    // samples, not RSS, pressure, or total GPU texture residency.
    // After tag: schema, texture count, input bytes, max encoded capacity,
    // retained texel and descriptor capacities, witnessed decode+catalog peak,
    // successful CPU writes, max conversion capacity, staging availability
    // and max, backend (available,value) before/catalog/first residency,
    // saturation flag, completed native observations, and device-wide allocation
    // availability/value sampled in flight. A request is not resident physical
    // staging, and the maxima can belong to different uploads.
    std::fprintf(stderr,
        "VICE_TEXTURE_STARTUP_MEMORY\t2\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64
        "\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64 "\t%d\t%" PRIu64
        "\t%d\t%" PRIu64 "\t%d\t%" PRIu64 "\t%d\t%" PRIu64 "\t%d"
        "\t%" PRIu64 "\t%d\t%" PRIu64 "\n",
        m.textures_committed, m.encoded_file_bytes_committed, m.peak_encoded_vector_capacity_bytes,
        m.retained_texel_capacity_bytes, m.retained_descriptor_capacity_bytes,
        m.peak_catalog_and_decode_capacity_bytes, m.conversion_samples,
        m.peak_cpu_upload_conversion_capacity_bytes, m.upload_samples != 0U,
        m.peak_backend_upload_staging_requested_bytes,
        m.backend_allocated_before_catalog.has_value(), m.backend_allocated_before_catalog.value_or(0U),
        m.backend_allocated_after_catalog.has_value(), m.backend_allocated_after_catalog.value_or(0U),
        m.backend_allocated_after_first_residency.has_value(),
        m.backend_allocated_after_first_residency.value_or(0U), m.counter_saturated,
        m.upload_samples, m.peak_backend_allocated_at_upload_sample.has_value(),
        m.peak_backend_allocated_at_upload_sample.value_or(0U));
}

[[nodiscard]] std::size_t channel_index(const RuntimeMaterialTextureChannel channel) noexcept {
    return static_cast<std::size_t>(channel);
}

} // namespace

struct RuntimeTextureLibrary::State {
    render::Device* device = nullptr;
    CookedTextureCatalog catalog;
    struct ResidentTexture {
        std::unique_ptr<render::Texture> texture;
        std::uint32_t first_mip = 0U;
        std::uint64_t bytes = 0U;
    };
    std::unordered_map<world::ResourceId, ResidentTexture, world::ResourceIdHash> textures;
    std::array<std::unique_ptr<render::Texture>, 5U> fallbacks;
    std::uint64_t generation = 0U;
    std::unique_ptr<render::TextureStartupMemoryLedger> startup_ledger;
};

RuntimeTextureLibrary::RuntimeTextureLibrary() : state_{std::make_unique<State>()} {}
RuntimeTextureLibrary::~RuntimeTextureLibrary() = default;
RuntimeTextureLibrary::RuntimeTextureLibrary(RuntimeTextureLibrary&&) noexcept = default;
RuntimeTextureLibrary& RuntimeTextureLibrary::operator=(RuntimeTextureLibrary&&) noexcept = default;

bool RuntimeTextureLibrary::initialize(
    render::Device& device,
    const std::filesystem::path& content_root,
    std::string* const diagnostics,
    const bool eager_upload,
    const bool include_optical_fallback
) {
    const auto fail = [&](std::string message) {
        if (diagnostics != nullptr) *diagnostics = std::move(message);
        return false;
    };
    if (state_ == nullptr) return fail("Runtime texture library state is unavailable.");
    state_->device = &device;
    state_->textures.clear();
    state_->fallbacks = {};
    state_->generation = 0U;
    state_->startup_ledger.reset();
    if (trace_texture_startup()) {
        state_->startup_ledger.reset(new (std::nothrow) render::TextureStartupMemoryLedger{});
    }
    if (auto* const ledger = state_->startup_ledger.get()) {
        ledger->before_catalog(texture_backend_sample(device));
        if (!state_->catalog.load_indexed(content_root, ledger)) {
            state_->startup_ledger.reset();
            return fail(state_->catalog.diagnostics());
        }
        ledger->after_catalog(texture_backend_sample(device));
    } else if (!state_->catalog.load_indexed(content_root)) {
        return fail(state_->catalog.diagnostics());
    }

    for (std::size_t index = 0U; index < state_->fallbacks.size(); ++index) {
        if (index == channel_index(RuntimeMaterialTextureChannel::optical_orm) && !include_optical_fallback) continue;
        state_->fallbacks[index] = create_fallback(
            device,
            static_cast<RuntimeMaterialTextureChannel>(index)
        );
        if (!state_->fallbacks[index]) {
            state_->startup_ledger.reset();
            return fail("Could not create Runtime material residency fallback texture.");
        }
    }

    if (eager_upload) {
        std::vector<world::ResourceId> resources;
        resources.reserve(state_->catalog.records().size());
        for (const auto& record : state_->catalog.records()) resources.push_back(record.resource_id);
        if (!set_residency(resources, diagnostics)) return false;
    }

    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeTextureLibrary::set_residency(
    const std::span<const world::ResourceId> resources,
    std::string* const diagnostics
) {
    std::vector<RuntimeTextureResidencyRequest> requests;
    requests.reserve(resources.size());
    for (const auto resource : resources) requests.push_back({resource, 0U});
    return set_mip_residency(requests, diagnostics);
}

bool RuntimeTextureLibrary::set_mip_residency(
    const std::span<const RuntimeTextureResidencyRequest> resources,
    std::string* const diagnostics
) {
    const auto fail = [&](std::string message) {
        if (diagnostics != nullptr) *diagnostics = std::move(message);
        return false;
    };
    if (state_ == nullptr || state_->device == nullptr) {
        return fail("Runtime texture library is not initialized.");
    }

    std::unordered_map<world::ResourceId, std::uint32_t, world::ResourceIdHash> requested;
    requested.reserve(resources.size());
    for (const auto& request : resources) {
        const auto* const record = state_->catalog.find(request.resource);
        if (!request.resource.valid() || record == nullptr || !record->mip_tail_bytes(request.first_mip)) {
            state_->startup_ledger.reset();
            return fail("Runtime texture residency references missing or invalid cooked mip tail `" +
                request.resource.value.to_string() + "`.");
        }
        const auto [entry, inserted] = requested.try_emplace(request.resource, request.first_mip);
        if (!inserted && entry->second != request.first_mip) {
            state_->startup_ledger.reset();
            return fail("Runtime texture residency requested conflicting mip tails for one resource.");
        }
    }

    bool changed = requested.size() != state_->textures.size();
    if (!changed) {
        for (const auto& entry : state_->textures) {
            const auto desired = requested.find(entry.first);
            if (desired == requested.end() || desired->second != entry.second.first_mip) {
                changed = true;
                break;
            }
        }
    }
    if (!changed) {
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    std::erase_if(state_->textures, [&](const auto& entry) {
        const auto desired = requested.find(entry.first);
        return desired == requested.end() || desired->second != entry.second.first_mip;
    });

    for (const auto& request : resources) {
        const auto resource = request.resource;
        if (state_->textures.contains(resource)) continue;
        // Verify the exact original file before uploading only its selected
        // authored mip tail. At most one decoded CPU image is retained here.
        auto loaded = state_->catalog.load_indexed_payload(resource, state_->startup_ledger.get());
        if (!loaded) {
            state_->startup_ledger.reset();
            return fail("Could not decode resident GPU texture `" + resource.value.to_string() +
                "`: " + loaded.diagnostics);
        }
        auto texture = create_texture(*state_->device, *loaded.asset, request.first_mip,
            state_->startup_ledger.get());
        if (!texture) {
            state_->startup_ledger.reset();
            return fail("Could not upload resident GPU texture `" + resource.value.to_string() + "`." );
        }
        const auto* const record = state_->catalog.find(resource);
        state_->textures.emplace(resource, State::ResidentTexture{
            .texture = std::move(texture), .first_mip = request.first_mip,
            .bytes = *record->mip_tail_bytes(request.first_mip),
        });
    }
    ++state_->generation;
    if (!requested.empty() && state_->startup_ledger) {
        auto& ledger = *state_->startup_ledger;
        ledger.after_first_residency(texture_backend_sample(*state_->device));
        emit_texture_startup_memory(ledger.snapshot());
        state_->startup_ledger.reset();
    }

    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

render::Texture* RuntimeTextureLibrary::find(const world::ResourceId resource_id) const noexcept {
    if (state_ == nullptr) return nullptr;
    const auto found = state_->textures.find(resource_id);
    return found == state_->textures.end() ? nullptr : found->second.texture.get();
}

render::Texture* RuntimeTextureLibrary::resolve(
    const world::ResourceId resource_id,
    const RuntimeMaterialTextureChannel channel
) const noexcept {
    if (state_ == nullptr || state_->catalog.find(resource_id) == nullptr) return nullptr;
    if (auto* const texture = find(resource_id); texture != nullptr) return texture;
    return state_->fallbacks[channel_index(channel)].get();
}

bool RuntimeTextureLibrary::resident(const world::ResourceId resource_id) const noexcept {
    return find(resource_id) != nullptr;
}

std::uint64_t RuntimeTextureLibrary::resident_bytes() const noexcept {
    if (state_ == nullptr) return 0U;
    std::uint64_t bytes = 0U;
    for (const auto& entry : state_->textures) bytes += entry.second.bytes;
    return bytes;
}

std::uint64_t RuntimeTextureLibrary::residency_generation() const noexcept {
    return state_ != nullptr ? state_->generation : 0U;
}

const CookedTextureCatalog& RuntimeTextureLibrary::catalog() const noexcept {
    return state_->catalog;
}

} // namespace detail
} // namespace vice::runtime
