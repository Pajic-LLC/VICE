#pragma once

#include <vice/runtime/render_residency.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/runtime/presentation_proxies.hpp>

#include <optional>
#include <string>
#include <vector>

namespace vice::runtime {

struct RuntimeRenderResidentScene {
    world::WorldSnapshot snapshot;
    RuntimeRenderResidencyPlan residency;
    std::vector<RenderMeshInstance> meshes;
    std::vector<RuntimeLight> lights;
    std::optional<ProxyMeshListReceipt> presentation_proxy_receipt;
    std::vector<RuntimeReflectionProbe> reflection_probes;
    // Authored render-only vehicle children admitted by the public vehicle
    // importer relation contract. Entity IDs survive skin/geometry aliases.
    std::vector<world::PersistentId> additional_interactive_entities;
    // The actual local runtime camera (including attachment), not a game ID.
    std::optional<world::GlobalPosition> interactive_camera_position;
};

struct RuntimeRenderResidentSceneBuildResult {
    RuntimeRenderResidentScene scene;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

[[nodiscard]] RuntimeRenderResidentSceneBuildResult build_runtime_render_resident_scene(
    const world::World& world
);

[[nodiscard]] RuntimeRenderResidentSceneBuildResult build_runtime_render_resident_scene(
    const world::World& world,
    float aspect_ratio
);

[[nodiscard]] RuntimeRenderResidentSceneBuildResult build_runtime_render_resident_scene(
    const world::World& world,float aspect_ratio,PresentationProxyRegistry& proxies,
    std::uint64_t activation,std::uint64_t render_frame,ProxyMeshCatalogueView catalogue,
    FinalVisualNodeReader final_nodes={});

} // namespace vice::runtime
