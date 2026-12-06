#pragma once

#include <vice/runtime/gpu_meshlet_table.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace vice::runtime::detail {

struct MaskedShadowIndexRange {
    std::uint32_t first = 0U;
    std::uint32_t count = 0U;
    math::Vec3 center{};
    math::Vec3 half_extent{};
};

[[nodiscard]] inline std::vector<MaskedShadowIndexRange> build_masked_shadow_ranges(
    std::span<const RuntimeGpuMeshletRecord> meshlets,
    const std::uint32_t mesh_index_count
) {
    // Keep wide contiguous ranges so a caster that straddles a split does not
    // pay the cost of one draw per meshlet.
    constexpr std::size_t meshlets_per_range = 48U;
    if (meshlets.size() <= meshlets_per_range) return {};

    std::vector<MaskedShadowIndexRange> ranges;
    std::uint32_t next_index = 0U;
    for (std::size_t first = 0U; first < meshlets.size(); first += meshlets_per_range) {
        auto& range = ranges.emplace_back();
        range.first = next_index;
        std::array<float, 3U> low;
        std::array<float, 3U> high;
        low.fill(std::numeric_limits<float>::infinity());
        high.fill(-std::numeric_limits<float>::infinity());
        const auto count = std::min(meshlets_per_range, meshlets.size() - first);
        for (const auto& meshlet : meshlets.subspan(first, count)) {
            if (meshlet.source_first_index != next_index || next_index > mesh_index_count ||
                meshlet.source_index_count > mesh_index_count - next_index) return {};
            next_index += meshlet.source_index_count;
            const float radius = meshlet.bounds_center_radius[3];
            for (std::size_t axis = 0U; axis < low.size(); ++axis) {
                const float center = meshlet.bounds_center_radius[axis];
                low[axis] = std::min(low[axis], center - radius);
                high[axis] = std::max(high[axis], center + radius);
            }
        }
        range.count = next_index - range.first;
        range.center = {(low[0]+high[0])*.5F,(low[1]+high[1])*.5F,(low[2]+high[2])*.5F};
        range.half_extent = {(high[0]-low[0])*.5F,(high[1]-low[1])*.5F,(high[2]-low[2])*.5F};
    }
    if (next_index != mesh_index_count) return {};
    return ranges;
}

[[nodiscard]] inline bool masked_shadow_range_intersects(
    const math::Mat4& local_to_clip,
    const MaskedShadowIndexRange& range
) noexcept {
    for (std::size_t axis = 0U; axis < 3U; ++axis) {
        const math::Vec3 row{local_to_clip(axis,0),local_to_clip(axis,1),local_to_clip(axis,2)};
        const float center = math::dot(row,range.center) + local_to_clip(axis,3);
        const float extent = std::abs(row.x)*range.half_extent.x +
            std::abs(row.y)*range.half_extent.y + std::abs(row.z)*range.half_extent.z + 2e-5F;
        const float low = axis == 2U ? 0.F : -1.F;
        if (center + extent < low || center - extent > 1.F) return false;
    }
    return true;
}

} // namespace vice::runtime::detail
