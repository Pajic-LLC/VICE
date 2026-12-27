#include "gpu_material_resources.hpp"
#include "gpu_material_scene.hpp"
#include "material_pipeline.hpp"
#include <vice/render/material_asset.hpp>

#include <vice/render/virtual_texture_archive.hpp>
#include <vice/runtime/gpu_virtual_texture_feedback.hpp>
#include <vice/tools/texture_cooker.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#define CHECK(condition) do { if (!(condition)) { std::cerr << "Failed at " << __LINE__ << ": " << #condition << '\n'; return 1; } } while (false)

namespace {
using namespace vice;
using namespace vice::runtime;
using namespace vice::runtime::detail;

struct TempDirectory {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("vice_runtime_virtual_texture_bootstrap_" + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()));
    ~TempDirectory() { std::error_code ec; std::filesystem::remove_all(path, ec); }
};

struct ResourceCounts {
    std::size_t tiles_created = 0U, tiles_written = 0U, tiles_destroyed = 0U;
    std::size_t tables_created = 0U, tables_written = 0U, tables_destroyed = 0U;
    std::size_t samplers_created = 0U, samplers_destroyed = 0U, conventional_created = 0U;
    [[nodiscard]] auto virtual_and_sampler_counts() const noexcept {
        return std::array{tiles_created, tiles_written, tiles_destroyed,
            tables_created, tables_written, tables_destroyed, samplers_created, samplers_destroyed};
    }
};

class RecordedTexture final : public render::Texture {
public:
    RecordedTexture(const render::TextureDesc& desc, ResourceCounts& counts)
        : desc_(desc), counts_(counts),
          tile_(desc.debug_name == "VICE Runtime virtual texture physical tile"),
          table_(desc.debug_name == "VICE Runtime virtual texture descriptors" ||
                 desc.debug_name == "VICE Runtime virtual texture page table") {
        if (tile_) ++counts_.tiles_created;
        else if (table_) ++counts_.tables_created;
        else ++counts_.conventional_created;
    }
    ~RecordedTexture() override {
        if (tile_) ++counts_.tiles_destroyed;
        if (table_) ++counts_.tables_destroyed;
    }
    render::TextureDimension dimension() const noexcept override { return desc_.dimension; }
    render::TextureFormat format() const noexcept override { return desc_.format; }
    render::TextureUsage usage() const noexcept override { return desc_.usage; }
    std::uint32_t width() const noexcept override { return desc_.width; }
    std::uint32_t height() const noexcept override { return desc_.height; }
    std::uint32_t depth() const noexcept override { return desc_.depth; }
    std::uint32_t mip_levels() const noexcept override { return desc_.mip_levels; }
    bool write_2d(std::span<const std::byte> bytes, std::uint64_t row, std::uint32_t mip) override {
        if (mip >= mip_levels() || mip >= 32U || row != 4ULL * std::max(1U, width() >> mip) ||
            bytes.size() != row * std::max(1U, height() >> mip)) return false;
        if (mip == 0U) data.assign(bytes.begin(), bytes.end());
        if (tile_) ++counts_.tiles_written;
        if (table_) ++counts_.tables_written;
        return true;
    }
    std::vector<std::byte> data;
private:
    render::TextureDesc desc_;
    ResourceCounts& counts_;
    bool tile_ = false, table_ = false;
};

class RecordedSampler final : public render::Sampler {
public:
    explicit RecordedSampler(ResourceCounts& counts) : counts_(counts) { ++counts_.samplers_created; }
    ~RecordedSampler() override { ++counts_.samplers_destroyed; }
private:
    ResourceCounts& counts_;
};

class RecordedBuffer final : public render::Buffer {
public:
    explicit RecordedBuffer(const render::BufferDesc& desc) : desc_(desc), bytes_(static_cast<std::size_t>(desc.size)) {}
    std::uint64_t size() const noexcept override { return desc_.size; }
    render::BufferUsage usage() const noexcept override { return desc_.usage; }
    render::MemoryLocation memory_location() const noexcept override { return desc_.memory; }
    bool write(std::uint64_t offset, std::span<const std::byte> data) override {
        if (offset > bytes_.size() || data.size() > bytes_.size() - offset) return false;
        std::copy(data.begin(), data.end(), bytes_.begin() + static_cast<std::ptrdiff_t>(offset));
        return true;
    }
    bool read(std::uint64_t offset, std::span<std::byte> data) override {
        if (offset > bytes_.size() || data.size() > bytes_.size() - offset) return false;
        std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(offset), data.size(), data.begin());
        return true;
    }
