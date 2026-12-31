#include "environment_pipeline.hpp"
#include "procedural_sky_ibl.hpp"

#include <vice/core/log.hpp>
#include <vice/render/environment_asset.hpp>
#include <vice/world/persistent_id.hpp>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace vice::runtime::detail {
namespace {

[[nodiscard]] constexpr std::uint32_t mip_extent(std::uint32_t extent, std::uint32_t level) noexcept {
    while (level-- > 0U && extent > 1U) extent /= 2U;
    return extent == 0U ? 1U : extent;
}

[[nodiscard]] std::unique_ptr<render::Texture> create_rgba16f_texture(
    render::Device& device,
    const std::uint32_t width,
    const std::uint32_t height,
    const std::uint32_t mip_levels,
    const std::string_view debug_name
) {
    render::TextureDesc desc;
    desc.dimension = render::TextureDimension::d2;
    desc.width = width;
    desc.height = height;
    desc.depth = 1U;
    desc.mip_levels = mip_levels;
    desc.array_layers = 1U;
    desc.sample_count = 1U;
    desc.format = render::TextureFormat::rgba16_float;
    desc.usage = render::TextureUsage::sampled | render::TextureUsage::copy_destination;
    desc.debug_name = debug_name;
    return device.create_texture(desc);
}

[[nodiscard]] bool upload_single_mip(
    render::Texture& texture,
    const std::span<const std::byte> bytes,
    const std::uint32_t width,
    const std::uint32_t mip_level
) {
    return texture.write_2d(bytes, static_cast<std::uint64_t>(width) * 8U, mip_level);
}

} // namespace

struct RuntimeEnvironment::State {
    struct EnvironmentGpu {
        world::ResourceId resource_id{};
        render::EnvironmentScope scope = render::EnvironmentScope::global;
        std::unique_ptr<render::Texture> irradiance;
        std::unique_ptr<render::Texture> specular;
        std::unique_ptr<render::Texture> brdf_lut;
        float intensity = 0.0F;
        float background_intensity = 0.0F;
        std::optional<float> aerial_density_per_meter{};
        std::optional<std::uint8_t> weather_preset{};
        float rotation_radians = 0.0F;
        float max_specular_lod = 0.0F;
        bool authored = true;
    };

    std::vector<EnvironmentGpu> environments;
    std::unique_ptr<render::Sampler> sampler;
    std::optional<std::size_t> global_index;
    std::optional<std::size_t> procedural_index;
    render::Device* device = nullptr;
    std::uint64_t procedural_fingerprint = 0U;
    ProceduralSkyIblDesc procedural_desc{};

    [[nodiscard]] RuntimeEnvironmentBinding make_binding(const EnvironmentGpu& environment) const noexcept {
        return RuntimeEnvironmentBinding{
            .resource_id = environment.resource_id,
            .scope = environment.scope,
            .irradiance = environment.irradiance.get(),
            .specular = environment.specular.get(),
            .brdf_lut = environment.brdf_lut.get(),
            .sampler = sampler.get(),
            .intensity = environment.intensity,
            .background_intensity = environment.background_intensity,
            .aerial_density_per_meter = environment.aerial_density_per_meter,
            .weather_preset = environment.weather_preset,
            .rotation_radians = environment.rotation_radians,
            .max_specular_lod = environment.max_specular_lod,
            .available = true,
            .authored = environment.authored,
        };
    }
};

[[nodiscard]] world::ResourceId procedural_sky_resource_id() noexcept {
    return world::ResourceId{world::PersistentId{world::PersistentId::Bytes{
        0x56U, 0x49U, 0x43U, 0x45U, 0x53U, 0x4bU, 0x59U, 0x49U,
        0x42U, 0x4cU, 0x00U, 0x01U, 0x00U, 0x00U, 0x00U, 0x01U,
    }}};
}

