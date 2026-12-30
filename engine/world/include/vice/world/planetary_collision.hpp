#pragma once

#include <vice/world/planetary_terrain.hpp>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vice::world {

struct PlanetaryCollisionPatchCandidate {
    PlanetaryTerrainTileId tile{};
    GlobalPosition bounds_center{};
    double bounds_radius_m = 0.0;
    std::uint64_t triangle_count = 0U;
    std::uint64_t resident_bytes = 0U;
};

struct PlanetaryCollisionAdmissionSettings {
    // Only terrain patches whose conservative bounds intersect this radius
    // around the simulation focus can enter near-field collision.
    double maximum_surface_distance_m = 2'000.0;
    std::uint32_t maximum_patch_count = 32U;
    std::uint64_t maximum_triangle_count = 250'000U;
    std::uint64_t maximum_resident_bytes = 64U * 1024U * 1024U;
};

struct PlanetaryCollisionAdmissionPlan {
    std::vector<PlanetaryTerrainTileId> admitted_tiles;
    std::uint64_t admitted_triangles = 0U;
    std::uint64_t admitted_bytes = 0U;
    std::uint32_t considered_candidates = 0U;
    std::uint32_t rejected_by_distance = 0U;
    std::uint32_t rejected_by_budget = 0U;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

// Builds conservative global bounds and collision-only budgets from a resident
// CPU tile. Skirt vertices/indices are deliberately excluded from collision.
[[nodiscard]] std::optional<PlanetaryCollisionPatchCandidate>
make_planetary_collision_patch_candidate(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    const PlanetaryTerrainMesh& mesh
);

// Deterministic nearest-first near-field admission. The returned plan is an
// admission decision only; a physics backend must still cook/submit local
// collision shapes and retain the corresponding tile residency.
[[nodiscard]] PlanetaryCollisionAdmissionPlan plan_planetary_collision_patches(
    std::span<const PlanetaryCollisionPatchCandidate> candidates,
    GlobalPosition simulation_focus,
    const PlanetaryCollisionAdmissionSettings& settings
);

} // namespace vice::world
