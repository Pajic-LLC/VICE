#include <vice/runtime/ray_tracing_scene_executor.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <utility>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vice::runtime {
namespace {

[[nodiscard]] bool same_instance_topology(
    const std::span<const RuntimeRayTracingInstancePlan> previous_instances,
    const std::span<const RuntimeRayTracingInstancePlan> current_instances
) noexcept {
    if (previous_instances.size() != current_instances.size()) return false;
    for (std::size_t index = 0U; index < current_instances.size(); ++index) {
        const auto& previous = previous_instances[index];
        const auto& current = current_instances[index];
        if (previous.entity != current.entity ||
            previous.instance_id != current.instance_id ||
            previous.blas_index != current.blas_index ||
            previous.mask != current.mask) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool same_build_sizes(
    const render::AccelerationStructureBuildSizes& left,
    const render::AccelerationStructureBuildSizes& right
) noexcept {
    return left.result_size == right.result_size &&
        left.build_scratch_size == right.build_scratch_size &&
        left.update_scratch_size == right.update_scratch_size;
}

[[nodiscard]] std::vector<RuntimeRayTracingBlasKey> blas_keys(
    const std::span<const RuntimeRayTracingBlasPlan> blases
) {
    std::vector<RuntimeRayTracingBlasKey> result;
    result.reserve(blases.size());
    for (const auto& blas : blases) result.push_back(blas.key);
    return result;
}

[[nodiscard]] bool valid_scene_instance_mapping(const RuntimeRayTracingScenePlan& plan) noexcept {
    if (plan.scene_instance_indices.empty()) return true;
    // The invalid sentinel is reserved for procedural opaque occluders that
    // have no authored render-scene/material index (currently foliage). The
    // ray shaders keep those hits opaque without aliasing another instance's data.
    return plan.scene_instance_indices.size() == plan.instances.size() &&
        std::all_of(
            plan.scene_instance_indices.begin(),
            plan.scene_instance_indices.end(),
            [&](const std::uint32_t index) {
                return index == runtime_ray_tracing_invalid_scene_instance ||
                    index < plan.instances.size();
            }
        );
}

[[nodiscard]] bool same_scene_instance_mapping(
    const std::span<const std::uint32_t> left,
    const std::span<const std::uint32_t> right
) noexcept {
    return left.size() == right.size() && std::equal(left.begin(), left.end(), right.begin());
}

struct PendingSceneInstanceMap final {
    bool changed = false;
    std::unique_ptr<render::Buffer> upload;
    std::unique_ptr<render::Buffer> storage;
};

[[nodiscard]] bool prepare_scene_instance_map(
    render::Device& device,
    const std::span<const std::uint32_t> planned,
    const std::span<const std::uint32_t> active,
    PendingSceneInstanceMap& pending,
    std::string& diagnostics
) {
    pending = {};
    if (same_scene_instance_mapping(planned, active)) return true;
    pending.changed = true;
    if (planned.empty()) return true;

    const std::uint64_t size = static_cast<std::uint64_t>(planned.size()) * sizeof(std::uint32_t);

    render::BufferDesc upload_desc;
    upload_desc.size = size;
    upload_desc.usage = render::BufferUsage::copy_source;
    upload_desc.memory = render::MemoryLocation::cpu_to_gpu;
    upload_desc.debug_name = "VICE Runtime TLAS scene-index upload";
    auto upload = device.create_buffer(upload_desc);
    if (upload == nullptr) {
        diagnostics = "Runtime ray tracing could not allocate the GPU TLAS scene-index upload buffer.";
        return false;
    }
    if (!upload->write(0U, std::as_bytes(planned))) {
        diagnostics = "Runtime ray tracing could not upload the TLAS scene-index mapping.";
        return false;
    }

    render::BufferDesc storage_desc;
    storage_desc.size = size;
    storage_desc.usage = render::BufferUsage::storage | render::BufferUsage::copy_destination;
    storage_desc.memory = render::MemoryLocation::gpu_only;
    storage_desc.debug_name = "VICE Runtime TLAS scene-index map";
    auto storage = device.create_buffer(storage_desc);
    if (storage == nullptr) {
        diagnostics = "Runtime ray tracing could not allocate the GPU TLAS scene-index storage buffer.";
        return false;
    }

    pending.upload = std::move(upload);
    pending.storage = std::move(storage);
    return true;
}

[[nodiscard]] bool record_scene_instance_map_copy(
    render::CommandList& commands,
    PendingSceneInstanceMap& pending,
    std::string& diagnostics
) {
    if (!pending.changed || pending.storage == nullptr) return true;
    if (pending.upload == nullptr ||
        !commands.copy_buffer(
            *pending.upload,
            0U,
            *pending.storage,
            0U,
            pending.storage->size()
        )) {
        diagnostics = "Runtime ray tracing could not record the GPU TLAS scene-index mapping upload.";
        return false;
    }
    return true;
}

[[nodiscard]] constexpr std::uint32_t saturating_add(
    const std::uint32_t left,
    const std::uint32_t right
) noexcept {
    return right > std::numeric_limits<std::uint32_t>::max() - left
        ? std::numeric_limits<std::uint32_t>::max()
        : left + right;
}

[[nodiscard]] constexpr std::uint64_t saturating_add(
    const std::uint64_t left,
    const std::uint64_t right
) noexcept {
    return right > std::numeric_limits<std::uint64_t>::max() - left
        ? std::numeric_limits<std::uint64_t>::max()
        : left + right;
}

void accumulate_counters(
    RuntimeRayTracingExecutionCounters& total,
    const RuntimeRayTracingExecutionCounters& delta
) noexcept {
    total.blas_creates = saturating_add(total.blas_creates, delta.blas_creates);
    total.blas_reuses = saturating_add(total.blas_reuses, delta.blas_reuses);
    total.blas_rebuilds = saturating_add(total.blas_rebuilds, delta.blas_rebuilds);
    total.blas_refits = saturating_add(total.blas_refits, delta.blas_refits);
    total.blas_evictions = saturating_add(total.blas_evictions, delta.blas_evictions);
    total.tlas_builds = saturating_add(total.tlas_builds, delta.tlas_builds);
    total.tlas_refits = saturating_add(total.tlas_refits, delta.tlas_refits);
    total.tlas_reuses = saturating_add(total.tlas_reuses, delta.tlas_reuses);
}

} // namespace

RuntimeRayTracingExecutionResult RuntimeRayTracingSceneExecutor::execute(
    render::Device& device,
    render::CommandList& commands,
    const RuntimeRayTracingScenePlan& plan,
    const RuntimeRayTracingGeometryResolver& geometry_resolver
) {
    if (synchronous_device_ != nullptr) {
        return {.diagnostics = "Runtime ray tracing cannot mix replacement and synchronous frame ownership."};
    }
    return execute_impl(device, commands, plan, geometry_resolver, false, false);
}

RuntimeRayTracingExecutionResult RuntimeRayTracingSceneExecutor::execute_synchronous_frame(
    render::Device& device,
    render::CommandList& commands,
    const RuntimeRayTracingScenePlan& plan,
    const RuntimeRayTracingGeometryResolver& geometry_resolver
) {
    if (!plan) {
        return {.diagnostics = plan.diagnostics.empty() ?
            "Runtime ray tracing scene plan is invalid." : plan.diagnostics};
    }
    if (!render::supports_acceleration_structures(device.capabilities())) {
        if (synchronous_recording_pending_) {
            return {.diagnostics = "Runtime ray tracing cannot discard an uncompleted frame."};
        }
        reset();
        return {};
    }
    if (synchronous_recording_pending_) {
        return {.diagnostics = "Runtime ray tracing previous recorded frame is not confirmed complete."};
    }
    if (synchronous_device_ == nullptr && (!blases_.empty() || tlas_ != nullptr)) {
        return {.diagnostics = "Runtime ray tracing must reset before changing frame ownership."};
    }
    if (synchronous_device_ != nullptr && synchronous_device_ != &device) {
        // An outstanding recording was rejected above. All prior owned GPU
        // work was confirmed complete; no handles can cross the device change.
        reset();
    }
    synchronous_device_ = &device;
    const bool supported_backend = device.backend() == render::Backend::metal ||
        device.backend() == render::Backend::direct3d12;
    const bool allow_in_place = supported_backend &&
        last_completed_synchronous_submission_ != render::invalid_submission &&
        device.completed_submission() >= last_completed_synchronous_submission_;
    // If a previously confirmed submission ever becomes invalid for this
    // device, do not fall through to reuse potentially stale GPU data.
    if (last_completed_synchronous_submission_ != render::invalid_submission &&
        device.completed_submission() < last_completed_synchronous_submission_) {
        return {.diagnostics = "Runtime ray tracing lost its completed-frame fence."};
    }
    synchronous_recording_start_submission_ = device.completed_submission();
    synchronous_recording_pending_ = true;
    synchronous_recording_succeeded_ = false;
    auto result = execute_impl(device, commands, plan, geometry_resolver, true, allow_in_place);
    synchronous_recording_succeeded_ = static_cast<bool>(result);
    return result;
}

bool RuntimeRayTracingSceneExecutor::complete_synchronous_frame(
    render::Device& device,
    const render::SubmissionId submission
) noexcept {
    if (synchronous_device_ != &device || !synchronous_recording_pending_ ||
        !synchronous_recording_succeeded_ || submission == render::invalid_submission ||
        submission <= last_completed_synchronous_submission_ ||
        submission <= synchronous_recording_start_submission_ ||
        device.completed_submission() < submission) return false;
    last_completed_synchronous_submission_ = submission;
    synchronous_recording_pending_ = false;
    synchronous_recording_succeeded_ = false;
    return true;
}

RuntimeRayTracingExecutionResult RuntimeRayTracingSceneExecutor::execute_impl(
    render::Device& device,
    render::CommandList& commands,
    const RuntimeRayTracingScenePlan& plan,
    const RuntimeRayTracingGeometryResolver& geometry_resolver,
    const bool synchronous,
    const bool allow_in_place
) {
    RuntimeRayTracingExecutionResult result;
    if (!plan) {
        result.diagnostics = plan.diagnostics.empty()
            ? "Runtime ray tracing scene plan is invalid."
            : plan.diagnostics;
        return result;
    }

    if (!render::supports_acceleration_structures(device.capabilities())) {
        reset();
        return result;
    }
    result.active = true;

    if (!plan.blases.empty() && !geometry_resolver) {
        result.diagnostics = "Runtime ray tracing execution requires a geometry resolver.";
        return result;
    }
    if (!valid_scene_instance_mapping(plan)) {
        result.diagnostics = "Runtime ray tracing scene plan has an invalid TLAS scene-instance mapping.";
        return result;
    }

    for (const auto& instance : plan.instances) {
        if (instance.blas_index >= plan.blases.size() ||
            instance.instance_id > render::acceleration_structure_instance_id_max ||
            instance.mask > render::acceleration_structure_instance_mask_max) {
            result.diagnostics = "Runtime ray tracing scene plan contains an invalid TLAS instance.";
            return result;
        }
    }

    if (synchronous) {
        // Each native structure can be updated at most once in a frame; the
        // planner already produces unique keys, but reject malformed input
        // before recording an in-place operation into a shared allocation.
        std::unordered_set<world::ResourceId, world::ResourceIdHash> unique_meshes;
        unique_meshes.reserve(plan.blases.size());
        for (const auto& blas : plan.blases) {
            if (!blas.key.mesh.valid() || !unique_meshes.insert(blas.key.mesh).second) {
                result.diagnostics = "Runtime ray tracing synchronous plan contains an invalid or duplicate BLAS mesh.";
                return result;
            }
        }
    }

    PendingSceneInstanceMap pending_scene_map;
    if (!plan.instances.empty() &&
        !prepare_scene_instance_map(
            device,
            plan.scene_instance_indices,
            active_scene_instance_indices_,
            pending_scene_map,
            result.diagnostics
        )) {
        return result;
    }

    std::vector<CachedBlas> next_blases;
    next_blases.reserve(plan.blases.size());

    // The scene planner supplies unique mesh keys. Use indices so that a
    // replacement generation is still counted as an eviction of the old one.
    std::unordered_map<world::ResourceId, std::size_t, world::ResourceIdHash> previous_by_mesh;
    previous_by_mesh.reserve(blases_.size());
    for (std::size_t i = 0; i < blases_.size(); ++i) previous_by_mesh.emplace(blases_[i].key.mesh, i);
    std::vector<bool> retained(blases_.size(), false);
    bool refitted_in_place = false;
    for (const auto& planned_blas : plan.blases) {
        const auto found = previous_by_mesh.find(planned_blas.key.mesh);
        const auto* previous = found == previous_by_mesh.end() ? nullptr : &blases_[found->second];
        // The synchronous path checks the real buffer binding even when a
        // cooked fingerprint has not changed. Recreated/evicted backing
        // buffers must never silently qualify for a stable-handle update.
        const auto resolved = synchronous ? geometry_resolver(planned_blas.key) : std::nullopt;
        if (previous && previous->key == planned_blas.key && previous->structure &&
            (!synchronous || (resolved && previous->binding == *resolved))) {
            next_blases.push_back(*previous);
            retained[found->second] = true;
            ++result.counters.blas_reuses;
            continue;
        }

        const auto binding = synchronous ? resolved : geometry_resolver(planned_blas.key);
        if (!binding.has_value()) {
            result.diagnostics = "Runtime ray tracing could not resolve resident geometry for a BLAS plan.";
            return result;
        }
        const bool replaces_mesh_generation = previous != nullptr;
        bool can_refit = replaces_mesh_generation && previous->structure != nullptr &&
            binding->bind_mesh_fingerprint != 0U && previous->binding == *binding &&
            previous->key.stable_id == planned_blas.key.stable_id &&
            previous->key.vertex_count == planned_blas.key.vertex_count &&
            previous->key.index_count == planned_blas.key.index_count;

        const render::AccelerationStructureTriangleGeometryDesc geometry{
            .vertex_buffer = binding->vertex_buffer,
            .vertex_offset = binding->vertex_offset,
            .vertex_count = planned_blas.key.vertex_count,
            .vertex_stride = binding->vertex_stride,
            .vertex_format = binding->vertex_format,
            .index_buffer = binding->index_buffer,
            .index_offset = binding->index_offset,
            .index_count = planned_blas.key.index_count,
            .index_format = binding->index_format,
            .opaque = binding->opaque,
        };
        const std::array geometries{geometry};
        const render::AccelerationStructureBuildDesc build_desc{
            .type = render::AccelerationStructureType::bottom_level,
            // Only deformed bind meshes can pass the refit checks above.
            .flags = binding->bind_mesh_fingerprint == 0U
                ? render::AccelerationStructureBuildFlags::prefer_fast_trace
                : render::AccelerationStructureBuildFlags::allow_update |
                  render::AccelerationStructureBuildFlags::prefer_fast_trace,
            .geometries = geometries,
            .instances = {},
        };
        if (!render::is_valid(build_desc)) {
            result.diagnostics = "Runtime ray tracing resolved invalid BLAS geometry.";
            return result;
        }

        render::AccelerationStructureBuildSizes sizes{};
        if (!render::query_acceleration_structure_build_sizes(device, build_desc, sizes)) {
            result.diagnostics = "Runtime ray tracing could not query BLAS build sizes.";
            return result;
        }
        // Both supported native APIs permit the same source and destination.
        // Reuse only an exactly matching allocation footprint, otherwise build
        // a new structure and let the TLAS see the new native handle.
        if (synchronous && can_refit && !same_build_sizes(previous->sizes, sizes)) can_refit = false;
        const bool in_place = allow_in_place && can_refit;
        std::shared_ptr<render::AccelerationStructure> structure;
        if (in_place) {
            structure = previous->structure;
        } else {
            structure = render::create_acceleration_structure(device, build_desc, sizes);
            if (structure == nullptr) {
                result.diagnostics = "Runtime ray tracing could not allocate a BLAS.";
                return result;
            }
        }
        auto* const source = can_refit ? previous->structure.get() : nullptr;
        if (!render::build_acceleration_structure(commands, *structure, build_desc, source)) {
            result.diagnostics = can_refit
                ? "Runtime ray tracing could not record a BLAS refit."
                : "Runtime ray tracing could not record a BLAS build.";
            return result;
        }
        if (in_place) {
            retained[found->second] = true;
            refitted_in_place = true;
        }
        next_blases.push_back(CachedBlas{
            .key = planned_blas.key,
            .binding = *binding,
            .structure = std::move(structure),
            .sizes = sizes,
        });
        if (can_refit) {
            ++result.counters.blas_refits;
        } else if (replaces_mesh_generation) {
            ++result.counters.blas_rebuilds;
        } else {
            ++result.counters.blas_creates;
        }
    }

    for (const bool reused : retained) {
        if (!reused) ++result.counters.blas_evictions;
    }

    const std::vector<RuntimeRayTracingBlasKey> current_blas_keys = blas_keys(plan.blases);
    if (plan.instances.empty()) {
        blases_ = std::move(next_blases);
        tlas_.reset();
        tlas_sizes_ = {};
        consecutive_tlas_refits_ = 0U;
        previous_blas_keys_ = current_blas_keys;
        previous_instances_.clear();
        active_scene_instance_indices_.clear();
        active_scene_instance_index_upload_.reset();
        active_scene_instance_index_buffer_.reset();
        refresh_telemetry(true, result.counters);
        return result;
    }

    std::vector<render::AccelerationStructureInstanceDesc> native_instances;
    native_instances.reserve(plan.instances.size());
    for (const auto& instance : plan.instances) {
        if (instance.blas_index >= next_blases.size() ||
            next_blases[instance.blas_index].structure == nullptr) {
            result.diagnostics = "Runtime ray tracing TLAS instance lost its planned BLAS.";
            return result;
        }
        native_instances.push_back(render::AccelerationStructureInstanceDesc{
            .bottom_level = next_blases[instance.blas_index].structure.get(),
            .transform = instance.transform,
            .instance_id = instance.instance_id,
            .mask = instance.mask,
        });
    }

    const render::AccelerationStructureBuildDesc tlas_desc{
        .type = render::AccelerationStructureType::top_level,
        .flags = render::AccelerationStructureBuildFlags::allow_update |
            render::AccelerationStructureBuildFlags::prefer_fast_trace,
        .geometries = {},
        .instances = native_instances,
    };
    if (!render::is_valid(tlas_desc)) {
        result.diagnostics = "Runtime ray tracing produced an invalid TLAS description.";
        return result;
    }

    const bool same_blas_handles = blases_.size() == next_blases.size() && std::equal(
        blases_.begin(), blases_.end(), next_blases.begin(), [](const auto& left, const auto& right) {
            return left.key.mesh == right.key.mesh && left.structure == right.structure;
        });
    const bool matching_blas_topology = synchronous ? same_blas_handles :
        previous_blas_keys_ == current_blas_keys;
    bool topology_matches = tlas_ != nullptr && matching_blas_topology &&
        same_instance_topology(previous_instances_, plan.instances);
    // In-place BLAS deformation may change its bounds with identical instance
    // transforms. Those changes still require TLAS refit; do not reuse a stale
    // top-level tree merely because the instance descriptors are unchanged.
    if (topology_matches && previous_instances_ == plan.instances && !refitted_in_place) {
        if (!record_scene_instance_map_copy(commands, pending_scene_map, result.diagnostics)) {
            return result;
        }
        blases_ = std::move(next_blases);
        previous_blas_keys_ = current_blas_keys;
        previous_instances_ = plan.instances;
        if (pending_scene_map.changed) {
            active_scene_instance_indices_ = plan.scene_instance_indices;
            active_scene_instance_index_upload_ = std::move(pending_scene_map.upload);
            active_scene_instance_index_buffer_ = std::move(pending_scene_map.storage);
        }
        ++result.counters.tlas_reuses;
        refresh_telemetry(true, result.counters);
        return result;
    }

    render::AccelerationStructureBuildSizes tlas_sizes{};
    if (!render::query_acceleration_structure_build_sizes(device, tlas_desc, tlas_sizes)) {
        result.diagnostics = "Runtime ray tracing could not query TLAS build sizes.";
        return result;
    }
    if (synchronous && topology_matches &&
        (!same_build_sizes(tlas_sizes_, tlas_sizes) ||
         consecutive_tlas_refits_ >= maximum_consecutive_tlas_refits)) {
        topology_matches = false;
    }
    const bool tlas_in_place = allow_in_place && topology_matches;
    std::shared_ptr<render::AccelerationStructure> next_tlas;
    if (tlas_in_place) {
        next_tlas = tlas_;
    } else {
        next_tlas = render::create_acceleration_structure(device, tlas_desc, tlas_sizes);
        if (next_tlas == nullptr) {
            result.diagnostics = "Runtime ray tracing could not allocate a TLAS.";
            return result;
        }
    }
    render::AccelerationStructure* source = topology_matches ? tlas_.get() : nullptr;
    if (!render::build_acceleration_structure(commands, *next_tlas, tlas_desc, source)) {
        result.diagnostics = topology_matches
            ? "Runtime ray tracing could not record a TLAS refit."
            : "Runtime ray tracing could not record a TLAS build.";
        return result;
    }
    if (!record_scene_instance_map_copy(commands, pending_scene_map, result.diagnostics)) {
        return result;
    }

    blases_ = std::move(next_blases);
    tlas_ = std::move(next_tlas);
    tlas_sizes_ = tlas_sizes;
    previous_blas_keys_ = current_blas_keys;
    previous_instances_ = plan.instances;
    if (pending_scene_map.changed) {
        active_scene_instance_indices_ = plan.scene_instance_indices;
        active_scene_instance_index_upload_ = std::move(pending_scene_map.upload);
        active_scene_instance_index_buffer_ = std::move(pending_scene_map.storage);
    }
    if (topology_matches) {
        ++result.counters.tlas_refits;
        consecutive_tlas_refits_ = saturating_add(consecutive_tlas_refits_, 1U);
    } else {
        ++result.counters.tlas_builds;
        consecutive_tlas_refits_ = 0U;
    }
    refresh_telemetry(true, result.counters);
    return result;
}

void RuntimeRayTracingSceneExecutor::reset() noexcept {
    blases_.clear();
    tlas_.reset();
    tlas_sizes_ = {};
    consecutive_tlas_refits_ = 0U;
    synchronous_device_ = nullptr;
    last_completed_synchronous_submission_ = render::invalid_submission;
    synchronous_recording_start_submission_ = render::invalid_submission;
    synchronous_recording_pending_ = false;
    synchronous_recording_succeeded_ = false;
    previous_blas_keys_.clear();
    previous_instances_.clear();
    active_scene_instance_indices_.clear();
    active_scene_instance_index_upload_.reset();
    active_scene_instance_index_buffer_.reset();
    telemetry_ = {};
}

void RuntimeRayTracingSceneExecutor::refresh_telemetry(
    const bool supported,
    const RuntimeRayTracingExecutionCounters& last_successful_execution
) noexcept {
    telemetry_.supported = supported;
    telemetry_.scene_active = tlas_ != nullptr;
    telemetry_.blas_count = blases_.size();
    telemetry_.tlas_instance_count = tlas_ == nullptr ? 0U : previous_instances_.size();
    telemetry_.blas_bytes = 0U;
    for (const auto& cached : blases_) {
        if (cached.structure != nullptr) {
            telemetry_.blas_bytes = saturating_add(
                telemetry_.blas_bytes,
                cached.structure->size()
            );
        }
    }
    telemetry_.tlas_bytes = tlas_ == nullptr ? 0U : tlas_->size();
    telemetry_.total_bytes = saturating_add(telemetry_.blas_bytes, telemetry_.tlas_bytes);
    telemetry_.last_successful_execution = last_successful_execution;
    accumulate_counters(telemetry_.cumulative, last_successful_execution);
}

} // namespace vice::runtime
