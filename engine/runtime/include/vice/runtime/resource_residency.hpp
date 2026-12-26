#pragma once

#include <vice/runtime/render_streaming.hpp>
#include <vice/runtime/texture.hpp>

#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace vice::runtime {

// Interactive authored actors and their presentation assets receive a bounded
// first admission within their existing region fidelity. No resource bypasses
// the configured budget.
enum class RuntimeResourceResidencyPriority : std::uint8_t { ordinary, interactive };

struct RuntimeResourceResidencyCandidate {
    world::ResourceId resource{};
    std::uint64_t bytes = 0U;
    world::RegionFidelity fidelity = world::RegionFidelity::inactive;
    RuntimeResourceResidencyPriority priority = RuntimeResourceResidencyPriority::ordinary;
    // Nearest actual camera distance among interactive uses; infinity means
    // unavailable. Ordinary resources keep the existing stable-ID ordering.
    double interactive_distance = std::numeric_limits<double>::infinity();
};

struct RuntimeResourceResidencyPlan {
    std::vector<world::ResourceId> resources;
    std::uint64_t resident_bytes = 0U;
    std::uint64_t budget_bytes = 0U;

    [[nodiscard]] bool resident(world::ResourceId resource) const noexcept;
};

struct RuntimeResourceResidencyBuildResult {
    RuntimeResourceResidencyPlan plan;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

[[nodiscard]] RuntimeResourceResidencyBuildResult build_runtime_resource_residency_plan(
    std::span<const RuntimeResourceResidencyCandidate> candidates,
    std::uint64_t budget_bytes
);

struct RuntimeTextureResidencyBuildResult {
    RuntimeResourceResidencyPlan plan;
    std::vector<RuntimeTextureResidencyRequest> requests;
    std::string diagnostics;
    [[nodiscard]] explicit operator bool() const noexcept { return diagnostics.empty(); }
};

// Preserve existing full interactive admissions; under pressure, reserve
// genuine authored parent mips before ordinary full-resolution upgrades.
[[nodiscard]] RuntimeTextureResidencyBuildResult build_runtime_texture_residency_plan(
    std::span<const RuntimeResourceResidencyCandidate> candidates,
    const CookedTextureCatalog& textures,
    std::uint64_t budget_bytes
);

struct RuntimeRenderResourceResidency {
    RuntimeResourceResidencyPlan geometry;
    RuntimeResourceResidencyPlan textures;
    std::vector<RuntimeTextureResidencyRequest> texture_requests;
};

struct RuntimeRenderResourceResidencyBuildResult {
    RuntimeRenderResourceResidency residency;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

// Typed actor roots, rig parts and validated vehicle presentation children.
// Sorted stable IDs; no arbitrary entity/UUID heuristic.
[[nodiscard]] std::vector<world::PersistentId> runtime_interactive_render_entities(
    const RuntimeRenderResidentScene& scene
);

[[nodiscard]] RuntimeRenderResourceResidencyBuildResult build_runtime_render_resource_residency(
    const RuntimeRenderResidentScene& scene,
    const CookedMeshCatalog& meshes,
    const CookedRenderMaterialCatalog& materials,
    const CookedTextureCatalog& textures,
    RuntimeRenderResourceBudgets budgets
);

[[nodiscard]] std::vector<RenderMeshInstance> filter_runtime_resident_geometry(
    std::span<const RenderMeshInstance> instances,
    const RuntimeResourceResidencyPlan& geometry
);

} // namespace vice::runtime
