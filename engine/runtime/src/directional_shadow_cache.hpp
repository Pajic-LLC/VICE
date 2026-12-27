#pragma once

#include <vice/runtime/scene.hpp>
#include "directional_shadow_tiles.hpp"

namespace vice::runtime::detail {

struct DirectionalShadowCaster {
    world::ResourceId mesh;
    std::optional<world::ResourceId> mask;
    std::array<float, 16U> model;
    std::uint64_t geometry_fingerprint;
    std::uint32_t index_count;

    // Membership is the exact same conservative light-space admission used
    // by the draw, never primary-camera visibility. Keep it outside the depth
    // comparison: changing cascade 2 membership does not affect cascade 0.
    static_assert(runtime_shadow_cascade_count <= 8U);
    std::uint8_t cascades = static_cast<std::uint8_t>((1U << runtime_shadow_cascade_count) - 1U);
    std::array<float, 4U> local_sphere{};
    std::array<ShadowTiles,runtime_shadow_cascade_count> coverage{};
    [[nodiscard]] ShadowTiles tiles(std::size_t i) const noexcept {
        return !drawn_in(i) ? 0U : (coverage[i] ? coverage[i] : all_shadow_tiles);
    }
    [[nodiscard]] bool drawn_in(std::size_t i) const noexcept {
        return (cascades & (1U << i)) != 0U;
    }
    [[nodiscard]] bool same_draw(const DirectionalShadowCaster& other) const noexcept {
        return mesh == other.mesh && mask == other.mask && model == other.model &&
               geometry_fingerprint == other.geometry_fingerprint && index_count == other.index_count;
    }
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

    // Align actual submitted sequences, not entity indices. Changes mark
    // both former and current footprints; untouched tiles retain completed depth.
    [[nodiscard]] auto dirty_shadow_tiles(const DirectionalShadowSnapshot& next) const noexcept {
        std::array<ShadowTiles, runtime_shadow_cascade_count> dirty{};
        for (std::size_t i = 0U; i < dirty.size(); ++i) {
            if (!valid[i] || projections[i] != next.projections[i]) dirty[i] = all_shadow_tiles;
        }
        if (texture_generation == next.texture_generation && casters == next.casters) return dirty;
        for (std::size_t i = 0U; i < dirty.size(); ++i) {
            std::size_t a = 0U, b = 0U;
            while (dirty[i] != all_shadow_tiles) {
                while (a < casters.size() && !casters[a].drawn_in(i)) ++a;
                while (b < next.casters.size() && !next.casters[b].drawn_in(i)) ++b;
                if (a == casters.size() && b == next.casters.size()) break;
                if (a == casters.size()) { dirty[i] |= next.casters[b++].tiles(i); continue; }
                if (b == next.casters.size()) { dirty[i] |= casters[a++].tiles(i); continue; }
                const auto& old = casters[a++];
                const auto& now = next.casters[b++];
                const auto was = old.tiles(i), will = now.tiles(i);
                if (!old.same_draw(now) || was != will || (now.mask && texture_generation != next.texture_generation))
                    dirty[i] |= was | will;
            }
        }
        return dirty;
    }

    [[nodiscard]] auto dirty_cascades(const DirectionalShadowSnapshot& next) const noexcept {
        const auto masks = dirty_shadow_tiles(next);
        std::array<bool, runtime_shadow_cascade_count> result{};
        for (std::size_t i = 0U; i < masks.size(); ++i) result[i] = masks[i] != 0U;
        return result;
    }
};

} // namespace vice::runtime::detail
