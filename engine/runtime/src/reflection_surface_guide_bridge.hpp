#include "builtin_shader_paths.hpp"
#pragma once

#include <vice/runtime/gpu_cluster_instance_remap.hpp>
#include <vice/runtime/gpu_draw_batches.hpp>
#include <vice/runtime/gpu_instance_table.hpp>
#include <vice/runtime/post_process.hpp>
#include <vice/runtime/ray_reflection_history.hpp>
#include <vice/runtime/ray_reflections.hpp>
#include <vice/runtime/ray_tracing_scene_executor.hpp>
#include <vice/runtime/reflection_surface_guide.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/runtime/screen_space_reflections.hpp>

#include "environment_pipeline.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>

namespace vice::runtime::detail {

struct RuntimeGpuMaterialSceneView;

struct RuntimeReflectionSurfaceGuideMeshBuffers {
    render::Buffer* vertices = nullptr;
    render::Buffer* indices = nullptr;
};

struct RuntimeRayDiffuseGiGpuPbrFrame final {
    const RuntimeSceneRenderer* owner = nullptr;
    render::Texture* radiance = nullptr;
};

inline thread_local RuntimeRayDiffuseGiGpuPbrFrame runtime_ray_diffuse_gi_gpu_pbr_frame{};

[[nodiscard]] inline bool runtime_ray_diffuse_gi_begin_gpu_pbr_frame(
    const RuntimeSceneRenderer* const owner
) noexcept {
    runtime_ray_diffuse_gi_gpu_pbr_frame = RuntimeRayDiffuseGiGpuPbrFrame{
        .owner = owner,
        .radiance = nullptr,
    };
    return true;
}

inline void runtime_ray_diffuse_gi_publish_gpu_pbr(
    const RuntimeSceneRenderer* const owner,
    render::Texture* const current_frame_radiance
) noexcept {
    if (runtime_ray_diffuse_gi_gpu_pbr_frame.owner != owner) return;
    runtime_ray_diffuse_gi_gpu_pbr_frame.radiance = current_frame_radiance;
}

[[nodiscard]] inline render::Texture* runtime_ray_diffuse_gi_gpu_pbr_radiance(
    const RuntimeSceneRenderer* const owner
) noexcept {
    if (runtime_ray_diffuse_gi_gpu_pbr_frame.owner != owner) return nullptr;
    return runtime_ray_diffuse_gi_gpu_pbr_frame.radiance;
}

[[nodiscard]] inline bool runtime_reflection_surface_guide_needs_camera_depth_prepass(
    const render::Device* const device
) noexcept {
#if defined(VICE_RUNTIME_REFLECTION_SURFACE_GUIDE_VERTEX_MANIFEST) && \
    defined(VICE_RUNTIME_REFLECTION_SURFACE_GUIDE_FRAGMENT_MANIFEST)
    return device != nullptr && device->capabilities().ray_tracing;
#else
    (void)device;
    return false;
#endif
}

[[nodiscard]] bool runtime_reflection_surface_guide_after_motion_vectors(
    const RuntimeSceneRenderer* owner,
    render::Device& device,
    render::CommandList& commands,
    render::Texture* current_depth,
    render::Buffer* frame_constants,
    std::uint64_t frame_constants_size,
    RuntimeGpuInstanceTableResult instance_table,
    const RuntimeGpuDrawBatchResult& direct_batches,
    RuntimeGpuClusterInstanceRemapResult cluster_instances,
    const RuntimeGpuDrawBatchResult& cluster_batches,
    RuntimeGpuMaterialSceneView material_scene,
    std::span<const world::ResourceId> direct_meshes,
    std::span<const world::ResourceId> cluster_meshes,
    const std::function<RuntimeReflectionSurfaceGuideMeshBuffers(world::ResourceId)>& resolve_mesh,
    std::string* diagnostics = nullptr
) noexcept;

[[nodiscard]] bool runtime_ray_reflections_after_surface_guide(
    const RuntimeSceneRenderer* owner,
    bool has_gpu_pbr_receivers,
    render::Device& device,
    render::CommandList& commands,
    render::Texture* current_depth,
    render::Texture* surface_guide,
    RuntimeRayTracingSceneExecutor* ray_scene,
    const RuntimeCameraView& camera,
    float jitter_x_ndc,
    float jitter_y_ndc,
    platform::WindowMetrics metrics,
    RuntimeEnvironmentBinding environment,
    std::string* diagnostics = nullptr
) noexcept;

[[nodiscard]] bool runtime_ray_reflection_history_after_trace(
    const RuntimeSceneRenderer* owner,
    render::Device& device,
    render::CommandList& commands,
    render::Texture* reflection_radiance,
    render::Buffer* reflection_hits,
    render::Texture* previous_scene_color,
    render::Texture* previous_depth,
    const RuntimeTemporalFrameState& temporal,
    platform::WindowMetrics metrics,
    std::string* diagnostics = nullptr
) noexcept;

[[nodiscard]] bool runtime_ray_diffuse_gi_after_surface_guide(
    const RuntimeSceneRenderer* owner,
    bool has_gpu_pbr_receivers,
    render::Device& device,
    render::CommandList& commands,
    render::Texture* current_depth,
    render::Texture* previous_depth,
    render::Texture* motion_vectors,
    render::Texture* surface_guide,
    render::Texture* previous_scene_color,
    RuntimeRayTracingSceneExecutor* ray_scene,
    const RuntimeCameraView& camera,
    float jitter_x_ndc,
    float jitter_y_ndc,
    const RuntimeTemporalFrameState& temporal,
    platform::WindowMetrics metrics,
    RuntimeEnvironmentBinding environment,
    std::string* diagnostics = nullptr
) noexcept;

void runtime_screen_space_diffuse_gi_note_scene_frame(
    std::uint64_t scene_frame_index
) noexcept;
void runtime_screen_space_diffuse_gi_note_lit_history_written(bool written) noexcept;

[[nodiscard]] render::Texture* runtime_reflection_surface_guide_texture(
    const RuntimeSceneRenderer* owner
) noexcept;

[[nodiscard]] render::Texture* runtime_ray_reflection_radiance(
    const RuntimeSceneRenderer* owner
) noexcept;

[[nodiscard]] render::Texture* runtime_screen_space_reflection_radiance(
    const RuntimeSceneRenderer* owner
) noexcept;

[[nodiscard]] render::Buffer* runtime_ray_reflection_hits(
    const RuntimeSceneRenderer* owner
) noexcept;

[[nodiscard]] inline bool runtime_ray_reflections_mark_gpu_pbr(
    const RuntimeSceneRenderer* const owner,
    render::Buffer* const frame_constants,
    const std::uint64_t marker_offset,
    std::string* const diagnostics
) noexcept {
    if (owner == nullptr || frame_constants == nullptr ||
        runtime_ray_reflection_radiance(owner) == nullptr) {
        return true;
    }
    const float enabled = 1.0F;
    if (frame_constants->write(
            marker_offset,
            std::as_bytes(std::span{&enabled, 1})
        )) {
        return true;
    }
    if (diagnostics != nullptr) {
        *diagnostics = "VICE Runtime could not enable ray reflections for GPU PBR.";
    }
    return false;
}

[[nodiscard]] inline bool runtime_ray_diffuse_gi_mark_gpu_pbr(
    const RuntimeSceneRenderer* const owner,
    render::Buffer* const frame_constants,
    const std::uint64_t marker_offset,
    std::string* const diagnostics
) noexcept {
    if (owner == nullptr || frame_constants == nullptr ||
        runtime_ray_diffuse_gi_gpu_pbr_radiance(owner) == nullptr) {
        return true;
    }
    const float enabled = 1.0F;
    if (frame_constants->write(
            marker_offset,
            std::as_bytes(std::span{&enabled, 1})
        )) {
        return true;
    }
    if (diagnostics != nullptr) {
        *diagnostics = "VICE Runtime could not enable diffuse GI for GPU PBR.";
    }
    return false;
}

[[nodiscard]] inline bool runtime_ray_reflections_bind_gpu_pbr_texture(
    render::CommandList& commands,
    const RuntimeSceneRenderer* const owner,
    const render::ShaderBindingKey& binding,
    render::Texture& fallback_texture,
    std::string* const diagnostics
) noexcept {
    if (owner == nullptr ||
        binding.register_class != render::ShaderRegisterClass::shader_resource ||
        binding.binding != 17U || binding.space != 2U || binding.array_element != 0U) {
        return true;
    }

    constexpr render::ShaderBindingKey reflection_binding{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 26U,
        .space = 2U,
        .array_element = 0U,
    };
    auto* radiance = runtime_ray_reflection_radiance(owner);
    if (radiance == nullptr) {
        radiance = runtime_screen_space_reflection_radiance(owner);
    }
    render::Texture& bound_texture = radiance != nullptr ? *radiance : fallback_texture;
    using SetGraphicsTexture = bool (render::CommandList::*)(
        const render::ShaderBindingKey&,
        render::Texture&
    );
    const auto bind_texture = static_cast<SetGraphicsTexture>(
        &render::CommandList::set_graphics_texture
    );
    if ((commands.*bind_texture)(reflection_binding, bound_texture)) return true;
    if (diagnostics != nullptr) {
        *diagnostics = "VICE Runtime could not bind ray-reflection radiance for GPU PBR.";
    }
    return false;
}

[[nodiscard]] inline bool runtime_ray_diffuse_gi_bind_gpu_pbr_texture(
    render::CommandList& commands,
    const RuntimeSceneRenderer* const owner,
    const render::ShaderBindingKey& binding,
    render::Texture& fallback_texture,
    std::string* const diagnostics
) noexcept {
    if (owner == nullptr ||
        binding.register_class != render::ShaderRegisterClass::shader_resource ||
        binding.binding != 16U || binding.space != 2U || binding.array_element != 0U) {
        return true;
    }

    constexpr render::ShaderBindingKey diffuse_gi_binding{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 27U,
        .space = 2U,
        .array_element = 0U,
    };
    auto* const radiance = runtime_ray_diffuse_gi_gpu_pbr_radiance(owner);
    render::Texture& bound_texture = radiance != nullptr ? *radiance : fallback_texture;
    using SetGraphicsTexture = bool (render::CommandList::*)(
        const render::ShaderBindingKey&,
        render::Texture&
    );
    const auto bind_texture = static_cast<SetGraphicsTexture>(
        &render::CommandList::set_graphics_texture
    );
    if ((commands.*bind_texture)(diffuse_gi_binding, bound_texture)) return true;
    if (diagnostics != nullptr) {
        *diagnostics = "VICE Runtime could not bind diffuse-GI radiance for GPU PBR.";
    }
    return false;
}

} // namespace vice::runtime::detail

