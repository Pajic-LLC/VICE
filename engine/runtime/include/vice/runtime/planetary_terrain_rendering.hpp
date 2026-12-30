#pragma once

#include <vice/runtime/scene.hpp>
#include <vice/world/planetary_terrain.hpp>

#include <optional>
#include <string>

namespace vice::runtime {

struct RuntimePlanetaryTerrainMeshBuildResult {
    CookedMeshRecord record;
    RenderMeshInstance instance;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

// Converts one resident body-fixed CPU terrain tile into the same dense
// runtime mesh resource and RenderMeshInstance consumed by the regular VICE
// render graph. Geometry is rebased around the tile centre before conversion
// to float so global planetary coordinates never enter a GPU vertex stream.
[[nodiscard]] RuntimePlanetaryTerrainMeshBuildResult
build_runtime_planetary_terrain_mesh(
    const world::PlanetaryBodyDesc& body,
    const world::PlanetaryBodyPose& pose,
    const world::PlanetaryTerrainMesh& mesh,
    std::optional<world::ResourceId> material = std::nullopt
);

} // namespace vice::runtime
