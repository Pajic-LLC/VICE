#pragma once

#include <vice/rigid_body/rigid_body.hpp>
#include <vice/world/planetary_terrain.hpp>
#include <vice/world/spatial.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace vice::rigid_body {

struct PlanetaryTerrainPhysicsSettings {
    std::uint32_t maximum_patch_count = 64U;
    std::uint32_t maximum_vertices_per_patch = 66'049U;
    std::uint64_t maximum_triangles_per_patch = 131'072U;
    std::uint64_t maximum_active_triangles = 524'288U;
    std::uint64_t maximum_active_bytes = 96ULL * 1024ULL * 1024ULL;
    double maximum_vertex_offset_m = 20'000.0;
    double maximum_region_local_position_m = 1'000'000.0;
};

struct PlanetaryTerrainPhysicsResult {
    std::size_t created_patches = 0U;
    std::size_t updated_patches = 0U;
    std::size_t removed_patches = 0U;
    std::size_t active_patches = 0U;
    std::uint64_t active_triangles = 0U;
    std::uint64_t active_bytes = 0U;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

// Maintains Jolt static triangle-mesh patches for one active World region.
// Mesh vertices remain body-fixed and patch-local; the Jolt body transform
// supplies the current planetary pose in the region's float-local coordinate
// frame. Call sync/clear outside Coordinator::step. The Domain must outlive
// this adapter, and a given adapter may be attached to only one Domain.
class PlanetaryTerrainPhysics final {
public:
    explicit PlanetaryTerrainPhysics(PlanetaryTerrainPhysicsSettings settings = {});
    ~PlanetaryTerrainPhysics();

    PlanetaryTerrainPhysics(const PlanetaryTerrainPhysics&) = delete;
    PlanetaryTerrainPhysics& operator=(const PlanetaryTerrainPhysics&) = delete;
    PlanetaryTerrainPhysics(PlanetaryTerrainPhysics&&) = delete;
    PlanetaryTerrainPhysics& operator=(PlanetaryTerrainPhysics&&) = delete;

    [[nodiscard]] bool valid() const noexcept;

    // The input meshes must already have passed the terrain streamer and the
    // collision admission planner. Only surface vertices/indices are admitted;
    // visual skirt geometry is deliberately excluded from Jolt.
    [[nodiscard]] PlanetaryTerrainPhysicsResult sync(
        const world::RegionDesc& region,
        Domain& domain,
        const world::PlanetaryBodyDesc& body,
        const world::PlanetaryBodyPose& pose,
        std::span<const std::shared_ptr<const world::PlanetaryTerrainMesh>> meshes
    );

    [[nodiscard]] PlanetaryTerrainPhysicsResult clear(Domain& domain);

    [[nodiscard]] std::size_t patch_count() const noexcept;
    [[nodiscard]] std::uint64_t resident_triangles() const noexcept;
    [[nodiscard]] std::uint64_t resident_bytes() const noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vice::rigid_body
