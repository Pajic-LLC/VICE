#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace vice::render {

struct MaterialEnvironmentBindings {
    std::uint32_t source_count = 0U;
    std::uint32_t brdf_mask = 0U;
};

// Direct materials may evaluate the BRDF analytically. Each declared source
// still requires both irradiance and prefiltered reflection plus a sampler.
[[nodiscard]] constexpr std::optional<MaterialEnvironmentBindings> material_environment_bindings(
    const std::array<bool, 9U>& textures, const bool sampler
) noexcept {
    MaterialEnvironmentBindings result;
    std::uint32_t active_sources = 0U;
    for (std::uint32_t source = 0U; source < 3U; ++source) {
        const auto offset = source * 3U;
        const bool active = textures[offset];
        if (active != textures[offset + 1U] || (textures[offset + 2U] && !active)) return std::nullopt;
        if (active) active_sources |= 1U << source;
        if (textures[offset + 2U]) result.brdf_mask |= 1U << source;
    }
    if ((active_sources != 0U) != sampler) return std::nullopt;
    switch (active_sources) {
    case 0U: break;
    case 1U: result.source_count = 1U; break;
    case 7U: result.source_count = 3U; break;
    default: return std::nullopt;
    }
    return result;
}

} // namespace vice::render
