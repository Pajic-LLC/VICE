#include <vice/runtime/ray_tracing_scene.hpp>

#include <vice/render/ray_tracing.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vice::runtime {
namespace {

[[nodiscard]] bool persistent_less(const world::PersistentId& left, const world::PersistentId& right) noexcept {
    return std::lexicographical_compare(left.bytes().begin(), left.bytes().end(), right.bytes().begin(), right.bytes().end());
}

[[nodiscard]] bool resource_less(const world::ResourceId& left, const world::ResourceId& right) noexcept {
    return persistent_less(left.value, right.value);
}

[[nodiscard]] bool valid_mesh_for_ray_tracing(const CookedMeshRecord& mesh) noexcept {
    if (!mesh.resource_id.valid() || mesh.vertex_count() < 3U || mesh.index_count() < 3U ||
        mesh.index_count() % 3U != 0U || mesh.vertex_count() > std::numeric_limits<std::uint32_t>::max() ||
        mesh.index_count() > std::numeric_limits<std::uint32_t>::max()) return false;
    if (mesh.static_backing) return mesh.static_backing->identity.stable_id == mesh.resource_id.value.bytes() &&
        mesh.static_backing->identity.stable_id == mesh.asset.stable_id &&
        mesh.static_backing->identity.source_fingerprint == mesh.asset.source_fingerprint;
    return std::all_of(mesh.asset.indices.begin(), mesh.asset.indices.end(), [&](const auto index) {
        return static_cast<std::size_t>(index) < mesh.vertex_count();
    });
}

[[nodiscard]] RuntimeRayTracingBlasKey blas_key(const CookedMeshRecord& mesh) noexcept {
    return RuntimeRayTracingBlasKey{.mesh = mesh.resource_id, .stable_id = mesh.asset.stable_id,
        .source_fingerprint = mesh.asset.source_fingerprint,
        .vertex_count = static_cast<std::uint32_t>(mesh.vertex_count()),
        .index_count = static_cast<std::uint32_t>(mesh.index_count())};
}

[[nodiscard]] std::uint32_t instance_hash24(const RenderMeshInstance& instance) noexcept {
    std::uint32_t hash = 2166136261U;
    for (const auto byte : instance.entity.bytes()) {
        hash ^= static_cast<std::uint32_t>(byte);
        hash *= 16777619U;
    }
    if (instance.geometry_node_index != render::virtual_geometry_invalid_node) {
        hash ^= instance.geometry_node_index;
        hash *= 16777619U;
    }
    hash ^= hash >> 16U;
    return hash & render::acceleration_structure_instance_id_max;
}

[[nodiscard]] std::array<float, 12> portable_transform(
    const RenderMeshInstance& instance,
    const std::optional<world::GlobalPosition> origin
) noexcept {
    const math::Mat4 model = origin.has_value()
        ? runtime_model_matrix_relative_to(instance, *origin)
        : runtime_model_matrix(instance);
    return {model(0U,0U), model(0U,1U), model(0U,2U), model(0U,3U), model(1U,0U), model(1U,1U),
        model(1U,2U), model(1U,3U), model(2U,0U), model(2U,1U), model(2U,2U), model(2U,3U)};
}

RuntimeRayTracingScenePlan build_plan(
    const std::span<const RenderMeshInstance> instances,
    const std::span<const CookedMeshRecord> meshes,
    const std::optional<world::GlobalPosition> origin
) {
    RuntimeRayTracingScenePlan result;
    if (instances.empty()) return result;
    if (instances.size() > static_cast<std::size_t>(render::acceleration_structure_instance_id_max) + 1U ||
        instances.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
        result.diagnostics = "Runtime ray tracing scene exceeds the portable instance-index range.";
        return result;
    }
    if (origin.has_value() && !world::finite(*origin)) {
        result.diagnostics = "Runtime ray tracing scene received a non-finite camera-relative origin.";
        return result;
    }

    std::vector<const RenderMeshInstance*> ordered_instances;
    ordered_instances.reserve(instances.size());
    for (const auto& instance : instances) {
        if (instance.entity.is_nil() || !instance.mesh.valid()) {
            result.diagnostics = "Runtime ray tracing scene contains an invalid entity or mesh identity."; return result;
        }
        ordered_instances.push_back(&instance);
    }

    std::sort(ordered_instances.begin(), ordered_instances.end(), [](const auto* left, const auto* right) {
        if (left->entity != right->entity) return persistent_less(left->entity, right->entity);
        return left->geometry_node_index < right->geometry_node_index;
    });
    for (std::size_t index = 1U; index < ordered_instances.size(); ++index) {
        const auto& previous = *ordered_instances[index - 1U];
        const auto& current = *ordered_instances[index];
        if (previous.entity != current.entity) continue;
        // One authored entity can submit multiple pieces selected from its mesh hierarchy.
        // Unsplit entities and repeated pieces still indicate an invalid scene.
        if (previous.geometry_node_index == current.geometry_node_index ||
            current.geometry_node_index == render::virtual_geometry_invalid_node) {
            result.diagnostics = "Runtime ray tracing scene contains a duplicate entity or geometry piece.";
            return result;
        }
    }

    // Keep sorted BLAS order and first matching catalog record unchanged.
    // Never iterate the hash tables to assign persistent IDs or TLAS slots.
    std::unordered_map<world::ResourceId, const CookedMeshRecord*, world::ResourceIdHash> catalog;
    catalog.reserve(meshes.size());
    for (const auto& mesh : meshes) catalog.try_emplace(mesh.resource_id, &mesh);

    std::vector<world::ResourceId> resources;
    resources.reserve(instances.size());
    for (const auto* instance : ordered_instances) resources.push_back(instance->mesh);
    std::sort(resources.begin(), resources.end(), resource_less);
    resources.erase(std::unique(resources.begin(), resources.end()), resources.end());

    result.blases.reserve(resources.size());
    // A BLAS is shared by every instance of its mesh. Validate the index stream
    // once per distinct mesh, before any instance refers to the plan.
    for (const auto resource : resources) {
        const auto found = catalog.find(resource);
        const auto* mesh = found == catalog.end() ? nullptr : found->second;
        if (mesh == nullptr) {
            result.diagnostics = "Runtime ray tracing scene could not resolve mesh `" + resource.value.to_string() + "`.";
            result.blases.clear();
            return result;
        }
        if (!valid_mesh_for_ray_tracing(*mesh)) {
            result.diagnostics = "Runtime ray tracing scene rejected malformed mesh `" + resource.value.to_string() + "`.";
            result.blases.clear();
            return result;
        }
        result.blases.push_back(RuntimeRayTracingBlasPlan{.key = blas_key(*mesh)});
    }

    std::unordered_set<std::uint32_t> used_ids;
    used_ids.reserve(ordered_instances.size());
    result.instances.reserve(ordered_instances.size());
    result.scene_instance_indices.reserve(ordered_instances.size());
    for (const auto* instance : ordered_instances) {
        const auto mesh = std::lower_bound(resources.begin(), resources.end(), instance->mesh, resource_less);
        std::uint32_t instance_id = instance_hash24(*instance);
        while (!used_ids.insert(instance_id).second) {
            instance_id = instance_id == render::acceleration_structure_instance_id_max ? 0U : instance_id + 1U;
        }

        result.instances.push_back(RuntimeRayTracingInstancePlan{.entity = instance->entity, .instance_id = instance_id,
            .blas_index = static_cast<std::uint32_t>(mesh - resources.begin()), .transform = portable_transform(*instance, origin)});
        result.scene_instance_indices.push_back(static_cast<std::uint32_t>(instance - instances.data()));
    }

    return result;
}

} // namespace

RuntimeRayTracingScenePlan build_runtime_ray_tracing_scene_plan(
    const std::span<const RenderMeshInstance> instances,
    const std::span<const CookedMeshRecord> meshes
) {
    return build_plan(instances, meshes, std::nullopt);
}

RuntimeRayTracingScenePlan build_runtime_ray_tracing_scene_plan(
    const std::span<const RenderMeshInstance> instances,
    const std::span<const CookedMeshRecord> meshes,
    const world::GlobalPosition origin
) {
    return build_plan(instances, meshes, origin);
}

} // namespace vice::runtime