private:
    render::BufferDesc desc_;
    std::vector<std::byte> bytes_;
};

class RecordingDevice final : public render::Device {
public:
    ResourceCounts resources;
    bool fail_next_virtual_tile = false;
    render::Backend backend() const noexcept override { return render::Backend::metal; }
    render::DeviceCapabilities capabilities() const noexcept override { return {}; }
    std::unique_ptr<render::Buffer> create_buffer(const render::BufferDesc& desc) override {
        return std::make_unique<RecordedBuffer>(desc);
    }
    std::unique_ptr<render::Texture> create_texture(const render::TextureDesc& desc) override {
        if (fail_next_virtual_tile && desc.debug_name == "VICE Runtime virtual texture physical tile") {
            fail_next_virtual_tile = false;
            return {};
        }
        return std::make_unique<RecordedTexture>(desc, resources);
    }
    std::unique_ptr<render::Sampler> create_sampler(const render::SamplerDesc&) override {
        return std::make_unique<RecordedSampler>(resources);
    }
    std::unique_ptr<render::ShaderModule> create_shader_module(const render::ShaderModuleDesc&) override { return {}; }
    std::unique_ptr<render::ShaderModule> create_shader_module(const render::ShaderBinaryDesc&) override { return {}; }
    std::unique_ptr<render::GraphicsPipeline> create_graphics_pipeline(const render::GraphicsPipelineDesc&) override { return {}; }
    std::unique_ptr<render::CommandList> create_command_list() override { return {}; }
    render::SubmissionId submit(std::unique_ptr<render::CommandList>) override { return render::invalid_submission; }
    render::SubmissionId completed_submission() const noexcept override { return render::invalid_submission; }
    bool wait_for_submission(render::SubmissionId) override { return false; }
    bool wait_idle() override { return true; }
    std::unique_ptr<render::Swapchain> create_swapchain(platform::Window&) override { return {}; }
};

[[nodiscard]] bool write_bytes(const std::filesystem::path& path, std::span<const std::byte> bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(out);
}

[[nodiscard]] bool write_fixture(const std::filesystem::path& root, const world::ResourceId id,
                                 std::uint32_t w, std::uint32_t h, render::TextureColorSpace color) {
    using namespace vice::tools::texture_cooker;
    const std::string header = "P6\n" + std::to_string(w) + " " + std::to_string(h) + "\n255\n";
    std::vector<std::byte> ppm;
    for (const auto c : header) ppm.push_back(static_cast<std::byte>(c));
    for (std::uint32_t y = 0U; y < h; ++y) for (std::uint32_t x = 0U; x < w; ++x) {
        ppm.push_back(static_cast<std::byte>((x * 19U + y * 3U) % 256U));
        ppm.push_back(static_cast<std::byte>((y * 17U + 22U) % 256U));
        ppm.push_back(static_cast<std::byte>(153U));
    }
    TextureSource source;
    source.stable_id = id.value.bytes();
    source.manifest_fingerprint = 1U;
    source.color_space = color;
    source.image_source = "fixture.ppm";
    const auto cooked = cook(source, ppm);
    if (!cooked.success) { std::cerr << cooked.diagnostics << "\n"; return false; }
    const auto decoded = render::decode_texture_asset(cooked.bytes);
    if (!decoded || decoded.asset->version != render::texture_asset_format_version_v2) return false;
    const auto archive = render::encode_virtual_texture_archive(*decoded.asset);
    if (!archive) return false;
    return write_bytes(root / (id.value.to_string() + ".vtexc"), cooked.bytes) &&
        write_bytes(root / (id.value.to_string() + ".vtilec"), archive.bytes);
}
} // namespace

