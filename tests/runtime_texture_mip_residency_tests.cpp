#include "texture_pipeline.hpp"
#include <vice/runtime/resource_residency.hpp>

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
        ("vice_runtime_texture_mip_residency_" + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()));
    ~TempDirectory() { std::error_code ec; std::filesystem::remove_all(path, ec); }
};

class RecordedTexture final : public render::Texture {
public:
    explicit RecordedTexture(const render::TextureDesc& desc) : data(desc.mip_levels), desc_(desc) {}
    render::TextureDimension dimension() const noexcept override { return desc_.dimension; }
    render::TextureFormat format() const noexcept override { return desc_.format; }
    render::TextureUsage usage() const noexcept override { return desc_.usage; }
    std::uint32_t width() const noexcept override { return desc_.width; }
    std::uint32_t height() const noexcept override { return desc_.height; }
    std::uint32_t depth() const noexcept override { return desc_.depth; }
    std::uint32_t mip_levels() const noexcept override { return desc_.mip_levels; }
    bool write_2d(std::span<const std::byte> bytes, std::uint64_t row, std::uint32_t mip) override {
        if (mip >= mip_levels() || row != 4ULL * std::max(1U, width() >> mip) ||
            bytes.size() != row * std::max(1U, height() >> mip)) return false;
        data[mip].assign(bytes.begin(), bytes.end());
        return true;
    }
    std::vector<std::vector<std::byte>> data;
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
    return write_bytes(root / (id.value.to_string() + ".vtexc"), cooked.bytes);
}
} // namespace

