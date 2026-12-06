#pragma once

#include <vice/runtime/scene.hpp>

namespace vice::runtime::detail {

struct DirectionalShadowCaster {
    world::ResourceId mesh;
    std::optional<world::ResourceId> mask;
    std::array<float, 16U> model;
    std::uint64_t geometry_fingerprint;
    std::uint32_t index_count;

    friend bool operator==(const DirectionalShadowCaster&, const DirectionalShadowCaster&) = default;
};

struct DirectionalShadowSnapshot {
    std::array<std::array<float, 16U>, runtime_shadow_cascade_count> projections{};
    std::uint64_t texture_generation = 0U;
    std::vector<DirectionalShadowCaster> casters;
    std::array<bool, runtime_shadow_cascade_count> valid{};

    [[nodiscard]] std::array<bool, runtime_shadow_cascade_count> dirty_cascades(
        const DirectionalShadowSnapshot& next
    ) const noexcept {
        const bool same_casters = texture_generation == next.texture_generation && casters == next.casters;
        std::array<bool, runtime_shadow_cascade_count> dirty{};
        for (std::size_t i = 0U; i < dirty.size(); ++i) {
            dirty[i] = !same_casters || !valid[i] || projections[i] != next.projections[i];
        }
        return dirty;
    }
};

} // namespace vice::runtime::detail