[[nodiscard]] bool upload_specular_mips(
    render::Texture& texture,
    const std::span<const std::byte> bytes,
    const std::uint32_t width,
    const std::uint32_t height,
    const std::uint32_t mip_levels
) {
    std::size_t offset = 0U;
    for (std::uint32_t mip = 0U; mip < mip_levels; ++mip) {
        const std::uint32_t mip_width = mip_extent(width, mip);
        const std::uint32_t mip_height = mip_extent(height, mip);
        const std::size_t level_bytes = static_cast<std::size_t>(mip_width) * mip_height * 8U;
        if (offset > bytes.size() || level_bytes > bytes.size() - offset ||
            !upload_single_mip(texture, bytes.subspan(offset, level_bytes), mip_width, mip)) {
            return false;
        }
        offset += level_bytes;
        static_cast<void>(mip_height);
    }
    return offset == bytes.size();
}

bool RuntimeEnvironment::upload_procedural_maps(
    const ProceduralSkyIblMaps& maps,
    const bool create_textures
) {
    if (state_ == nullptr || state_->device == nullptr || !state_->procedural_index.has_value()) return false;
    auto& gpu = state_->environments[*state_->procedural_index];
    if (create_textures) {
        gpu.irradiance = create_rgba16f_texture(
            *state_->device, maps.desc.irradiance_width, maps.desc.irradiance_height, 1U,
            "VICE Runtime procedural sky irradiance"
        );
        gpu.specular = create_rgba16f_texture(
            *state_->device, maps.desc.specular_width, maps.desc.specular_height,
            maps.desc.specular_mip_levels, "VICE Runtime procedural sky specular"
        );
        gpu.brdf_lut = create_rgba16f_texture(
            *state_->device, maps.desc.brdf_lut_size, maps.desc.brdf_lut_size, 1U,
            "VICE Runtime procedural sky BRDF LUT"
        );
        if (!gpu.irradiance || !gpu.specular || !gpu.brdf_lut) return false;
    }
    return gpu.irradiance && gpu.specular && gpu.brdf_lut &&
        upload_single_mip(*gpu.irradiance, maps.irradiance_rgba16f, maps.desc.irradiance_width, 0U) &&
        upload_single_mip(*gpu.brdf_lut, maps.brdf_lut_rgba16f, maps.desc.brdf_lut_size, 0U) &&
        upload_specular_mips(
            *gpu.specular, maps.specular_rgba16f, maps.desc.specular_width,
            maps.desc.specular_height, maps.desc.specular_mip_levels
        );
}

bool RuntimeEnvironment::install_procedural_sky(
    const RuntimeAtmosphereFrame& atmosphere,
    std::string* const diagnostics
) {
    const auto fail = [&](std::string message) {
        if (diagnostics != nullptr) *diagnostics = std::move(message);
        return false;
    };
    if (state_ == nullptr || state_->device == nullptr) {
        return fail("Runtime environment state is unavailable.");
    }
    if (!state_->sampler) {
        render::SamplerDesc sampler_desc;
        sampler_desc.min_filter = render::Filter::linear;
        sampler_desc.mag_filter = render::Filter::linear;
        sampler_desc.mip_filter = render::Filter::linear;
        sampler_desc.address_u = render::AddressMode::repeat;
        sampler_desc.address_v = render::AddressMode::clamp_to_edge;
        sampler_desc.address_w = render::AddressMode::clamp_to_edge;
        sampler_desc.max_anisotropy = 1U;
        sampler_desc.debug_name = "VICE Runtime environment sampler";
        state_->sampler = state_->device->create_sampler(sampler_desc);
        if (!state_->sampler) return fail("Could not create Runtime environment sampler.");
    }
    const auto maps = build_procedural_sky_ibl(atmosphere, state_->procedural_desc);
    State::EnvironmentGpu gpu;
    gpu.resource_id = procedural_sky_resource_id();
    gpu.scope = render::EnvironmentScope::global;
    gpu.intensity = 1.0F;
    gpu.background_intensity = 0.0F;
    gpu.rotation_radians = 0.0F;
    gpu.max_specular_lod = static_cast<float>(maps.desc.specular_mip_levels - 1U);
    gpu.authored = false;
    state_->environments.push_back(std::move(gpu));
    state_->procedural_index = state_->environments.size() - 1U;
    if (!state_->global_index.has_value()) {
        state_->global_index = state_->procedural_index;
    }
    if (!upload_procedural_maps(maps, true)) {
        return fail("Could not upload Runtime procedural sky IBL.");
    }
    state_->procedural_fingerprint = procedural_sky_ibl_fingerprint(atmosphere);
    return true;
}

