#pragma once

#include <vice/render/ray_tracing.hpp>
#include <vice/runtime/ray_tracing_scene.hpp>
#include <vice/runtime/ray_tracing_telemetry.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vice::runtime {

struct RuntimeRayTracingGeometryBinding {
    render::Buffer* vertex_buffer = nullptr;
    std::uint64_t vertex_offset = 0U;
    std::uint32_t vertex_stride = 0U;
    render::VertexFormat vertex_format = render::VertexFormat::float32x3;
    render::Buffer* index_buffer = nullptr;
    std::uint64_t index_offset = 0U;
    render::IndexFormat index_format = render::IndexFormat::uint32;
    bool opaque = true;
    // Nonzero only for vertex deformation of an identified immutable bind mesh.
    std::uint64_t bind_mesh_fingerprint = 0U;

    friend bool operator==(
        const RuntimeRayTracingGeometryBinding&, const RuntimeRayTracingGeometryBinding&
    ) = default;
};

using RuntimeRayTracingGeometryResolver = std::function<std::optional<RuntimeRayTracingGeometryBinding>(
    const RuntimeRayTracingBlasKey&
)>;

struct RuntimeRayTracingExecutionResult {
    RuntimeRayTracingExecutionCounters counters{};
    bool active = false;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

class RuntimeRayTracingSceneExecutor {
public:
    [[nodiscard]] RuntimeRayTracingExecutionResult execute(
        render::Device& device,
        render::CommandList& commands,
        const RuntimeRayTracingScenePlan& plan,
        const RuntimeRayTracingGeometryResolver& geometry_resolver
    );

    // The synchronous scene renderer can safely reuse acceleration-structure
    // allocations across completed submissions. Each successful recording must
    // be paired with its actual completed submission before another recording.
    // A failed recording/submission requires the caller to abandon the frame
    // and reset only after that command list is no longer in flight.
    [[nodiscard]] RuntimeRayTracingExecutionResult execute_synchronous_frame(
        render::Device& device,
        render::CommandList& commands,
        const RuntimeRayTracingScenePlan& plan,
        const RuntimeRayTracingGeometryResolver& geometry_resolver
    );
    [[nodiscard]] bool complete_synchronous_frame(
        render::Device& device,
        render::SubmissionId submission
    ) noexcept;

    void reset() noexcept;

    [[nodiscard]] std::size_t cached_blas_count() const noexcept { return blases_.size(); }
    [[nodiscard]] bool has_tlas() const noexcept { return tlas_ != nullptr; }
    [[nodiscard]] render::AccelerationStructure* active_tlas() noexcept { return tlas_.get(); }
    [[nodiscard]] const render::AccelerationStructure* active_tlas() const noexcept { return tlas_.get(); }
    [[nodiscard]] std::span<const std::uint32_t> active_scene_instance_indices() const noexcept {
        return active_scene_instance_indices_;
    }
    [[nodiscard]] render::Buffer* active_scene_instance_index_buffer() noexcept {
        return active_scene_instance_index_buffer_.get();
    }
    [[nodiscard]] const render::Buffer* active_scene_instance_index_buffer() const noexcept {
        return active_scene_instance_index_buffer_.get();
    }
    [[nodiscard]] std::uint32_t active_scene_instance_index(
        const std::uint32_t tlas_instance_index
    ) const noexcept {
        return tlas_ != nullptr && tlas_instance_index < active_scene_instance_indices_.size()
            ? active_scene_instance_indices_[tlas_instance_index]
            : runtime_ray_tracing_invalid_scene_instance;
    }
    [[nodiscard]] const RuntimeRayTracingTelemetry& telemetry() const noexcept { return telemetry_; }

private:
    struct CachedBlas {
        RuntimeRayTracingBlasKey key{};
        RuntimeRayTracingGeometryBinding binding{};
        std::shared_ptr<render::AccelerationStructure> structure;
        render::AccelerationStructureBuildSizes sizes{};
    };

    [[nodiscard]] RuntimeRayTracingExecutionResult execute_impl(
        render::Device& device,
        render::CommandList& commands,
        const RuntimeRayTracingScenePlan& plan,
        const RuntimeRayTracingGeometryResolver& geometry_resolver,
        bool synchronous,
        bool allow_in_place
    );

    void refresh_telemetry(
        bool supported,
        const RuntimeRayTracingExecutionCounters& last_successful_execution
    ) noexcept;

    std::vector<CachedBlas> blases_;
    std::shared_ptr<render::AccelerationStructure> tlas_;
    render::AccelerationStructureBuildSizes tlas_sizes_{};
    // Bound periods of incremental TLAS refits so changing geometry does not
    // accumulate indefinitely in an old acceleration-tree partition.
    static constexpr std::uint32_t maximum_consecutive_tlas_refits = 60U;
    std::uint32_t consecutive_tlas_refits_ = 0U;
    render::Device* synchronous_device_ = nullptr;
    render::SubmissionId last_completed_synchronous_submission_ = render::invalid_submission;
    render::SubmissionId synchronous_recording_start_submission_ = render::invalid_submission;
    bool synchronous_recording_pending_ = false;
    bool synchronous_recording_succeeded_ = false;
    std::vector<RuntimeRayTracingBlasKey> previous_blas_keys_;
    std::vector<RuntimeRayTracingInstancePlan> previous_instances_;
    // This mapping is committed only together with a successful active TLAS
    // state. It may change while the TLAS itself is reused because authoritative
    // Runtime scene-array order is not part of TLAS topology or identity.
    std::vector<std::uint32_t> active_scene_instance_indices_;
    // The upload buffer is retained with the GPU-only map so recorded copy work
    // cannot outlive the staging resource. Both buffers are replaced only after
    // the new mapping has been recorded successfully.
    std::unique_ptr<render::Buffer> active_scene_instance_index_upload_;
    std::unique_ptr<render::Buffer> active_scene_instance_index_buffer_;
    RuntimeRayTracingTelemetry telemetry_{};
};

} // namespace vice::runtime