int main() {
    using namespace vice;
    using namespace vice::runtime;
    using namespace vice::runtime::detail;
    using Priority = RuntimeResourceResidencyPriority;
    const auto actor = world::ResourceId{*world::PersistentId::parse("71000000-0000-4000-8000-000000000001")};
    const auto static_a = world::ResourceId{*world::PersistentId::parse("71000000-0000-4000-8000-000000000002")};
    const auto static_b = world::ResourceId{*world::PersistentId::parse("71000000-0000-4000-8000-000000000003")};
    const auto legacy = world::ResourceId{*world::PersistentId::parse("71000000-0000-4000-8000-000000000004")};
    TempDirectory temp;
    CHECK(std::filesystem::create_directories(temp.path));
    CHECK(write_fixture(temp.path, actor, 513U, 259U, render::TextureColorSpace::srgb));
    CHECK(write_fixture(temp.path, static_a, 513U, 257U, render::TextureColorSpace::srgb));
    CHECK(write_fixture(temp.path, static_b, 257U, 513U, render::TextureColorSpace::linear));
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
    CHECK(catalog.records().size() == 4U);
    CHECK(catalog.find(actor)->asset.rgba8.empty());
    CHECK(!catalog.find(legacy)->mip_tail_bytes(1U));
    const auto full = [&](world::ResourceId id) { return catalog.find(id)->texel_bytes(); };
    const std::array candidates{
        RuntimeResourceResidencyCandidate{.resource=static_b,.bytes=full(static_b),.fidelity=world::RegionFidelity::full},
        RuntimeResourceResidencyCandidate{.resource=actor,.bytes=full(actor),.fidelity=world::RegionFidelity::full,.priority=Priority::interactive},
        RuntimeResourceResidencyCandidate{.resource=legacy,.bytes=full(legacy),.fidelity=world::RegionFidelity::full},
        RuntimeResourceResidencyCandidate{.resource=static_a,.bytes=full(static_a),.fidelity=world::RegionFidelity::full},
        RuntimeResourceResidencyCandidate{.resource=static_b,.bytes=full(static_b),.fidelity=world::RegionFidelity::reduced},
    };
    const auto budget = full(actor) + full(legacy) + 64ULL * 1024ULL;
    const auto old = build_runtime_resource_residency_plan(candidates,budget);
    CHECK(old && old.plan.resources.size() == 2U && old.plan.resident(actor) && old.plan.resident(legacy));
    const auto plan = build_runtime_texture_residency_plan(candidates,catalog,budget);
    CHECK(plan && plan.plan.resources.size() == 4U && plan.requests.size() == 4U);
    CHECK(plan.requests[0].resource == actor && plan.requests[0].first_mip == 0U);
    CHECK(plan.requests[1].resource == static_a && plan.requests[1].first_mip > 0U);
    CHECK(plan.requests[2].resource == static_b && plan.requests[2].first_mip > 0U);
    CHECK(plan.requests[3].resource == legacy && plan.requests[3].first_mip == 0U);
    std::uint64_t charged = 0U;
    for (const auto& request : plan.requests) charged += *catalog.find(request.resource)->mip_tail_bytes(request.first_mip);
    CHECK(charged == plan.plan.resident_bytes && charged <= budget);
    auto reversed = candidates;
    std::reverse(reversed.begin(), reversed.end());
    const auto repeat = build_runtime_texture_residency_plan(reversed,catalog,budget);
    CHECK(repeat && repeat.requests == plan.requests && repeat.plan.resident_bytes == charged);
    const auto generous = build_runtime_texture_residency_plan(candidates,catalog,16ULL*1024ULL*1024ULL);
    CHECK(generous && generous.requests.size() == 4U);
    CHECK(std::all_of(generous.requests.begin(), generous.requests.end(), [](const auto& r){return r.first_mip == 0U;}));
    const auto tiny = build_runtime_texture_residency_plan(candidates,catalog,8U);
    CHECK(tiny && tiny.plan.resident_bytes <= 8U && tiny.plan.resident(legacy));
    const auto zero = build_runtime_texture_residency_plan(candidates,catalog,0U);
    CHECK(zero && zero.requests.empty() && zero.plan.resident_bytes == 0U);
    auto invalid = candidates;
    ++invalid[0].bytes;
    CHECK(!build_runtime_texture_residency_plan(invalid,catalog,budget));

    RecordingDevice device;
    RuntimeTextureLibrary library;
    std::string diagnostics;
    CHECK(library.initialize(device,temp.path,&diagnostics,false));
    CHECK(library.resident_bytes() == 0U);
    auto* default_color = library.resolve(static_a,RuntimeMaterialTextureChannel::base_color);
    CHECK(default_color != nullptr && default_color->width() == 1U);
    const auto before = library.residency_generation();
    CHECK(library.set_mip_residency(plan.requests,&diagnostics));
    CHECK(library.resident_bytes() == charged && library.residency_generation() == before+1U);
    for (const auto& request : plan.requests) {
        const auto* record = catalog.find(request.resource);
        const auto decoded = catalog.load_indexed_payload(request.resource);
        CHECK(decoded);
        const auto* gpu = library.find(request.resource);
        CHECK(gpu != nullptr);
        const auto* image = static_cast<const RecordedTexture*>(gpu);
        const auto& asset = *decoded.asset;
        CHECK(image->format() == (asset.color_space == render::TextureColorSpace::srgb ?
            render::TextureFormat::rgba8_unorm_srgb : render::TextureFormat::rgba8_unorm));
        const auto w = asset.version == render::texture_asset_format_version_v2 ?
            asset.mip_levels[request.first_mip].width : asset.width;
        const auto h = asset.version == render::texture_asset_format_version_v2 ?
            asset.mip_levels[request.first_mip].height : asset.height;
        CHECK(image->width() == w && image->height() == h);
        const auto original = render::texture_mip_rgba8(asset,request.first_mip);
        CHECK(std::equal(original.begin(),original.end(),image->data.front().begin(),image->data.front().end()));
        CHECK(record != nullptr);
    }
    CHECK(library.resolve(static_a,RuntimeMaterialTextureChannel::base_color) != default_color);
    auto* exact_actor = library.find(actor);
    const auto generation = library.residency_generation();
    CHECK(library.set_mip_residency(plan.requests,&diagnostics));
    CHECK(library.residency_generation() == generation && library.find(actor) == exact_actor);
    const std::array conflict{RuntimeTextureResidencyRequest{static_a,0U},RuntimeTextureResidencyRequest{static_a,1U}};
    CHECK(!library.set_mip_residency(conflict,&diagnostics));
    CHECK(library.residency_generation() == generation && library.resident_bytes() == charged);
    CHECK(library.set_mip_residency(generous.requests,&diagnostics));
    CHECK(library.residency_generation() == generation+1U && library.find(actor) == exact_actor);
    CHECK(library.find(static_a)->width() == 513U && library.find(static_b)->height() == 513U);
    CHECK(library.resident_bytes() == generous.plan.resident_bytes);
    CHECK(library.set_mip_residency(plan.requests,&diagnostics));
    CHECK(library.resident_bytes() == charged && library.find(actor) == exact_actor);
    const std::array only_actor{actor};
    CHECK(library.set_residency(only_actor,&diagnostics));
    CHECK(library.find(static_a)==nullptr && library.resolve(static_a,RuntimeMaterialTextureChannel::base_color)==default_color);
    CHECK(library.resident_bytes() == full(actor));
    CHECK(library.set_mip_residency(plan.requests,&diagnostics));
    CHECK(library.resident_bytes()==charged && library.find(actor)==exact_actor);
    CHECK(library.resolve(static_a,RuntimeMaterialTextureChannel::base_color)!=default_color);
    std::cout<<"PASS budgeted conventional authored mip tails, exact bytes/colors, unchanged full actor, NPOT, reupload and eviction\n";
    return 0;
}
