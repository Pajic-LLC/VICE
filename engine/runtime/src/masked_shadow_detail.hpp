#pragma once

#include <vice/math/math.hpp>
#include <vice/render/mesh_asset.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace vice::runtime::detail {

inline constexpr std::array masked_shadow_diameters{0.025F, 0.05F, 0.10F, 0.20F, 0.40F, 0.80F};

struct MaskedShadowDetail {
    std::vector<std::uint32_t> indices;
    std::array<std::uint32_t, masked_shadow_diameters.size()> first_indices{};
};

[[nodiscard]] inline MaskedShadowDetail build_masked_shadow_detail(
    const std::span<const render::MeshVertex> vertices, const std::span<const std::uint32_t> indices
) {
    MaskedShadowDetail result;
    std::array<std::vector<std::uint32_t>, masked_shadow_diameters.size() + 1U> bins;
    for (std::size_t first = 0; first + 2U < indices.size(); first += 3U) {
        const auto face = indices.subspan(first, 3U);
        const auto edge_squared = [&vertices](const std::uint32_t a, const std::uint32_t b) {
            const auto& p = vertices[a].position;
            const auto& q = vertices[b].position;
            const float x = p[0] - q[0], y = p[1] - q[1], z = p[2] - q[2];
            return x*x + y*y + z*z;
        };
        const auto diameter_squared = std::max({
            edge_squared(face[0], face[1]), edge_squared(face[1], face[2]), edge_squared(face[2], face[0]),
        });
        const auto bin = std::ranges::find_if(masked_shadow_diameters, [&](const float diameter) {
            return diameter_squared <= diameter * diameter;
        }) - masked_shadow_diameters.begin();
        bins[bin].insert(bins[bin].end(), face.begin(), face.end());
    }
    result.indices.reserve(indices.size());
    for (std::size_t bin = 0; bin < bins.size(); ++bin) {
        result.indices.insert(result.indices.end(), bins[bin].begin(), bins[bin].end());
        if (bin < result.first_indices.size()) {
            result.first_indices[bin] = static_cast<std::uint32_t>(result.indices.size());
        }
    }
    return result;
}

// The largest singular value of the light-space XY transform bounds the
// projected diameter of a triangle even under shear or nonuniform scale.
[[nodiscard]] inline float masked_shadow_texels_per_unit(
    const math::Mat4& light_projection, const math::Mat4& model, const float map_size
) noexcept {
    const auto local_to_light = math::multiply(light_projection, model);
    float xx = 0.0F, xy = 0.0F, yy = 0.0F;
    for (std::size_t i = 0; i < 3U; ++i) {
        const auto x = local_to_light(0, i);
        const auto y = local_to_light(1, i);
        xx += x*x;
        xy += x*y;
        yy += y*y;
    }
    const float eigenvalue = 0.5F * (xx + yy + std::hypot(xx - yy, 2.0F * xy));
    return 0.5F * map_size * std::sqrt(eigenvalue);
}

[[nodiscard]] inline std::uint32_t select_masked_shadow_detail(
    const std::array<std::uint32_t, masked_shadow_diameters.size()>& first_indices,
    const std::uint32_t count, const float texels_per_unit
) noexcept {
    if (!std::isfinite(texels_per_unit) || texels_per_unit <= 0.0F) return 0U;
    // Fade the detail budget by selecting progressively smaller triangles
    // as the orthographic light-space footprint grows.
    constexpr float max_texel_diameter = 0.90F;
    for (std::size_t level = first_indices.size(); level-- > 0;) {
        const auto first = first_indices[level];
        if (first >= count / 8U && first < count &&
            masked_shadow_diameters[level] * texels_per_unit <= max_texel_diameter) {
            return first;
        }
    }
    return 0U;
}

} // namespace vice::runtime::detail
