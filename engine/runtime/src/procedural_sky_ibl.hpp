#pragma once

#include <vice/runtime/scene.hpp>

#include <cstdint>
#include <vector>

namespace vice::runtime::detail {

struct ProceduralSkyIblDesc {
    std::uint32_t panorama_width = 128U;
    std::uint32_t panorama_height = 64U;
    std::uint32_t irradiance_width = 32U;
    std::uint32_t irradiance_height = 16U;
    std::uint32_t specular_width = 128U;
    std::uint32_t specular_height = 64U;
    std::uint32_t specular_mip_levels = 6U;
    std::uint32_t brdf_lut_size = 64U;
    std::uint32_t sample_count = 64U;
};

struct ProceduralSkyIblMaps {
    ProceduralSkyIblDesc desc{};
    std::vector<std::byte> irradiance_rgba16f;
    std::vector<std::byte> specular_rgba16f;
    std::vector<std::byte> brdf_lut_rgba16f;
};

// Builds split-sum IBL maps from the same procedural atmosphere the sky pass
// draws. The solar disk is omitted so the directional light remains the only
// direct sun source.
[[nodiscard]] ProceduralSkyIblMaps build_procedural_sky_ibl(
    const RuntimeAtmosphereFrame& atmosphere,
    const ProceduralSkyIblDesc& desc = {}
);

[[nodiscard]] std::uint64_t procedural_sky_ibl_fingerprint(
    const RuntimeAtmosphereFrame& atmosphere
) noexcept;

} // namespace vice::runtime::detail
