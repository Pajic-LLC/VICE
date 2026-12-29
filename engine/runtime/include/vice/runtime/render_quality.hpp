#pragma once

#include <vice/render/rhi.hpp>

#include <cstdint>
#include <optional>
#include <string_view>

namespace vice::runtime {

class RuntimeSceneRenderer;

enum class RenderQualityTier : std::uint8_t {
    automatic = 0,
    low = 1,
    medium = 2,
    high = 3,
    ultra = 4,
};

[[nodiscard]] constexpr std::string_view render_quality_tier_name(
    const RenderQualityTier tier
) noexcept {
    switch (tier) {
    case RenderQualityTier::automatic: return "automatic";
    case RenderQualityTier::low: return "low";
    case RenderQualityTier::medium: return "medium";
    case RenderQualityTier::high: return "high";
    case RenderQualityTier::ultra: return "ultra";
    }
    return "unknown";
}

[[nodiscard]] std::optional<RenderQualityTier> parse_render_quality_tier(
    std::string_view name
) noexcept;

// Hardware ray tracing selects the full ray-traced tier. Devices that can
// trace rays only in software, or that cannot trace at all, select the
// playable cascaded tier.
[[nodiscard]] RenderQualityTier select_default_render_quality_tier(
    const render::DeviceCapabilities& capabilities
) noexcept;

// Software ray tracing is deliberately an explicit development opt-in:
// VICE_EXPERIMENTAL_SOFTWARE_RAY_TRACING=1.
[[nodiscard]] bool experimental_software_ray_tracing_enabled() noexcept;

[[nodiscard]] RenderQualityTier resolve_render_quality_tier(
    RenderQualityTier requested,
    const render::DeviceCapabilities& capabilities,
    bool allow_software_ray_tracing = false
) noexcept;

[[nodiscard]] bool apply_render_quality_tier(
    RuntimeSceneRenderer& renderer,
    RenderQualityTier tier,
    std::string* diagnostics = nullptr
);

} // namespace vice::runtime
