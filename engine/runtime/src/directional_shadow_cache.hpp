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

// Point shadow depth depends on light-relative geometry, never on the
// camera or emitted intensity. Compare actual draw inputs, including
// deformation and mesh subranges. Empty is a valid, cleared depth face.
struct PointShadowCaster {
    world::ResourceId mesh;
    std::array<float, 16U> model;
    std::uint64_t geometry_fingerprint;
    std::uint32_t index_count;
    std::uint32_t first_index;
    std::int32_t vertex_offset;
    friend bool operator==(const PointShadowCaster&, const PointShadowCaster&) = default;
};

struct PointShadowFace {
    std::array<float, 16U> projection{};
    std::vector<PointShadowCaster> casters;
    bool valid = false;

    [[nodiscard]] bool reusable(const PointShadowFace& next) const noexcept {
        return valid && projection == next.projection && casters == next.casters;
    }
};

using PointShadowSnapshot = std::array<std::array<PointShadowFace, runtime_point_shadow_face_count>,
                                       runtime_point_shadow_light_count>;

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
