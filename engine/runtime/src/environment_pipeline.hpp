#pragma once

#include "procedural_sky_ibl.hpp"

#include <vice/render/environment_asset.hpp>
#include <vice/render/rhi.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/world/resource.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace vice::runtime::detail {

struct RuntimeEnvironmentBinding {
    world::ResourceId resource_id{};
    render::EnvironmentScope scope = render::EnvironmentScope::global;
    render::Texture* irradiance = nullptr;
    render::Texture* specular = nullptr;
    render::Texture* brdf_lut = nullptr;
    render::Sampler* sampler = nullptr;
    float intensity = 0.0F;
    float background_intensity = 0.0F;
    std::optional<float> aerial_density_per_meter{};
    // Authored weather preset from the environment source, if any.
    std::optional<std::uint8_t> weather_preset{};
    float rotation_radians = 0.0F;
    float max_specular_lod = 0.0F;
    bool available = false;
    // Cooked `.venvc` skies own night lighting, aerial density, and panorama
    // backgrounds. The runtime procedural fallback supplies IBL only.
    bool authored = false;
};

class RuntimeEnvironment final {
public:
    RuntimeEnvironment();
    ~RuntimeEnvironment();

    RuntimeEnvironment(const RuntimeEnvironment&) = delete;
    RuntimeEnvironment& operator=(const RuntimeEnvironment&) = delete;
    RuntimeEnvironment(RuntimeEnvironment&&) noexcept;
    RuntimeEnvironment& operator=(RuntimeEnvironment&&) noexcept;

    [[nodiscard]] bool initialize(
        render::Device& device,
        const std::filesystem::path& content_root,
        std::string* diagnostics = nullptr
    );

    [[nodiscard]] RuntimeEnvironmentBinding binding() const noexcept;
    [[nodiscard]] RuntimeEnvironmentBinding binding(world::ResourceId resource_id) const noexcept;

    // Rebuilds the procedural sky IBL when no cooked global environment exists
    // and the atmosphere lighting state has changed.
    [[nodiscard]] bool sync_procedural_sky(
        const RuntimeAtmosphereFrame& atmosphere,
        std::string* diagnostics = nullptr
    );

private:
    struct State;
    std::unique_ptr<State> state_;

    [[nodiscard]] bool install_procedural_sky(
        const RuntimeAtmosphereFrame& atmosphere,
        std::string* diagnostics
    );
    [[nodiscard]] bool upload_procedural_maps(const ProceduralSkyIblMaps& maps, bool create_textures);
};

} // namespace vice::runtime::detail