#if defined(render)

#ifdef encode_motion_vectors
#undef encode_motion_vectors
#endif

#define encode_motion_vectors(...) \
    (::vice::runtime::detail::runtime_ray_diffuse_gi_begin_gpu_pbr_frame(this) && \
        encode_motion_vectors(__VA_ARGS__) && \
        ::vice::runtime::detail::runtime_ray_ambient_occlusion_after_motion_vectors( \
            *commands, state_->motion_vectors.get(), current_depth, previous_depth, temporal_frame \
        ) && \
        ((!has_gpu_pbr_receivers && skin_receiver_draws.empty() && \
          !state_->foliage_submission.has_value()) || \
         ::vice::runtime::detail::runtime_reflection_surface_guide_after_motion_vectors( \
            this, \
            *state_->device, \
            *commands, \
            current_depth, \
            state_->gpu_pbr_frame.get(), \
            sizeof(GpuPbrSceneConstants), \
            state_->gpu_instances.result(), \
            gpu_pbr_batch_result, \
            state_->gpu_cluster_pbr_instances.result(), \
            gpu_cluster_pbr_batch_result, \
            state_->gpu_material_scene.view(), \
            std::span<const world::ResourceId>{gpu_pbr_plan.batch_meshes}, \
            std::span<const world::ResourceId>{gpu_cluster_pbr_plan.batch_meshes}, \
            [&](const world::ResourceId resource_id) \
                -> ::vice::runtime::detail::RuntimeReflectionSurfaceGuideMeshBuffers { \
                const auto found = state_->meshes.find(resource_id); \
                if (found == state_->meshes.end()) return {}; \
                return ::vice::runtime::detail::RuntimeReflectionSurfaceGuideMeshBuffers{ \
                    .vertices = found->second.vertices.get(), \
                    .indices = found->second.indices.get(), \
                }; \
            }, \
            diagnostics \
        )) && \
        ::vice::runtime::detail::runtime_ray_reflections_after_surface_guide( \
            this, \
            has_gpu_pbr_receivers, \
            *state_->device, \
            *commands, \
            current_depth, \
            ::vice::runtime::detail::runtime_reflection_surface_guide_texture(this), \
            &state_->ray_tracing_scene, \
            runtime_camera, \
            jitter.x_ndc, \
            jitter.y_ndc, \
            metrics, \
            global_environment, \
            diagnostics \
        ) && \
        ::vice::runtime::detail::runtime_ray_reflection_history_after_trace( \
            this, \
            *state_->device, \
            *commands, \
            ::vice::runtime::detail::runtime_ray_reflection_radiance(this), \
            ::vice::runtime::detail::runtime_ray_reflection_hits(this), \
            previous_scene_color, \
            previous_depth, \
            ray_temporal_frame, \
            metrics, \
            diagnostics \
        ) && \
        encode_skin_receiver_guide() && \
        ::vice::runtime::detail::runtime_ray_diffuse_gi_after_surface_guide( \
            this, \
            has_gpu_pbr_receivers || !skin_receiver_draws.empty() || state_->foliage_submission.has_value(), \
            *state_->device, \
            *commands, \
            current_depth, \
            previous_depth, \
            state_->motion_vectors.get(), \
            ::vice::runtime::detail::runtime_reflection_surface_guide_texture(this), \
            previous_scene_color, \
            &state_->ray_tracing_scene, \
            runtime_camera, \
            jitter.x_ndc, \
            jitter.y_ndc, \
            ray_temporal_frame, \
            metrics, \
            global_environment, \
            diagnostics \
        ) && \
        ::vice::runtime::detail::runtime_ray_reflections_mark_gpu_pbr( \
            this, \
            state_->gpu_pbr_frame.get(), \
            offsetof(GpuPbrSceneConstants, ambient_occlusion_metadata) + sizeof(float), \
            diagnostics \
        ) && \
        ::vice::runtime::detail::runtime_ray_diffuse_gi_mark_gpu_pbr( \
            this, \
            state_->gpu_pbr_frame.get(), \
            offsetof(GpuPbrSceneConstants, ambient_occlusion_metadata) + 2U * sizeof(float), \
            diagnostics \
        ))

#ifdef set_graphics_texture
#undef set_graphics_texture
#endif
#define set_graphics_texture(binding, texture) \
    set_graphics_texture( \
        (binding), \
        ::vice::runtime::detail::runtime_directional_shadow_texture_override( \
            (binding), \
            ::vice::runtime::detail::runtime_ray_ambient_occlusion_prepare_graphics_texture( \
                *commands, (binding), (texture) \
            ) \
        ) \
    ) && \
    ::vice::runtime::detail::runtime_ray_reflections_bind_gpu_pbr_texture( \
        *commands, this, (binding), (texture), diagnostics \
    ) && \
    ::vice::runtime::detail::runtime_ray_diffuse_gi_bind_gpu_pbr_texture( \
        *commands, this, (binding), (texture), diagnostics \
    )

#endif