RuntimeEnvironment::RuntimeEnvironment() : state_{std::make_unique<State>()} {}
RuntimeEnvironment::~RuntimeEnvironment() = default;
RuntimeEnvironment::RuntimeEnvironment(RuntimeEnvironment&&) noexcept = default;
RuntimeEnvironment& RuntimeEnvironment::operator=(RuntimeEnvironment&&) noexcept = default;

bool RuntimeEnvironment::initialize(
    render::Device& device,
    const std::filesystem::path& content_root,
    std::string* const diagnostics
) {
    const auto fail = [&](std::string message) {
        if (diagnostics != nullptr) *diagnostics = std::move(message);
        return false;
    };
    if (state_ == nullptr) return fail("Runtime environment state is unavailable.");

    *state_ = State{};
    state_->device = &device;
    std::error_code error;
    if (content_root.empty() || !std::filesystem::is_directory(content_root, error)) {
        return fail(error
            ? "Could not inspect Runtime content root for environments: " + error.message()
            : "Runtime content root is unavailable for environment discovery.");
    }

    std::vector<std::filesystem::path> environment_paths;
    std::filesystem::recursive_directory_iterator iterator{
        content_root,
        std::filesystem::directory_options::skip_permission_denied,
        error,
    };
    const std::filesystem::recursive_directory_iterator end;
    if (error) return fail("Could not enumerate Runtime environments: " + error.message());
    for (; iterator != end; iterator.increment(error)) {
        if (error) return fail("Could not enumerate Runtime environments: " + error.message());
        if (iterator->is_regular_file() && iterator->path().extension() == ".venvc") {
            environment_paths.push_back(iterator->path());
        }
    }
    std::sort(environment_paths.begin(), environment_paths.end());
    if (environment_paths.empty()) {
        if (!install_procedural_sky(RuntimeAtmosphereFrame{}, diagnostics)) {
            return false;
        }
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    render::SamplerDesc sampler_desc;
    sampler_desc.min_filter = render::Filter::linear;
    sampler_desc.mag_filter = render::Filter::linear;
    sampler_desc.mip_filter = render::Filter::linear;
    sampler_desc.address_u = render::AddressMode::repeat;
    sampler_desc.address_v = render::AddressMode::clamp_to_edge;
    sampler_desc.address_w = render::AddressMode::clamp_to_edge;
    sampler_desc.max_anisotropy = 1U;
    sampler_desc.debug_name = "VICE Runtime environment sampler";
    state_->sampler = device.create_sampler(sampler_desc);
    if (!state_->sampler) return fail("Could not create Runtime environment sampler.");

    std::unordered_set<world::ResourceId, world::ResourceIdHash> seen;
    state_->environments.reserve(environment_paths.size());
    for (const auto& path : environment_paths) {
        auto loaded = render::load_environment_asset(path);
        if (!loaded.asset.has_value()) {
            return fail("Could not load Runtime environment `" + path.generic_string() + "`: " + loaded.diagnostics);
        }
        const auto& asset = *loaded.asset;
        const world::ResourceId resource_id{world::PersistentId{asset.stable_id}};
        if (!resource_id.valid() || !seen.insert(resource_id).second) {
            return fail("Runtime environments contain an invalid or duplicate stable ID.");
        }
        State::EnvironmentGpu gpu;
        gpu.resource_id = resource_id;
        gpu.scope = asset.scope;
        gpu.irradiance = create_rgba16f_texture(device, asset.irradiance_width, asset.irradiance_height, 1U,
            "VICE Runtime environment irradiance");
        gpu.specular = create_rgba16f_texture(device, asset.specular_width, asset.specular_height,
            asset.specular_mip_levels, "VICE Runtime environment specular");
        gpu.brdf_lut = create_rgba16f_texture(device, asset.brdf_lut_size, asset.brdf_lut_size, 1U,
            "VICE Runtime environment BRDF LUT");
        if (!gpu.irradiance || !gpu.specular || !gpu.brdf_lut) {
            return fail("Could not create Runtime environment textures.");
        }
        if (!upload_single_mip(*gpu.irradiance, asset.irradiance_rgba16f, asset.irradiance_width, 0U) ||
            !upload_single_mip(*gpu.brdf_lut, asset.brdf_lut_rgba16f, asset.brdf_lut_size, 0U)) {
            return fail("Could not upload Runtime environment irradiance or BRDF data.");
        }

        std::size_t specular_offset = 0U;
        for (std::uint32_t mip = 0U; mip < asset.specular_mip_levels; ++mip) {
            const std::uint32_t width = mip_extent(asset.specular_width, mip);
            const std::uint32_t height = mip_extent(asset.specular_height, mip);
            const std::size_t level_bytes = static_cast<std::size_t>(width) * height * 8U;
            if (specular_offset > asset.specular_rgba16f.size() ||
                level_bytes > asset.specular_rgba16f.size() - specular_offset ||
                !upload_single_mip(*gpu.specular,
                    std::span<const std::byte>{asset.specular_rgba16f}.subspan(specular_offset, level_bytes),
                    width, mip)) {
                return fail("Could not upload Runtime environment specular mip " + std::to_string(mip) + ".");
            }
            specular_offset += level_bytes;
        }
        if (specular_offset != asset.specular_rgba16f.size()) {
            return fail("Runtime environment specular mip payload has trailing data.");
        }
        gpu.intensity = asset.intensity;
        gpu.background_intensity = asset.background_intensity;
        gpu.aerial_density_per_meter = asset.aerial_density_per_meter;
        gpu.weather_preset = asset.weather_preset;
        gpu.rotation_radians = asset.rotation_radians;
        gpu.max_specular_lod = static_cast<float>(asset.specular_mip_levels - 1U);
        gpu.authored = true;
        if (gpu.scope == render::EnvironmentScope::global) {
            static std::atomic<bool> panorama_deprecation_logged{false};
            if (!panorama_deprecation_logged.exchange(true, std::memory_order_relaxed)) {
                core::log(
                    core::LogLevel::warning,
                    "VICE Runtime: authored global .venv panorama image in '" +
                        path.generic_string() +
                        "' is deprecated and ignored for sky radiance and sky IBL; "
                        "the engine's physical sky simulation owns the sky. "
                        "Non-sky fields (such as weather and aerial density) still apply."
                );
            }
            if (!state_->global_index) {
                state_->global_index = state_->environments.size();
            }
        }
        state_->environments.push_back(std::move(gpu));
    }

    if (!install_procedural_sky(RuntimeAtmosphereFrame{}, diagnostics)) {
        return false;
    }

    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

RuntimeEnvironmentBinding RuntimeEnvironment::binding() const noexcept {
    if (state_ == nullptr || !state_->global_index.has_value()) return {};
    return state_->make_binding(state_->environments[*state_->global_index]);
}

RuntimeEnvironmentBinding RuntimeEnvironment::binding(const world::ResourceId resource_id) const noexcept {
    if (state_ == nullptr || !resource_id.valid()) return {};
    const auto found = std::find_if(state_->environments.begin(), state_->environments.end(),
        [resource_id](const auto& environment) { return environment.resource_id == resource_id; });
    return found == state_->environments.end() ? RuntimeEnvironmentBinding{} : state_->make_binding(*found);
}

RuntimeEnvironmentBinding RuntimeEnvironment::procedural_sky_binding() const noexcept {
    if (state_ == nullptr || !state_->procedural_index.has_value()) return {};
    return state_->make_binding(state_->environments[*state_->procedural_index]);
}

bool RuntimeEnvironment::sync_procedural_sky(
    const RuntimeAtmosphereFrame& atmosphere,
    std::string* const diagnostics
) {
    const auto fail = [&](std::string message) {
        if (diagnostics != nullptr) *diagnostics = std::move(message);
        return false;
    };
    if (state_ == nullptr) return fail("Runtime environment state is unavailable.");
    if (!state_->procedural_index.has_value()) {
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }
    const auto fingerprint = procedural_sky_ibl_fingerprint(atmosphere);
    if (fingerprint == state_->procedural_fingerprint) {
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }
    const auto maps = build_procedural_sky_ibl(atmosphere, state_->procedural_desc);
    if (!upload_procedural_maps(maps, false)) {
        return fail("Could not refresh Runtime procedural sky IBL.");
    }
    state_->procedural_fingerprint = fingerprint;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

} // namespace vice::runtime::detail
