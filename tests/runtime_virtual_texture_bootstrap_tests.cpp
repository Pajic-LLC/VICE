#include "gpu_material_resources.hpp"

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

class RecordedTexture final : public render::Texture {
public:
    explicit RecordedTexture(const render::TextureDesc& desc) : desc_(desc) {}
    render::TextureDimension dimension() const noexcept override { return desc_.dimension; }
    render::TextureFormat format() const noexcept override { return desc_.format; }
    render::TextureUsage usage() const noexcept override { return desc_.usage; }
    std::uint32_t width() const noexcept override { return desc_.width; }
    std::uint32_t height() const noexcept override { return desc_.height; }
    std::uint32_t depth() const noexcept override { return desc_.depth; }
    std::uint32_t mip_levels() const noexcept override { return desc_.mip_levels; }
    bool write_2d(std::span<const std::byte> bytes, std::uint64_t row, std::uint32_t mip) override {
        if (mip != 0U || row != 4ULL * width() || bytes.size() != row * height()) return false;
        data.assign(bytes.begin(), bytes.end());
        return true;
    }
    std::vector<std::byte> data;
private:
    render::TextureDesc desc_;
};

class RecordingDevice final : public render::Device {
public:
    render::Backend backend() const noexcept override { return render::Backend::metal; }
    render::DeviceCapabilities capabilities() const noexcept override { return {}; }
    std::unique_ptr<render::Buffer> create_buffer(const render::BufferDesc&) override { return {}; }
    std::unique_ptr<render::Texture> create_texture(const render::TextureDesc& desc) override {
        return std::make_unique<RecordedTexture>(desc);
    }
    std::unique_ptr<render::Sampler> create_sampler(const render::SamplerDesc&) override { return {}; }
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
    RuntimeVirtualTextureResidentPool pool(budget);
    CHECK(!pool.update(device, catalog, generous.requests));
    CHECK(pool.resident_bytes() == 0U);
    const auto update = pool.update(device, catalog, plan.requests);
    CHECK(update && update.loaded == plan.requests.size());
    CHECK(pool.resident_bytes() == plan.requested_bytes);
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
    std::cout << "PASS adaptive bounded texture bootstrap, exact uploads, mixed color spaces, NPOT parent coverage and conventional fallbacks\n";
    return 0;
}