int main() {
    using namespace vice;
    using namespace vice::runtime;
    using namespace vice::runtime::detail;
    const auto srgb = world::ResourceId{*world::PersistentId::parse("71000000-0000-4000-8000-000000000001")};
    const auto linear = world::ResourceId{*world::PersistentId::parse("71000000-0000-4000-8000-000000000002")};
    const auto legacy = world::ResourceId{*world::PersistentId::parse("71000000-0000-4000-8000-000000000003")};
    const auto unknown = world::ResourceId{*world::PersistentId::parse("71000000-0000-4000-8000-000000000004")};
    TempDirectory temp;
    CHECK(std::filesystem::create_directories(temp.path));
    CHECK(write_fixture(temp.path, srgb, 513U, 259U, render::TextureColorSpace::srgb));
    CHECK(write_fixture(temp.path, linear, 257U, 513U, render::TextureColorSpace::linear));
    render::TextureAsset v1;
    v1.stable_id = legacy.value.bytes();
    v1.source_fingerprint = 1U;
    v1.width = 1U;
    v1.height = 1U;
    v1.rgba8 = {std::byte{42}, std::byte{51}, std::byte{76}, std::byte{255}};
    const auto encoded = render::encode_texture_asset(v1);
    CHECK(encoded);
    CHECK(write_bytes(temp.path / "legacy.vtexc", encoded.bytes));

    CookedTextureCatalog catalog;
    CHECK(catalog.load_indexed(temp.path));
    CHECK(catalog.records().size() == 3U);
    CHECK(catalog.find(srgb)->asset.rgba8.empty());
    CHECK(catalog.find(linear)->asset.rgba8.empty());
    const std::array unordered{unknown, linear, legacy, srgb, linear};
    const std::array canonical{srgb, linear};
    constexpr auto budget = 64ULL * 1024ULL;
    const auto plan = plan_runtime_virtual_texture_bootstrap(catalog, unordered, budget, 512U);
    CHECK(plan.textures == std::vector(canonical.begin(), canonical.end()));
    CHECK((plan.conventional_fallbacks == std::vector{legacy, unknown}));
    CHECK(plan.maximum_extent < 512U && plan.maximum_extent > 1U);
    CHECK(plan.requested_bytes <= budget - budget / 4U && plan.requested_bytes > 8U);
    const auto repeat = plan_runtime_virtual_texture_bootstrap(catalog, canonical, budget, 512U);
    CHECK(repeat.requests == plan.requests && repeat.requested_bytes == plan.requested_bytes);
    const auto generous = plan_runtime_virtual_texture_bootstrap(catalog, canonical, 16ULL * 1024ULL * 1024ULL, 512U);
    CHECK(generous.maximum_extent == 512U && generous.requested_bytes > plan.requested_bytes);
    const auto tiny = plan_runtime_virtual_texture_bootstrap(catalog, canonical, 4U, 512U);
    CHECK((tiny.textures == std::vector{srgb}));
    CHECK((tiny.conventional_fallbacks == std::vector{linear}));
    CHECK(tiny.requests.size() == 1U && tiny.requested_bytes == 4U);
    const auto roots = plan_runtime_virtual_texture_bootstrap(catalog, canonical, 8U, 512U);
    CHECK(roots.textures.size() == 2U && roots.requests.size() == 2U && roots.requested_bytes == 8U);
    const auto empty = plan_runtime_virtual_texture_bootstrap(catalog, canonical, 3U, 512U);
    CHECK(empty.textures.empty() && empty.requests.empty() && empty.conventional_fallbacks.size() == 2U);
    const auto zero = plan_runtime_virtual_texture_bootstrap(catalog, canonical, 0U, 0U);
    CHECK(zero.textures.empty() && zero.requests.empty() && zero.requested_bytes == 0U);

    // The production pool reads exact authored archive tiles and preserves the
    // original texture's color space; no backend or scene-specific assets needed.
    RecordingDevice device;
    RecordingDevice retry_device;
    RuntimeVirtualTextureResidentPool pool(budget);
    const auto rejected_update = pool.update(device, catalog, generous.requests);
    CHECK(!rejected_update && rejected_update.committed_resident_logical_bytes == 0U &&
        rejected_update.successful_staging_peak_logical_bytes == 0U);
    // Actual one-root transactions exercise atomic staged bytes over the
    // retained cap, and a failed replacement keeps the existing root.
    RuntimeVirtualTextureResidentPool one_root_pool(4U);
    const std::array root_a{roots.requests[0]};
    const std::array root_b{roots.requests[1]};
    const auto first_root = one_root_pool.update(device, catalog, root_a);
    CHECK(first_root && first_root.loaded == 1U && first_root.evicted == 0U &&
        first_root.committed_resident_logical_bytes == 4U &&
        first_root.successful_staging_peak_logical_bytes == 4U);
    device.fail_next_virtual_tile = true;
    const auto failed_replacement = one_root_pool.update(device, catalog, root_b);
    CHECK(!failed_replacement && failed_replacement.committed_resident_logical_bytes == 0U &&
        failed_replacement.successful_staging_peak_logical_bytes == 0U &&
        one_root_pool.resident(root_a[0]) && !one_root_pool.resident(root_b[0]) &&
        one_root_pool.resident_bytes() == 4U);
    const auto second_root = one_root_pool.update(device, catalog, root_b);
    CHECK(second_root && second_root.loaded == 1U && second_root.evicted == 1U &&
        second_root.committed_resident_logical_bytes == 4U &&
        second_root.successful_staging_peak_logical_bytes == 8U &&
        !one_root_pool.resident(root_a[0]) && one_root_pool.resident(root_b[0]) &&
        one_root_pool.resident_bytes() == 4U);
    CHECK(pool.resident_bytes() == 0U);
    const auto update = pool.update(device, catalog, plan.requests);
    CHECK(update && update.loaded == plan.requests.size());
    CHECK(pool.resident_bytes() == plan.requested_bytes);
    CHECK(update.committed_resident_logical_bytes == plan.requested_bytes &&
        update.successful_staging_peak_logical_bytes == plan.requested_bytes);
    const auto repeat_update = pool.update(device, catalog, plan.requests);
    CHECK(repeat_update && repeat_update.loaded == 0U && repeat_update.evicted == 0U &&
        repeat_update.committed_resident_logical_bytes == plan.requested_bytes &&
        repeat_update.successful_staging_peak_logical_bytes == plan.requested_bytes);
    for (const auto& tile : pool.tiles()) {
        const auto* record = catalog.find(tile.key.texture);
        CHECK(record != nullptr);
        const auto format = record->asset.color_space == render::TextureColorSpace::srgb
            ? render::TextureFormat::rgba8_unorm_srgb : render::TextureFormat::rgba8_unorm;
        CHECK(tile.texture->format() == format);
        auto path = record->path;
        path.replace_extension(".vtilec");
        const auto directory = render::load_virtual_texture_archive_directory(path);
        CHECK(directory);
        const auto authored = render::load_virtual_texture_archive_tile(path, *directory.directory,
            tile.key.mip_level, tile.key.tile_x, tile.key.tile_y);
        CHECK(authored);
        CHECK(static_cast<const RecordedTexture&>(*tile.texture).data == authored.tile->rgba8);
    }

    // Every desired page resolves an actual same-resource parent or exact
    // tile, including last partial tiles of the odd-size images.
    const auto sampling = build_runtime_virtual_texture_sampling_plan(catalog, pool, plan.textures);
    CHECK(sampling && sampling.textures.size() == 2U);
    CHECK(sampling.pages.size() == sampling.page_keys.size());
    bool saw_ancestor = false;
    std::vector<std::uint32_t> flags(sampling.pages.size(), 0U);
    for (std::size_t i = 0U; i < sampling.pages.size(); ++i) {
        const auto& desired = sampling.page_keys[i];
        const auto& page = sampling.pages[i];
        CHECK(page.physical_slot < sampling.physical_keys.size());
        const auto& resolved = sampling.physical_keys[page.physical_slot];
        CHECK(resolved.texture == desired.texture && page.resolved_mip >= desired.mip_level);
        CHECK(pool.resident(resolved));
        if (page.resolved_mip > desired.mip_level && !saw_ancestor) {
            saw_ancestor = true;
            flags[i] = 1U;
        }
    }
    CHECK(saw_ancestor);
    const auto feedback = build_runtime_gpu_virtual_texture_feedback_requests(sampling, flags);
    CHECK(feedback && feedback.requests.size() == 1U);

    RuntimeGpuMaterialTablePlan material;
    material.texture_ids = {srgb, linear, legacy, unknown};
    material.samplers.resize(1U);
    material.records.resize(1U);
    auto& row = material.records[0];
    row.sampler = 0U;
    row.base_color_texture = 0U;
    row.normal_texture = 1U;
    row.orm_texture = 2U;
    row.emissive_texture = 3U;
    CHECK(apply_runtime_virtual_texture_sampling(material, sampling));
    CHECK((row.base_color_texture & runtime_gpu_virtual_texture_flag) != 0U);
    CHECK((row.normal_texture & runtime_gpu_virtual_texture_flag) != 0U);
    CHECK(row.orm_texture == 2U && row.emissive_texture == 3U);
    // Actual V4 library and resource table: one conventional-only texture and
    // two archive-backed texture resources. Keep a refined tile from genuine
    // feedback resident while the real conventional mip requests change.
    render::RenderMaterialAsset material_asset;
    material_asset.version = render::render_material_asset_format_version_v4;
    material_asset.stable_id = world::PersistentId::parse("70000000-0000-4000-8000-000000000001")->bytes();
    material_asset.source_fingerprint = 1U;
    material_asset.base_color_texture = srgb.value.bytes();
    material_asset.normal_texture = linear.value.bytes();
    material_asset.orm_texture = legacy.value.bytes();
    material_asset.emissive_texture = srgb.value.bytes();
    material_asset.vertex_shader_manifest = "unused/vertex/shader.vice.json";
    material_asset.fragment_shader_manifest = "unused/fragment/shader.vice.json";
    const auto material_cooked = render::encode_render_material_asset(material_asset);
    CHECK(material_cooked);
    CHECK(write_bytes(temp.path / "test.vmatc", material_cooked.bytes));
    RuntimeMaterialLibrary library;
    std::string diagnostic;
    CHECK(library.initialize(device, render::TextureFormat::rgba16_float, {}, temp.path, &diagnostic));
    const auto content_generation = library.content_generation();
    CHECK(content_generation && content_generation->device == &device);
    const auto built = build_runtime_gpu_material_table_plan(RuntimeGpuMaterialTableBuildInput{
        .materials = library.catalog().records(), .textures = {}, .validate_texture_references = false,
    });
    CHECK(built);
    RuntimeGpuMaterialResourceTable table;
    CHECK(table.initialize(device, built.plan, library, &diagnostic));
    CHECK(!table.virtual_sampling_plan().physical_keys.empty());
    const auto initial_cache = table.cache_telemetry();
    CHECK(initial_cache.full_table_initializations == 1U &&
        initial_cache.conventional_prefix_refreshes == 0U &&
        initial_cache.virtual_binding_rebuilds == 1U &&
        initial_cache.virtual_committed_tile_uploads == initial_cache.virtual_resident_tiles &&
        initial_cache.virtual_resident_tiles == table.virtual_sampling_plan().physical_keys.size() &&
        initial_cache.virtual_resident_logical_bytes <= initial_cache.virtual_pool_budget_bytes &&
        initial_cache.virtual_last_staging_peak_logical_bytes == initial_cache.virtual_resident_logical_bytes);
    std::optional<RuntimeVirtualTextureTileKey> finer;
    const auto& initial_sampling = table.virtual_sampling_plan();
    for (std::size_t i = 0U; i < initial_sampling.pages.size(); ++i) {
        if (initial_sampling.pages[i].resolved_mip > initial_sampling.page_keys[i].mip_level) {
            finer = initial_sampling.page_keys[i];
            break;
        }
    }
    CHECK(finer.has_value());
    const std::array refinement{*finer};
    CHECK(table.apply_virtual_texture_feedback(device, built.plan, library, refinement, &diagnostic));
    const auto refined_keys = table.virtual_sampling_plan().physical_keys;
    const auto refined_cache = table.cache_telemetry();
    CHECK(refined_cache.full_table_initializations == 1U &&
        refined_cache.virtual_binding_rebuilds == 2U &&
        refined_cache.virtual_committed_tile_uploads > initial_cache.virtual_committed_tile_uploads &&
        refined_cache.virtual_resident_tiles == refined_keys.size() &&
        refined_cache.virtual_resident_logical_bytes <= refined_cache.virtual_pool_budget_bytes &&
        refined_cache.virtual_last_staging_peak_logical_bytes >= refined_cache.virtual_resident_logical_bytes);
    CHECK(std::find(refined_keys.begin(), refined_keys.end(), *finer) != refined_keys.end());

    const auto prefix = built.plan.texture_ids.size();
    CHECK(table.view().textures.size() > prefix);
    const std::vector<render::Texture*> physical_suffix(
        table.view().textures.begin() + static_cast<std::ptrdiff_t>(prefix), table.view().textures.end());
    const std::vector<render::Sampler*> original_samplers(
        table.view().samplers.begin(), table.view().samplers.end());
    const std::vector<RuntimeGpuMaterialRecord> tagged_records(
        table.material_records().begin(), table.material_records().end());
    const auto unchanged = device.resources.virtual_and_sampler_counts();

    const auto check_prefix = [&](std::span<render::Texture* const> bindings) {
        for (std::size_t i = 0U; i < prefix; ++i) {
            const auto channel = built.plan.texture_channels.empty()
                ? RuntimeGpuMaterialTextureChannel::base_color : built.plan.texture_channels[i];
            RuntimeMaterialTextureChannel use = RuntimeMaterialTextureChannel::base_color;
            if (channel == RuntimeGpuMaterialTextureChannel::normal) use = RuntimeMaterialTextureChannel::normal;
            else if (channel == RuntimeGpuMaterialTextureChannel::orm) use = RuntimeMaterialTextureChannel::orm;
            else if (channel == RuntimeGpuMaterialTextureChannel::emissive) use = RuntimeMaterialTextureChannel::emissive;
            if (bindings[i] != library.resolve_texture(built.plan.texture_ids[i], use)) return false;
        }
        return true;
    };
    for (unsigned change = 0U; change < 6U; ++change) {
        const std::array full{RuntimeTextureResidencyRequest{srgb, 0U}, RuntimeTextureResidencyRequest{linear, 1U},
            RuntimeTextureResidencyRequest{legacy, 0U}};
        const std::array tail{RuntimeTextureResidencyRequest{srgb, 2U}};
        const auto prior_generation = library.texture_residency_generation();
        const auto prior_conventional_allocations = device.resources.conventional_created;
        CHECK(library.set_texture_mip_residency(change % 2U == 0U
            ? std::span<const RuntimeTextureResidencyRequest>(full)
            : std::span<const RuntimeTextureResidencyRequest>(tail), &diagnostic));
        CHECK(library.texture_residency_generation() > prior_generation);
        CHECK(device.resources.conventional_created > prior_conventional_allocations);
        CHECK(library.content_generation() == content_generation);
        CHECK(table.refresh(device, built.plan, library, &diagnostic));
        CHECK(check_prefix(table.view().textures));
        CHECK(std::equal(physical_suffix.begin(), physical_suffix.end(),
            table.view().textures.begin() + static_cast<std::ptrdiff_t>(prefix), table.view().textures.end()));
        CHECK(std::equal(original_samplers.begin(), original_samplers.end(),
            table.view().samplers.begin(), table.view().samplers.end()));
        CHECK(table.virtual_sampling_plan().physical_keys == refined_keys);
        CHECK(std::equal(std::as_bytes(table.material_records()).begin(), std::as_bytes(table.material_records()).end(),
            std::as_bytes(std::span{tagged_records}).begin(), std::as_bytes(std::span{tagged_records}).end()));
        CHECK(device.resources.virtual_and_sampler_counts() == unchanged);
        auto expected_cache = refined_cache;
        expected_cache.conventional_prefix_refreshes = change + 1U;
        CHECK(table.cache_telemetry() == expected_cache);
    }

    // Exercise the actual renderer-facing scene refresh too, not just the
    // resource helper. Conventional generation change cannot recreate VT
    // resources/samplers or reset the material buffers/feedback.
    RuntimeGpuMaterialSceneResources scene;
    CHECK(scene.initialize(device, built.plan, library, &diagnostic));
    const auto scene_before = device.resources.virtual_and_sampler_counts();
    auto scene_expected_cache = scene.cache_telemetry();
    const std::array scene_resident{RuntimeTextureResidencyRequest{legacy, 0U}};
    CHECK(library.set_texture_mip_residency(scene_resident, &diagnostic));
    CHECK(scene.refresh_resources(device, library, &diagnostic));
    CHECK(check_prefix(scene.view().resources.textures));
    CHECK(device.resources.virtual_and_sampler_counts() == scene_before);
    ++scene_expected_cache.conventional_prefix_refreshes;
    CHECK(scene.cache_telemetry() == scene_expected_cache);

    // A genuinely changed conventional material plan must rebuild resources.
    auto changed_plan = built.plan;
    changed_plan.records.front().roughness = 0.125F;
    const auto plan_before = device.resources.tiles_created;
    CHECK(table.refresh(device, changed_plan, library, &diagnostic));
    CHECK(device.resources.tiles_created > plan_before);
    CHECK(table.material_records().front().roughness == 0.125F);
    CHECK(table.cache_telemetry().full_table_initializations == 2U &&
        table.cache_telemetry().conventional_prefix_refreshes == 6U &&
        table.cache_telemetry().virtual_binding_rebuilds == 3U);

    // New content lifetime on the same library/device (even if the catalog
    // has the same IDs) must rebuild, not preserve stale archive tiles.
    const auto reinitialized_before = device.resources.tiles_created;
    CHECK(library.initialize(device, render::TextureFormat::rgba16_float, {}, temp.path, &diagnostic));
    CHECK(library.content_generation() && library.content_generation() != content_generation);
    CHECK(!table.apply_virtual_texture_feedback(device, changed_plan, library, refinement, &diagnostic));
    CHECK(scene.refresh_resources(device, library, &diagnostic));
    CHECK(device.resources.tiles_created > reinitialized_before);
    CHECK(check_prefix(scene.view().resources.textures));

    // Initial VT allocation failure deliberately stays conventional; a later
    // refresh retries rather than pinning a failed bootstrap forever.
    RuntimeMaterialLibrary retry_library;
    CHECK(retry_library.initialize(retry_device, render::TextureFormat::rgba16_float, {}, temp.path, &diagnostic));
    RuntimeGpuMaterialResourceTable retry_table;
    retry_device.fail_next_virtual_tile = true;
    CHECK(retry_table.initialize(retry_device, built.plan, retry_library, &diagnostic));
    CHECK(retry_table.virtual_sampling_plan().physical_keys.empty());
    const auto fallback_cache = retry_table.cache_telemetry();
    CHECK(fallback_cache.full_table_initializations == 1U &&
        fallback_cache.virtual_binding_rebuilds == 0U && fallback_cache.virtual_resident_tiles == 0U &&
        fallback_cache.virtual_resident_logical_bytes == 0U && fallback_cache.virtual_pool_budget_bytes == 0U);
    CHECK(retry_table.refresh(retry_device, built.plan, retry_library, &diagnostic));
    CHECK(!retry_table.virtual_sampling_plan().physical_keys.empty());
    const auto retried_cache = retry_table.cache_telemetry();
    CHECK(retried_cache.full_table_initializations == 2U && retried_cache.virtual_binding_rebuilds == 1U &&
        retried_cache.conventional_prefix_refreshes == 0U && retried_cache.virtual_resident_tiles > 0U);
    const auto device_transition_before = retry_device.resources.tiles_created;
    CHECK(scene.refresh_resources(retry_device, retry_library, &diagnostic));
    CHECK(retry_device.resources.tiles_created > device_transition_before);
    CHECK(scene.view().plan != nullptr);
    CHECK(!scene.refresh_resources(device, retry_library, &diagnostic));

    // V6 uses a distinct conservative linear fallback and shares actual
    // archive-backed thickness tiles. Confirm flags survive both address
    // modes, texture updates, tagged pages, and an intentionally wrong map.
    RecordingDevice leaf_device;
    RuntimeMaterialLibrary leaf_library;
    auto leaf_asset = material_asset;
    leaf_asset.version = render::render_material_asset_format_version_v6;
    leaf_asset.stable_id = world::PersistentId::parse("70000000-0000-4000-8000-000000000002")->bytes();
    leaf_asset.orm_texture = linear.value.bytes();
    const auto leaf_cooked = render::encode_render_material_asset(leaf_asset);
    CHECK(leaf_cooked && write_bytes(temp.path / "leaf.vmatc", leaf_cooked.bytes));
    auto clamp_leaf = leaf_asset;
    clamp_leaf.stable_id = world::PersistentId::parse("70000000-0000-4000-8000-000000000003")->bytes();
    clamp_leaf.address_u = render::AddressMode::clamp_to_edge;
    clamp_leaf.address_v = render::AddressMode::clamp_to_edge;
    const auto clamp_cooked = render::encode_render_material_asset(clamp_leaf);
    CHECK(clamp_cooked && write_bytes(temp.path / "clamp-leaf.vmatc", clamp_cooked.bytes));
    CHECK(leaf_library.initialize(leaf_device, render::TextureFormat::rgba16_float, {}, temp.path, &diagnostic));
    const auto leaf_plan = build_runtime_gpu_material_table_plan(RuntimeGpuMaterialTableBuildInput{
        .materials = leaf_library.catalog().records(), .textures = {}, .validate_texture_references = false,
    });
    CHECK(leaf_plan);
    const auto leaf_index = leaf_plan.plan.material_index(world::ResourceId{world::PersistentId{leaf_asset.stable_id}});
    const auto clamp_index = leaf_plan.plan.material_index(world::ResourceId{world::PersistentId{clamp_leaf.stable_id}});
    CHECK(leaf_index && clamp_index);
    for (auto i : {*leaf_index, *clamp_index}) {
        const auto& leaf_record = leaf_plan.plan.records[i];
        CHECK(runtime_gpu_material_has_opaque_foliage(leaf_record.reserved[2]));
        CHECK(leaf_plan.plan.texture_channels[leaf_record.orm_texture] == RuntimeGpuMaterialTextureChannel::optical_orm);
    }
    const auto* optical_fallback = dynamic_cast<RecordedTexture*>(leaf_library.resolve_texture(linear, RuntimeMaterialTextureChannel::optical_orm));
    const auto* metal_fallback = dynamic_cast<RecordedTexture*>(leaf_library.resolve_texture(linear, RuntimeMaterialTextureChannel::orm));
    CHECK(optical_fallback && metal_fallback && optical_fallback != metal_fallback);
    CHECK(optical_fallback->format() == render::TextureFormat::rgba8_unorm && optical_fallback->data[2] == std::byte{255U});
    CHECK(metal_fallback->data[2] == std::byte{0U});
    RuntimeGpuMaterialResourceTable leaf_table;
    CHECK(leaf_table.initialize(leaf_device, leaf_plan.plan, leaf_library, &diagnostic));
    const auto& repeat_row = leaf_table.material_records()[*leaf_index];
    const auto clamp_row = leaf_table.material_records()[*clamp_index];
    CHECK(runtime_gpu_material_has_opaque_foliage(repeat_row.reserved[2]) && (repeat_row.reserved[2] & 7U) == 7U);
    CHECK((repeat_row.orm_texture & runtime_gpu_virtual_texture_flag) != 0U);
    CHECK(runtime_gpu_material_has_opaque_foliage(clamp_row.reserved[2]) &&
        (clamp_row.orm_texture & runtime_gpu_virtual_texture_flag) == 0U);
    CHECK(leaf_table.view().textures[clamp_row.orm_texture] == optical_fallback);
    const std::array leaf_resident{RuntimeTextureResidencyRequest{linear, 1U}};
    CHECK(leaf_library.set_texture_mip_residency(leaf_resident, &diagnostic));
    CHECK(leaf_table.refresh(leaf_device, leaf_plan.plan, leaf_library, &diagnostic));
    CHECK(leaf_table.view().textures[clamp_row.orm_texture] != optical_fallback);
    CHECK(runtime_gpu_material_has_opaque_foliage(leaf_table.material_records()[*clamp_index].reserved[2]));
    CHECK(leaf_library.set_texture_mip_residency({}, &diagnostic));
    CHECK(leaf_table.refresh(leaf_device, leaf_plan.plan, leaf_library, &diagnostic));
    CHECK(leaf_table.view().textures[clamp_row.orm_texture] == optical_fallback);
    auto wrong_leaf = leaf_asset;
    wrong_leaf.stable_id = world::PersistentId::parse("70000000-0000-4000-8000-000000000004")->bytes();
    wrong_leaf.orm_texture = srgb.value.bytes();
    const auto wrong_cooked = render::encode_render_material_asset(wrong_leaf);
    CHECK(wrong_cooked && write_bytes(temp.path / "wrong-leaf.vmatc", wrong_cooked.bytes));
    RuntimeMaterialLibrary wrong_library;
    CHECK(!wrong_library.initialize(leaf_device, render::TextureFormat::rgba16_float, {}, temp.path, &diagnostic));
    CHECK(diagnostic.find("linear optical ORM") != std::string::npos && !wrong_library.content_generation());
    std::cout << "PASS real V6 leaf library, linear thickness, conventional conservative fallback, both sampler modes and retained VT flags\n";

    std::cout << "PASS six actual conventional generations retain refined VT tiles, descriptor/page bindings, samplers and tagged records; actual scene refresh no VT allocation/upload/destruction; changed plan, new content/device and failed initial bootstrap rebuild safely\n";
    std::cout << "PASS adaptive bounded texture bootstrap, exact uploads, mixed color spaces, NPOT parent coverage and conventional fallbacks\n";
    return 0;
}
