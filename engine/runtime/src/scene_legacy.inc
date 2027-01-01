#include <vice/runtime/scene.hpp>
#include <vice/runtime/weather.hpp>
#include <vice/runtime/planetary_terrain_renderer.hpp>
#include <vice/runtime/reality_matrix.hpp>
#include <vice/runtime/sun_shadow.hpp>
#include "tone_map_frame_constants.hpp"
#include <vice/render/constant_ring.hpp>
#include <vice/render/dynamic_resolution.hpp>
#include <vice/render/upscaler.hpp>
#include <vice/runtime/directional_shadow.hpp>

#include <vice/render/shader_asset.hpp>
#include <vice/render/authored_tangent_file.hpp>
#include <vice/render/authored_tangent_material.hpp>
#include <vice/runtime/gpu_cluster_instance_remap.hpp>
#include <vice/runtime/gpu_cluster_visibility.hpp>
#include <vice/runtime/gpu_draw_batches.hpp>
#include <vice/runtime/gpu_instance_table.hpp>
#include <vice/runtime/gpu_meshlet_table.hpp>
#include <vice/runtime/hiz.hpp>
#include <vice/runtime/hiz_occlusion.hpp>
#include <vice/runtime/post_process.hpp>
#include <vice/runtime/ray_tracing_scene.hpp>
#include <vice/runtime/ray_tracing_scene_executor.hpp>
#include <vice/runtime/render_streaming.hpp>
#include <vice/runtime/resource_residency.hpp>
#include <vice/runtime/visibility.hpp>

#include "bloom_shaders.hpp"
#include "fallback_shaders.hpp"
#include "depth_shaders.hpp"
#include "directional_shadow_cache.hpp"
#include "directional_shadow_tile_clear.hpp"
#include "environment_pipeline.hpp"
#include "gpu_material_scene.hpp"
#include "gpu_motion_history.hpp"
#include "gpu_pbr_batches.hpp"
#include "gpu_shadow_batches.hpp"
#include "hiz_history.hpp"
#include <vice/runtime/local_first_person.hpp>
#include "material_pipeline.hpp"
#include <vice/runtime/planets.hpp>
#include <vice/runtime/star_catalog.hpp>
#include "sky_shaders.hpp"
#include "taa_shaders.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace vice::runtime {
namespace {

// The cascades use orthographic clip space with a [0, 1] depth interval.
[[nodiscard]] bool directional_shadow_intersects(const math::Mat4& projection,
    const math::Vec3 center, const float radius) noexcept {
    for (std::size_t axis = 0U; axis < 3U; ++axis) {
        const math::Vec3 row{projection(axis, 0), projection(axis, 1), projection(axis, 2)};
        const float position = math::dot(row, center) + projection(axis, 3);
        const float extent = radius * std::sqrt(math::dot(row, row)) + 1e-5F;
        const float minimum = axis == 2U ? 0.0F : -1.0F;
        if (position + extent < minimum || position - extent > 1.0F) return false;
    }
    return true;
}

constexpr float runtime_fov = 0.82F;

static constexpr std::array mesh_attributes{
    render::VertexAttributeDesc{
        .semantic = "POSITION",
        .semantic_index = 0,
        .shader_location = 0,
        .format = render::VertexFormat::float32x3,
        .offset = 0,
    },
    render::VertexAttributeDesc{
        .semantic = "COLOR",
        .semantic_index = 0,
        .shader_location = 1,
        .format = render::VertexFormat::float32x3,
        .offset = 12,
    },
    render::VertexAttributeDesc{
        .semantic = "NORMAL",
        .semantic_index = 0,
        .shader_location = 2,
        .format = render::VertexFormat::float32x3,
        .offset = 24,
    },
    render::VertexAttributeDesc{
        .semantic = "TEXCOORD",
        .semantic_index = 0,
        .shader_location = 3,
        .format = render::VertexFormat::float32x2,
        .offset = 36,
    },
};

static constexpr std::array mesh_layouts{
    render::VertexBufferLayoutDesc{
        .stride = sizeof(render::MeshVertex),
        .step_mode = render::VertexStepMode::per_vertex,
        .step_rate = 1,
        .attributes = mesh_attributes,
    },
};

static constexpr std::array vertex_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 1,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 2,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
};

static constexpr std::array motion_vertex_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 1,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 2,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 3,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
};

constexpr render::ShaderBindingKey frame_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey gpu_model_table_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 1,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey gpu_compacted_instance_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 2,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey gpu_motion_previous_model_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 2,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey gpu_motion_compacted_instance_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 3,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey gpu_pbr_model_table_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey gpu_pbr_compacted_instance_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 1,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey gpu_pbr_instance_material_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 2,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey gpu_pbr_material_record_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 3,
    .space = 0,
    .array_element = 0,
};

[[nodiscard]] constexpr render::ShaderBindingKey gpu_pbr_material_texture_binding(
    const std::uint32_t array_element
) noexcept {
    return render::ShaderBindingKey{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 0,
        .space = 1,
        .array_element = array_element,
    };
}

[[nodiscard]] constexpr render::ShaderBindingKey gpu_pbr_material_sampler_binding(
    const std::uint32_t array_element
) noexcept {
    return render::ShaderBindingKey{
        .register_class = render::ShaderRegisterClass::sampler,
        .binding = 0,
        .space = 1,
        .array_element = array_element,
    };
}

[[nodiscard]] constexpr render::ShaderBindingKey gpu_pbr_lighting_texture_binding(
    const std::uint32_t binding
) noexcept {
    return render::ShaderBindingKey{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = binding,
        .space = 2,
        .array_element = 0,
    };
}

[[nodiscard]] constexpr render::ShaderBindingKey gpu_pbr_lighting_sampler_binding(
    const std::uint32_t binding
) noexcept {
    return render::ShaderBindingKey{
        .register_class = render::ShaderRegisterClass::sampler,
        .binding = binding,
        .space = 2,
        .array_element = 0,
    };
}

constexpr render::ShaderBindingKey material_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 1,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey base_color_texture_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey normal_texture_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 1,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey orm_texture_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 2,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey emissive_texture_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 3,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey material_sampler_binding{
    .register_class = render::ShaderRegisterClass::sampler,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

[[nodiscard]] constexpr render::ShaderBindingKey shadow_texture_binding(
    const std::uint32_t base,
    const std::size_t cascade_index
) noexcept {
    return render::ShaderBindingKey{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = base + static_cast<std::uint32_t>(cascade_index),
        .space = 0,
        .array_element = 0,
    };
}

[[nodiscard]] constexpr render::ShaderBindingKey point_shadow_texture_binding(
    const std::uint32_t base,
    const std::size_t light_slot,
    const std::size_t face_index
) noexcept {
    return render::ShaderBindingKey{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = base + static_cast<std::uint32_t>(
            light_slot * runtime_point_shadow_face_count + face_index
        ),
        .space = 0,
        .array_element = 0,
    };
}

constexpr render::ShaderBindingKey shadow_sampler_binding{
    .register_class = render::ShaderRegisterClass::sampler,
    .binding = 1,
    .space = 0,
    .array_element = 0,
};

[[nodiscard]] constexpr render::ShaderBindingKey environment_texture_binding(
    const std::size_t source_index,
    const std::uint32_t component
) noexcept {
    return render::ShaderBindingKey{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 8U + static_cast<std::uint32_t>(source_index) * 3U + component,
        .space = 0,
        .array_element = 0,
    };
}

constexpr render::ShaderBindingKey environment_sampler_binding{
    .register_class = render::ShaderRegisterClass::sampler,
    .binding = 2,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey tone_map_constants_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey tone_map_scene_texture_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey exposure_texture_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 1,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey tone_map_sampler_binding{
    .register_class = render::ShaderRegisterClass::sampler,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

static constexpr std::array tone_map_fragment_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 0,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 1,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::sampler,
        .binding = 0,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
};

using detail::ToneMapConstants;

struct BloomConstants {
    float texel_size[2]{1.0F, 1.0F};
    float threshold = 1.0F;
    float soft_knee = 0.5F;
    float strength = 0.08F;
    float direction[2]{};
    float padding = 0.0F;
};

struct SceneLightConstants {
    float position_or_direction[4]{};
    float color_intensity[4]{};
    float parameters[4]{};
};

struct SceneReflectionProjectionConstants {
    math::Mat4 probe_from_model{};
    float half_extents_enabled[4]{};
    float rotation[4]{};
};

struct ScenePointShadowConstants {
    float metadata[4]{};
    math::Mat4 model_to_light{};
    std::array<math::Mat4, runtime_point_shadow_face_count> face_view_projections{};
};

struct PointShadowDrawRange {
    std::uint64_t offset = 0U;
    std::uint32_t count = 0U;
};

struct GpuDefaultFrame {
    math::Mat4 view_projection{};
};

struct GpuFallbackFrame {
    math::Mat4 view_projection{};
    float camera_position[4]{};
    float light_metadata[4]{};
    std::array<SceneLightConstants, max_runtime_lights> lights{};
    std::array<math::Mat4, runtime_shadow_cascade_count> shadow_matrices{};
    float shadow_metadata[4]{};
    float shadow_splits[4]{};
    float camera_forward[4]{};
    float environment_metadata[4]{};
    // Appended weather/cloud shadow data, identical to the PBR scene frame so
    // fallback materials receive the same analytic cloud shadow pattern.
    float cloud_shadow_parameters[4]{};
    float cloud_shadow_animation[4]{};
    float cloud_shadow_camera[4]{};
    float weather_layer_parameters[runtime_weather_layer_count][4]{};
    float weather_layer_shape[runtime_weather_layer_count][4]{};
    float weather_layer_origin[runtime_weather_layer_count][4]{};
    float weather_environment_parameters[4]{};
    float weather_planet_center[4]{};
    // xyz: camera global position (fallback receivers are in global space).
    float weather_camera_global[4]{};
};
static_assert(sizeof(GpuFallbackFrame) == 1136U);
static_assert(offsetof(GpuFallbackFrame, view_projection) == 0U);
static_assert(offsetof(GpuFallbackFrame, camera_position) == 64U);
static_assert(offsetof(GpuFallbackFrame, light_metadata) == 80U);
static_assert(offsetof(GpuFallbackFrame, lights) == 96U);
static_assert(offsetof(GpuFallbackFrame, shadow_matrices) == 480U);
static_assert(offsetof(GpuFallbackFrame, shadow_metadata) == 736U);
static_assert(offsetof(GpuFallbackFrame, shadow_splits) == 752U);
static_assert(offsetof(GpuFallbackFrame, camera_forward) == 768U);
static_assert(offsetof(GpuFallbackFrame, environment_metadata) == 784U);
static_assert(offsetof(GpuFallbackFrame, cloud_shadow_parameters) == 800U);
static_assert(offsetof(GpuFallbackFrame, cloud_shadow_animation) == 816U);
static_assert(offsetof(GpuFallbackFrame, cloud_shadow_camera) == 832U);
static_assert(offsetof(GpuFallbackFrame, weather_layer_parameters) == 848U);
static_assert(offsetof(GpuFallbackFrame, weather_layer_shape) == 928U);
static_assert(offsetof(GpuFallbackFrame, weather_layer_origin) == 1008U);
static_assert(offsetof(GpuFallbackFrame, weather_environment_parameters) == 1088U);
static_assert(offsetof(GpuFallbackFrame, weather_planet_center) == 1104U);
static_assert(offsetof(GpuFallbackFrame, weather_camera_global) == 1120U);

struct SceneConstants {
    math::Mat4 view_projection{};
    math::Mat4 model{};
    float camera_position[4]{};
    float light_metadata[4]{};
    std::array<SceneLightConstants, max_runtime_lights> lights{};
    math::Mat4 shadow_view_projection{};
    float shadow_metadata[4]{};
    std::array<math::Mat4, runtime_shadow_cascade_count - 1U> shadow_cascade_view_projections{};
    float shadow_cascade_splits[4]{};
    float shadow_camera_forward[4]{};
    float environment_metadata[4]{};
    float environment_secondary_metadata[4]{};
    float environment_tertiary_metadata[4]{};
    std::array<SceneReflectionProjectionConstants, 3U> environment_projections{};
    math::Mat4 atmosphere_camera_from_model{};
    float atmosphere_sun_direction_intensity[4]{};
    float atmosphere_sun_color[4]{};
    float atmosphere_parameters[4]{};
    float atmosphere_secondary[4]{};
    float atmosphere_ground_albedo[4]{};
    std::array<ScenePointShadowConstants, runtime_point_shadow_light_count> point_shadows{};
    float ambient_occlusion_metadata[4]{};
};

struct GpuPbrSceneConstants {
    math::Mat4 view_projection{};
    float camera_position[4]{};
    float light_metadata[4]{};
    std::array<SceneLightConstants, max_runtime_lights> lights{};
    math::Mat4 shadow_view_projection{};
    float shadow_metadata[4]{};
    std::array<math::Mat4, runtime_shadow_cascade_count - 1U> shadow_cascade_view_projections{};
    float shadow_cascade_splits[4]{};
    float shadow_camera_forward[4]{};
    float environment_metadata[4]{};
    float environment_secondary_metadata[4]{};
    float environment_tertiary_metadata[4]{};
    std::array<SceneReflectionProjectionConstants, 3U> environment_projections{};
    math::Mat4 atmosphere_camera_from_model{};
    float atmosphere_sun_direction_intensity[4]{};
    float atmosphere_sun_color[4]{};
    float atmosphere_parameters[4]{};
    float atmosphere_secondary[4]{};
    float atmosphere_ground_albedo[4]{};
    std::array<ScenePointShadowConstants, runtime_point_shadow_light_count> point_shadows{};
    float ambient_occlusion_metadata[4]{};
    float sun_shadow_parameters[4]{};
    float sun_shadow_quality_parameters[4]{};
    float cloud_shadow_parameters[4]{};
    float cloud_shadow_animation[4]{};
    float cloud_shadow_camera[4]{};
    float weather_layer_parameters[runtime_weather_layer_count][4]{};
    float weather_layer_shape[runtime_weather_layer_count][4]{};
    float weather_layer_origin[runtime_weather_layer_count][4]{};
    float weather_environment_parameters[4]{};
    // xyz: planet centre relative to the camera. w: 1 when a planet body
    // exists, 0 for the flat-world global +Y fallback.
    float weather_planet_center[4]{};
};

struct MotionConstants {
    math::Mat4 current_view_projection{};
    math::Mat4 previous_view_projection{};
};

struct TaaConstants {
    float texel_size[2]{};
    float history_weight = 0.9F;
    float depth_relative_tolerance = 0.01F;
    float history_valid = 0.0F;
    float motion_rejection = 32.0F;
    float jitter_delta_uv[2]{};
    float depth_range[2]{};
    float depth_absolute_tolerance = 0.015F;
    float reactive_transparency = 1.0F;
    float current_jitter[4]{};
};

static_assert(sizeof(GpuDefaultFrame) == 64U);
static_assert(sizeof(ToneMapConstants) == 96U);
static_assert(sizeof(BloomConstants) == 32U);
static_assert(sizeof(SceneLightConstants) == 48U);
static_assert(sizeof(SceneReflectionProjectionConstants) == 96U);
static_assert(sizeof(ScenePointShadowConstants) == 464U);
static_assert(sizeof(SceneConstants) == 2272U);
static_assert(sizeof(GpuPbrSceneConstants) == 2560U);
static_assert(offsetof(GpuPbrSceneConstants, view_projection) == 0U);
static_assert(offsetof(GpuPbrSceneConstants, camera_position) == 64U);
static_assert(offsetof(GpuPbrSceneConstants, light_metadata) == 80U);
static_assert(offsetof(GpuPbrSceneConstants, lights) == 96U);
static_assert(offsetof(GpuPbrSceneConstants, shadow_view_projection) == 480U);
static_assert(offsetof(GpuPbrSceneConstants, shadow_metadata) == 544U);
static_assert(offsetof(GpuPbrSceneConstants, shadow_cascade_view_projections) == 560U);
static_assert(offsetof(GpuPbrSceneConstants, shadow_cascade_splits) == 752U);
static_assert(offsetof(GpuPbrSceneConstants, shadow_camera_forward) == 768U);
static_assert(offsetof(GpuPbrSceneConstants, environment_metadata) == 784U);
static_assert(offsetof(GpuPbrSceneConstants, environment_secondary_metadata) == 800U);
static_assert(offsetof(GpuPbrSceneConstants, environment_tertiary_metadata) == 816U);
static_assert(offsetof(GpuPbrSceneConstants, environment_projections) == 832U);
static_assert(offsetof(GpuPbrSceneConstants, atmosphere_camera_from_model) == 1120U);
static_assert(offsetof(GpuPbrSceneConstants, atmosphere_sun_direction_intensity) == 1184U);
static_assert(offsetof(GpuPbrSceneConstants, atmosphere_sun_color) == 1200U);
static_assert(offsetof(GpuPbrSceneConstants, atmosphere_parameters) == 1216U);
static_assert(offsetof(GpuPbrSceneConstants, atmosphere_secondary) == 1232U);
static_assert(offsetof(GpuPbrSceneConstants, atmosphere_ground_albedo) == 1248U);
static_assert(offsetof(GpuPbrSceneConstants, point_shadows) == 1264U);
static_assert(offsetof(GpuPbrSceneConstants, ambient_occlusion_metadata) == 2192U);
static_assert(offsetof(GpuPbrSceneConstants, sun_shadow_parameters) == 2208U);
static_assert(offsetof(GpuPbrSceneConstants, sun_shadow_quality_parameters) == 2224U);
static_assert(offsetof(GpuPbrSceneConstants, cloud_shadow_parameters) == 2240U);
static_assert(offsetof(GpuPbrSceneConstants, cloud_shadow_animation) == 2256U);
static_assert(offsetof(GpuPbrSceneConstants, cloud_shadow_camera) == 2272U);
static_assert(offsetof(GpuPbrSceneConstants, weather_layer_parameters) == 2288U);
static_assert(offsetof(GpuPbrSceneConstants, weather_layer_shape) == 2368U);
static_assert(offsetof(GpuPbrSceneConstants, weather_layer_origin) == 2448U);
static_assert(offsetof(GpuPbrSceneConstants, weather_environment_parameters) == 2528U);
static_assert(offsetof(GpuPbrSceneConstants, weather_planet_center) == 2544U);
static_assert(sizeof(MotionConstants) == 128U);
static_assert(sizeof(TaaConstants) == 64U);

constexpr std::string_view motion_hlsl_source = R"(
cbuffer MotionFrame : register(b0) {
    float4x4 current_view_projection;
    float4x4 previous_view_projection;
};
StructuredBuffer<float4x4> current_models : register(t1);
StructuredBuffer<float4x4> previous_models : register(t2);
StructuredBuffer<uint> compacted_instance_indices : register(t3);
struct VertexIn {
    float3 position : POSITION0;
    float3 previous_position : POSITION1;
};
struct MotionVertexOut {
    float4 position : SV_Position;
    float4 current_clip : TEXCOORD0;
    float4 previous_clip : TEXCOORD1;
};
MotionVertexOut vice_runtime_motion_vs(VertexIn input, uint instance_id : SV_InstanceID) {
    MotionVertexOut output;
    const uint scene_instance = compacted_instance_indices[instance_id];
    const float4 current_world = mul(
        current_models[scene_instance], float4(input.position, 1.0)
    );
    const float4 previous_world = mul(
        previous_models[scene_instance], float4(input.previous_position, 1.0)
    );
    output.current_clip = mul(current_view_projection, current_world);
    output.previous_clip = mul(previous_view_projection, previous_world);
    output.position = output.current_clip;
    // This replay has its own compiled vertex program. Give read-only depth
    // testing two single-precision depth steps for cross-program rounding,
    // while keeping the physical clip positions unchanged for reprojection.
    output.position.z -= 1.1920928955e-7 * output.position.w;
    return output;
}
float4 vice_runtime_motion_fs(MotionVertexOut input) : SV_Target0 {
    const float current_w = abs(input.current_clip.w) > 0.000001
        ? input.current_clip.w
        : (input.current_clip.w < 0.0 ? -0.000001 : 0.000001);
    const float previous_w = abs(input.previous_clip.w) > 0.000001
        ? input.previous_clip.w
        : (input.previous_clip.w < 0.0 ? -0.000001 : 0.000001);
    const float2 current_ndc = input.current_clip.xy / current_w;
    const float2 previous_ndc = input.previous_clip.xy / previous_w;
    const float2 velocity = (current_ndc - previous_ndc) * float2(0.5, -0.5);
    return float4(velocity, input.previous_clip.w, 1.0);
}
)";

constexpr std::string_view motion_metal_source = R"(
#include <metal_stdlib>
using namespace metal;
struct MotionFrame {
    float4x4 current_view_projection;
    float4x4 previous_view_projection;
};
struct VertexIn {
    float3 position [[attribute(11)]];
    float3 previous_position [[attribute(15)]];
};
struct MotionVertexOut {
    float4 position [[position]];
    float4 current_clip;
    float4 previous_clip;
};
vertex MotionVertexOut vice_runtime_motion_vs(
    VertexIn input [[stage_in]],
    constant MotionFrame& frame [[buffer(0)]],
    device const float4x4* current_models [[buffer(1)]],
    device const float4x4* previous_models [[buffer(2)]],
    device const uint* compacted_instance_indices [[buffer(3)]],
    uint instance_id [[instance_id]]) {
    MotionVertexOut output;
    const uint scene_instance = compacted_instance_indices[instance_id];
    const float4 current_world = current_models[scene_instance] * float4(input.position, 1.0);
    const float4 previous_world = previous_models[scene_instance] * float4(input.previous_position, 1.0);
    output.current_clip = frame.current_view_projection * current_world;
    output.previous_clip = frame.previous_view_projection * previous_world;
    output.position = output.current_clip;
    // This replay has its own compiled vertex program. Give read-only depth
    // testing two single-precision depth steps for cross-program rounding,
    // while keeping the physical clip positions unchanged for reprojection.
    output.position.z -= 1.1920928955e-7 * output.position.w;
    return output;
}
fragment float4 vice_runtime_motion_fs(MotionVertexOut input [[stage_in]]) {
    const float current_w = abs(input.current_clip.w) > 0.000001
        ? input.current_clip.w
        : (input.current_clip.w < 0.0 ? -0.000001 : 0.000001);
    const float previous_w = abs(input.previous_clip.w) > 0.000001
        ? input.previous_clip.w
        : (input.previous_clip.w < 0.0 ? -0.000001 : 0.000001);
    const float2 current_ndc = input.current_clip.xy / current_w;
    const float2 previous_ndc = input.previous_clip.xy / previous_w;
    const float2 velocity = (current_ndc - previous_ndc) * float2(0.5, -0.5);
    return float4(velocity, input.previous_clip.w, 1.0);
}
)";

constexpr std::string_view tone_map_hlsl_source = R"(
cbuffer ToneMapFrame : register(b0) {
    float4 tone_map_data;
    float4 focus_blur;
    float4 grade_control;
    float4 grade_lift;
    float4 grade_gamma;
    float4 grade_gain;
};
Texture2D<float4> scene_color : register(t0);
Texture2D<float4> exposure_history : register(t1);
SamplerState scene_sampler : register(s0);
struct ToneMapVertexOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};
ToneMapVertexOut vice_runtime_tonemap_vs(uint vertex_id : SV_VertexID) {
    const float2 uvs[3] = {
        float2(0.0, 0.0),
        float2(2.0, 0.0),
        float2(0.0, 2.0)
    };
    ToneMapVertexOut output;
    output.uv = uvs[vertex_id];
    output.position = float4(
        output.uv.x * 2.0 - 1.0,
        1.0 - output.uv.y * 2.0,
        0.0,
        1.0
    );
    return output;
}
float3 vice_aces_fitted(float3 color) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return saturate((color * (a * color + b)) / (color * (c * color + d) + e));
}
float3 vice_apply_color_grade(float3 color) {
    const float temperature = clamp(grade_control.z, -1.0, 1.0);
    const float tint = clamp(grade_control.w, -1.0, 1.0);
    color.r *= 1.0 + temperature * 0.18 + tint * 0.06;
    color.g *= 1.0 - tint * 0.12;
    color.b *= 1.0 - temperature * 0.18 + tint * 0.06;
    color = pow(max(color * max(grade_gain.rgb, 0.0) + grade_lift.rgb, 0.0),
        1.0 / max(grade_gamma.rgb, 0.0001));
    const float contrast = max(grade_control.x, 0.0);
    color = (color - 0.18) * contrast + 0.18;
    color = max(color, 0.0);
    const float luma = dot(color, float3(0.2126, 0.7152, 0.0722));
    color = luma + (color - luma) * max(grade_control.y, 0.0);
    return max(color, 0.0);
}
float3 vice_filmic_tonemap(float3 color) {
    float3 mapped = vice_aces_fitted(color);
    const float luma = dot(mapped, float3(0.2126, 0.7152, 0.0722));
    const float highlight = saturate((luma - 0.65) / 0.35);
    const float desaturate = highlight * highlight * (3.0 - 2.0 * highlight) * 0.42;
    return saturate(luma + (mapped - luma) * (1.0 - desaturate));
}
float vice_linear_to_srgb_channel(float value) {
    value = saturate(value);
    return value <= 0.0031308
        ? value * 12.92
        : 1.055 * pow(value, 1.0 / 2.4) - 0.055;
}
// Runs on a single pixel before tone mapping. Center weighting avoids sky
// and fixture fringes steering the view, while log luminance preserves the
// influence of dark shopfronts and closes up smoothly on bright streets.
// Night-only highlight shoulder (ADR 0060). Compresses exposed luminance
// above the knee with a soft curve that approaches knee + range, and scales
// RGB by the luminance ratio so hue and saturation survive. The strength
// follows night, so daylight (night = 0) returns the input unchanged.
float3 vice_night_highlight_shoulder(float3 hdr, float night) {
    if (night <= 0.0) return hdr;
    const float knee = 0.85;
    const float range = 0.25;
    const float luma = dot(hdr, float3(0.2126, 0.7152, 0.0722));
    if (luma <= knee) return hdr;
    const float over = luma - knee;
    const float compressed = knee + over / (1.0 + over / range);
    const float target = lerp(luma, compressed, night);
    return hdr * (target / max(luma, 1.0e-6));
}
float4 vice_runtime_meter_fs(ToneMapVertexOut input) : SV_Target0 {
    if (tone_map_data.z < 0.5) return float4(1.0, 0.18, 0.0, 1.0);
    float sum = 0.0;
    float weights = 0.0;
    for (int y = 0; y < 7; ++y) {
        for (int x = 0; x < 7; ++x) {
            const float2 p = (float2(x,y) - 3.0) / 3.0;
            const float2 uv = 0.5 + p * float2(0.40, 0.34);
            const float weight = exp(-dot(p,p) * 0.8);
            const float3 rgb = scene_color.SampleLevel(scene_sampler, uv, 0.0).rgb;
            const float luma = dot(max(rgb,0.0),float3(0.2126,0.7152,0.0722));
            // Floor near moonless starlight so a black frame cannot demand infinite gain.
            sum += log2(clamp(luma, 1.0e-5, 8.0)) * weight;
            weights += weight;
        }
    }
    const float log_average = sum / weights;
    // Night-only percentile metering. A dark near-field cockpit or dash can
    // dominate the center-weighted log average and demand huge night gain.
    // Rank the 49 samples by log luminance and take the 65th percentile, so
    // the brighter surroundings (sky, lit streets) set the night exposure.
    float log_samples[49];
    int sample_index = 0;
    for (int y = 0; y < 7; ++y) {
        for (int x = 0; x < 7; ++x) {
            const float2 p = (float2(x,y) - 3.0) / 3.0;
            const float2 uv = 0.5 + p * float2(0.40, 0.34);
            const float3 rgb = scene_color.SampleLevel(scene_sampler, uv, 0.0).rgb;
            const float luma = dot(max(rgb,0.0),float3(0.2126,0.7152,0.0722));
            log_samples[sample_index++] = log2(clamp(luma, 1.0e-5, 8.0));
        }
    }
    for (int i = 1; i < 49; ++i) {
        const float value = log_samples[i];
        int j = i - 1;
        while (j >= 0 && log_samples[j] > value) {
            log_samples[j + 1] = log_samples[j];
            --j;
        }
        log_samples[j + 1] = value;
    }
    const float log_percentile = log_samples[32];
    const float average = exp2(log_average);
    const float key_ratio = 0.19 / average;
    // Daylight keeps the previous narrow response and the log average.
    // Below middle gray the target key falls as the scene darkens
    // (Krawczyk-style key that drops with luminance): exposure grows with
    // key_ratio^0.42 instead of nearly tracking 1/luminance, capped at 128
    // (2^7). At the 1e-5 meter floor the gain is about 86, so night stays
    // low-key and emissive windows do not blow out.
    float target = clamp(key_ratio, 0.62, 1.72);
    if (key_ratio > 1.72) {
        const float night_average = exp2(max(log_average, log_percentile));
        const float night_ratio = 0.19 / night_average;
        target = min(1.72 * pow(max(night_ratio, 1.72) / 1.72, 0.42), 128.0);
    }
    if (tone_map_data.y < 0.5) return float4(target, average, 0.0, 1.0);
    const float previous = exposure_history.Load(int3(0,0,0)).x;
    const float speed = max(tone_map_data.w, 0.25);
    const float rate = (target < previous ? 3.2 : 1.2) * speed;
    const float adapted = lerp(previous, target, 1.0 - exp(-rate * tone_map_data.x));
    const float previous_luma = exposure_history.Load(int3(0,0,0)).y;
    const float adapted_luma = previous_luma > 0.0
        ? lerp(previous_luma, average, 1.0 - exp(-rate * tone_map_data.x))
        : average;
    return float4(adapted, adapted_luma, 0.0, 1.0);
}
float4 vice_runtime_tonemap_fs(ToneMapVertexOut input) : SV_Target0 {
    float3 color = scene_color.Sample(scene_sampler, input.uv).rgb;
    if (focus_blur.x > 0.0) {
        uint w, h;
        scene_color.GetDimensions(w, h);
        const float2 d = focus_blur.x / float2(w, h);
        color = color * 0.40 + 0.15 * (
            scene_color.SampleLevel(scene_sampler, input.uv + d, 0).rgb +
            scene_color.SampleLevel(scene_sampler, input.uv - d, 0).rgb +
            scene_color.SampleLevel(scene_sampler, input.uv + float2(d.x, -d.y), 0).rgb +
            scene_color.SampleLevel(scene_sampler, input.uv + float2(-d.x, d.y), 0).rgb);
    }
    const float4 exposure_state = exposure_history.Load(int3(0,0,0));
    float3 hdr = max(color * (tone_map_data.x * exposure_state.x), 0.0);
    const float2 centered = input.uv * 2.0 - 1.0;
    const float radius_squared = dot(centered, centered);
    const float vignette = 1.0 - saturate(tone_map_data.y) *
        smoothstep(tone_map_data.z, tone_map_data.w, radius_squared);
    hdr *= vignette;
    // Scotopic vision: rods are blue-sensitive and colour discrimination fades.
    // Drive it from the metered scene luminance, not the exposed pixel, so a
    // bright moon in a dark sky does not look photopic by itself.
    const float scene_luma = max(exposure_state.y, 1.0e-6);
    float scotopic = saturate((log2(0.03) - log2(scene_luma)) / 5.0);
    const float hdr_luma = dot(hdr, float3(0.2126, 0.7152, 0.0722));
    // Night factor from the adapted exposure. Daylight exposure never exceeds
    // 1.72, so night is exactly 0 and the daylight path is unchanged.
    const float night = smoothstep(2.0, 8.0, exposure_state.x);
    if (night > 0.0) {
        // Cone recovery: bright pixels are seen by cones, so the rod shift
        // fades out between exposed luminance 0.08 and 0.8.
        const float cones = smoothstep(0.08, 0.8, hdr_luma);
        scotopic *= lerp(1.0, 1.0 - cones, night);
    }
    const float3 rod = hdr_luma * float3(0.55, 0.78, 1.25);
    hdr = lerp(hdr, rod, scotopic * 0.72);
    const float rod_luma = dot(hdr, float3(0.2126, 0.7152, 0.0722));
    hdr = lerp(float3(rod_luma, rod_luma, rod_luma), hdr, 1.0 - 0.55 * scotopic);
    hdr = vice_night_highlight_shoulder(hdr, night);
    const float3 mapped = vice_filmic_tonemap(vice_apply_color_grade(hdr));
    return float4(
        vice_linear_to_srgb_channel(mapped.r),
        vice_linear_to_srgb_channel(mapped.g),
        vice_linear_to_srgb_channel(mapped.b),
        1.0
    );
}
)";

constexpr std::string_view tone_map_metal_source = R"(
#include <metal_stdlib>
using namespace metal;
struct ToneMapFrame {
    float4 tone_map_data;
    float4 focus_blur;
    float4 grade_control;
    float4 grade_lift;
    float4 grade_gamma;
    float4 grade_gain;
};
struct ToneMapVertexOut {
    float4 position [[position]];
    float2 uv;
};
vertex ToneMapVertexOut vice_runtime_tonemap_vs(uint vertex_id [[vertex_id]]) {
    constexpr float2 uvs[3] = {
        float2(0.0, 0.0),
        float2(2.0, 0.0),
        float2(0.0, 2.0)
    };
    ToneMapVertexOut output;
    output.uv = uvs[vertex_id];
    output.position = float4(
        output.uv.x * 2.0 - 1.0,
        1.0 - output.uv.y * 2.0,
        0.0,
        1.0
    );
    return output;
}
float3 vice_aces_fitted(float3 color) {
    constexpr float a = 2.51;
    constexpr float b = 0.03;
    constexpr float c = 2.43;
    constexpr float d = 0.59;
    constexpr float e = 0.14;
    return clamp((color * (a * color + b)) / (color * (c * color + d) + e), 0.0, 1.0);
}
float3 vice_apply_color_grade(float3 color, constant ToneMapFrame& frame) {
    const float temperature = clamp(frame.grade_control.z, -1.0f, 1.0f);
    const float tint = clamp(frame.grade_control.w, -1.0f, 1.0f);
    color.r *= 1.0f + temperature * 0.18f + tint * 0.06f;
    color.g *= 1.0f - tint * 0.12f;
    color.b *= 1.0f - temperature * 0.18f + tint * 0.06f;
    color = pow(max(color * max(frame.grade_gain.rgb, float3(0.0f)) + frame.grade_lift.rgb, float3(0.0f)),
        1.0f / max(frame.grade_gamma.rgb, float3(0.0001f)));
    const float contrast = max(frame.grade_control.x, 0.0f);
    color = (color - 0.18f) * contrast + 0.18f;
    color = max(color, float3(0.0f));
    const float luma = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
    color = luma + (color - luma) * max(frame.grade_control.y, 0.0f);
    return max(color, float3(0.0f));
}
float3 vice_filmic_tonemap(float3 color) {
    float3 mapped = vice_aces_fitted(color);
    const float luma = dot(mapped, float3(0.2126f, 0.7152f, 0.0722f));
    const float highlight = clamp((luma - 0.65f) / 0.35f, 0.0f, 1.0f);
    const float desaturate = highlight * highlight * (3.0f - 2.0f * highlight) * 0.42f;
    return clamp(luma + (mapped - luma) * (1.0f - desaturate), 0.0f, 1.0f);
}
float vice_linear_to_srgb_channel(float value) {
    value = clamp(value, 0.0, 1.0);
    return value <= 0.0031308
        ? value * 12.92
        : 1.055 * pow(value, 1.0 / 2.4) - 0.055;
}
// Night-only highlight shoulder (ADR 0060). See the HLSL version.
float3 vice_night_highlight_shoulder(float3 hdr, float night) {
    if (night <= 0.0f) return hdr;
    constexpr float knee = 0.85f;
    constexpr float range = 0.25f;
    const float luma = dot(hdr, float3(0.2126f, 0.7152f, 0.0722f));
    if (luma <= knee) return hdr;
    const float over = luma - knee;
    const float compressed = knee + over / (1.0f + over / range);
    const float target = mix(luma, compressed, night);
    return hdr * (target / max(luma, 1.0e-6f));
}
fragment float4 vice_runtime_meter_fs(
    ToneMapVertexOut input [[stage_in]],
    constant ToneMapFrame& frame [[buffer(0)]],
    texture2d<float> scene_color [[texture(0)]],
    texture2d<float> exposure_history [[texture(1)]],
    sampler scene_sampler [[sampler(0)]]) {
    if (frame.tone_map_data.z < 0.5f) return float4(1.0f, 0.18f, 0.0f, 1.0f);
    float sum = 0.0f;
    float weights = 0.0f;
    for (int y = 0; y < 7; ++y) {
        for (int x = 0; x < 7; ++x) {
            const float2 p = (float2(x,y) - 3.0f) / 3.0f;
            const float2 uv = 0.5f + p * float2(0.40f, 0.34f);
            const float weight = exp(-dot(p,p) * 0.8f);
            const float3 rgb = scene_color.sample(scene_sampler,uv,level(0.0f)).rgb;
            const float luma = dot(max(rgb,0.0f),float3(0.2126f,0.7152f,0.0722f));
            // Floor near moonless starlight so a black frame cannot demand infinite gain.
            sum += log2(clamp(luma, 1.0e-5f, 8.0f)) * weight;
            weights += weight;
        }
    }
    const float log_average = sum / weights;
    // Night-only percentile metering. A dark near-field cockpit or dash can
    // dominate the center-weighted log average and demand huge night gain.
    // Rank the 49 samples by log luminance and take the 65th percentile, so
    // the brighter surroundings (sky, lit streets) set the night exposure.
    float log_samples[49];
    int sample_index = 0;
    for (int y = 0; y < 7; ++y) {
        for (int x = 0; x < 7; ++x) {
            const float2 p = (float2(x,y) - 3.0f) / 3.0f;
            const float2 uv = 0.5f + p * float2(0.40f, 0.34f);
            const float3 rgb = scene_color.sample(scene_sampler,uv,level(0.0f)).rgb;
            const float luma = dot(max(rgb,0.0f),float3(0.2126f,0.7152f,0.0722f));
            log_samples[sample_index++] = log2(clamp(luma, 1.0e-5f, 8.0f));
        }
    }
    for (int i = 1; i < 49; ++i) {
        const float value = log_samples[i];
        int j = i - 1;
        while (j >= 0 && log_samples[j] > value) {
            log_samples[j + 1] = log_samples[j];
            --j;
        }
        log_samples[j + 1] = value;
    }
    const float log_percentile = log_samples[32];
    const float average = exp2(log_average);
    const float key_ratio = 0.19f / average;
    // Daylight keeps the previous narrow response and the log average.
    // Below middle gray the target key falls as the scene darkens
    // (Krawczyk-style key that drops with luminance): exposure grows with
    // key_ratio^0.42 instead of nearly tracking 1/luminance, capped at 128
    // (2^7). At the 1e-5 meter floor the gain is about 86, so night stays
    // low-key and emissive windows do not blow out.
    float target = clamp(key_ratio, 0.62f, 1.72f);
    if (key_ratio > 1.72f) {
        const float night_average = exp2(max(log_average, log_percentile));
        const float night_ratio = 0.19f / night_average;
        target = min(1.72f * pow(max(night_ratio, 1.72f) / 1.72f, 0.42f), 128.0f);
    }
    if (frame.tone_map_data.y < 0.5f) return float4(target, average, 0.0f, 1.0f);
    const float previous = exposure_history.read(uint2(0)).x;
    const float speed = max(frame.tone_map_data.w, 0.25f);
    const float rate = (target < previous ? 3.2f : 1.2f) * speed;
    const float adapted = mix(previous, target, 1.0f - exp(-rate * frame.tone_map_data.x));
    const float previous_luma = exposure_history.read(uint2(0)).y;
    const float adapted_luma = previous_luma > 0.0f
        ? mix(previous_luma, average, 1.0f - exp(-rate * frame.tone_map_data.x))
        : average;
    return float4(adapted, adapted_luma, 0.0f, 1.0f);
}
fragment float4 vice_runtime_tonemap_fs(
    ToneMapVertexOut input [[stage_in]],
    constant ToneMapFrame& frame [[buffer(0)]],
    texture2d<float> scene_color [[texture(0)]],
    texture2d<float> exposure_history [[texture(1)]],
    sampler scene_sampler [[sampler(0)]]) {
    float3 color = scene_color.sample(scene_sampler, input.uv).rgb;
    if (frame.focus_blur.x > 0.0f) {
        const float2 d = frame.focus_blur.x / float2(scene_color.get_width(), scene_color.get_height());
        color = color * 0.40f + 0.15f * (
            scene_color.sample(scene_sampler, input.uv + d, level(0.0f)).rgb +
            scene_color.sample(scene_sampler, input.uv - d, level(0.0f)).rgb +
            scene_color.sample(scene_sampler, input.uv + float2(d.x, -d.y), level(0.0f)).rgb +
            scene_color.sample(scene_sampler, input.uv + float2(-d.x, d.y), level(0.0f)).rgb);
    }
    const float4 exposure_state = exposure_history.read(uint2(0));
    float3 hdr = max(color * (frame.tone_map_data.x * exposure_state.x), 0.0);
    const float2 centered = input.uv * 2.0 - 1.0;
    const float radius_squared = dot(centered, centered);
    const float vignette = 1.0 - clamp(frame.tone_map_data.y, 0.0, 1.0) *
        smoothstep(frame.tone_map_data.z, frame.tone_map_data.w, radius_squared);
    hdr *= vignette;
    // Scotopic vision: rods are blue-sensitive and colour discrimination fades.
    const float scene_luma = max(exposure_state.y, 1.0e-6f);
    float scotopic = clamp((log2(0.03f) - log2(scene_luma)) / 5.0f, 0.0f, 1.0f);
    const float hdr_luma = dot(hdr, float3(0.2126f, 0.7152f, 0.0722f));
    // Night factor from the adapted exposure. Daylight exposure never exceeds
    // 1.72, so night is exactly 0 and the daylight path is unchanged.
    const float night = smoothstep(2.0f, 8.0f, exposure_state.x);
    if (night > 0.0f) {
        // Cone recovery: bright pixels are seen by cones, so the rod shift
        // fades out between exposed luminance 0.08 and 0.8.
        const float cones = smoothstep(0.08f, 0.8f, hdr_luma);
        scotopic *= mix(1.0f, 1.0f - cones, night);
    }
    const float3 rod = hdr_luma * float3(0.55f, 0.78f, 1.25f);
    hdr = mix(hdr, rod, scotopic * 0.72f);
    const float rod_luma = dot(hdr, float3(0.2126f, 0.7152f, 0.0722f));
    hdr = mix(float3(rod_luma, rod_luma, rod_luma), hdr, 1.0f - 0.55f * scotopic);
    hdr = vice_night_highlight_shoulder(hdr, night);
    const float3 mapped = vice_filmic_tonemap(vice_apply_color_grade(hdr, frame));
    return float4(
        vice_linear_to_srgb_channel(mapped.r),
        vice_linear_to_srgb_channel(mapped.g),
        vice_linear_to_srgb_channel(mapped.b),
        1.0
    );
}
)";

[[nodiscard]] constexpr math::Vec3 add(
    const math::Vec3 left,
    const math::Vec3 right
) noexcept {
    return {left.x + right.x, left.y + right.y, left.z + right.z};
}

[[nodiscard]] constexpr math::Vec3 scaled(
    const math::Vec3 value,
    const float scale
) noexcept {
    return {value.x * scale, value.y * scale, value.z * scale};
}

[[nodiscard]] math::Vec3 rotate_vector(
    const world::AuthoredRotation rotation,
    const math::Vec3 value
) noexcept {
    const math::Vec3 axis{rotation.x, rotation.y, rotation.z};
    const float axis_dot = math::dot(axis, value);
    const float axis_length_squared = math::dot(axis, axis);
    return add(
        add(
            scaled(axis, 2.0F * axis_dot),
            scaled(value, rotation.w * rotation.w - axis_length_squared)
        ),
        scaled(math::cross(axis, value), 2.0F * rotation.w)
    );
}

[[nodiscard]] math::Mat4 scale_matrix(const world::AuthoredScale scale) noexcept {
    math::Mat4 result = math::identity();
    result(0, 0) = scale.x;
    result(1, 1) = scale.y;
    result(2, 2) = scale.z;
    return result;
}

[[nodiscard]] math::Mat4 reflection_probe_from_model(
    const RenderMeshInstance& instance,
    const RuntimeReflectionProbe& probe
) noexcept {
    const math::Vec3 relative_origin{
        static_cast<float>(instance.spatial.global_position.x - probe.position.x),
        static_cast<float>(instance.spatial.global_position.y - probe.position.y),
        static_cast<float>(instance.spatial.global_position.z - probe.position.z),
    };
    const world::AuthoredRotation inverse_probe{
        -probe.authored.rotation.x,
        -probe.authored.rotation.y,
        -probe.authored.rotation.z,
        probe.authored.rotation.w,
    };
    const auto inverse_probe_rotation = math::rotation({
        inverse_probe.x,
        inverse_probe.y,
        inverse_probe.z,
        inverse_probe.w,
    });
    const auto instance_rotation = math::rotation({
        instance.authored.rotation.x,
        instance.authored.rotation.y,
        instance.authored.rotation.z,
        instance.authored.rotation.w,
    });
    const auto instance_linear = math::multiply(
        instance_rotation,
        scale_matrix(instance.authored.scale)
    );
    return math::multiply(
        inverse_probe_rotation,
        math::multiply(math::translation(relative_origin), instance_linear)
    );
}

[[nodiscard]] std::unique_ptr<render::Buffer> create_buffer_with_data(
    render::Device& device,
    const render::BufferUsage usage,
    const std::span<const std::byte> data,
    const std::string_view debug_name
) {
    if (data.empty()) return nullptr;
    render::BufferDesc desc;
    desc.size = data.size();
    desc.usage = usage;
    desc.memory = render::MemoryLocation::cpu_to_gpu;
    desc.debug_name = debug_name;
    auto buffer = device.create_buffer(desc);
    if (!buffer || !buffer->write(0, data)) return nullptr;
    return buffer;
}

[[nodiscard]] std::unique_ptr<render::Buffer> create_gpu_default_frame_buffer(
    render::Device& device
) {
    return render::create_frame_buffered_uniform(
        device, sizeof(GpuFallbackFrame), "VICE Runtime GPU default frame constants"
    );
}

[[nodiscard]] std::unique_ptr<render::Buffer> create_gpu_shadow_frame_buffer(
    render::Device& device
) {
    return render::create_frame_buffered_uniform(
        device, sizeof(GpuDefaultFrame), "VICE Runtime GPU directional shadow frame constants"
    );
}

[[nodiscard]] std::unique_ptr<render::Buffer> create_gpu_pbr_frame_buffer(
    render::Device& device
) {
    return render::create_frame_buffered_uniform(
        device, sizeof(GpuPbrSceneConstants), "VICE Runtime GPU PBR scene constants"
    );
}

class DirectSceneConstants final {
public:
    struct Slice {
        render::Buffer* buffer = nullptr;
        std::uint64_t offset = 0U;
    };

    // Each in-flight frame owns a distinct constant page. Draw slots still
    // have to remain distinct across every pass in a command list.
    void begin_frame() noexcept { next_slot_ = 0U; }

    [[nodiscard]] Slice upload(render::Device& device, const SceneConstants& constants) {
        const auto page_index = next_slot_ / slots_per_page;
        const auto offset = (next_slot_ % slots_per_page) * stride;
        if (page_index == pages_.size()) {
            auto page = render::create_frame_buffered_uniform(
                device,
                stride * slots_per_page,
                "VICE Runtime direct scene constant page"
            );
            if (!page) return {};
            pages_.push_back(std::move(page));
        }
        auto& page = *pages_[page_index];
        if (!page.write(offset, std::as_bytes(std::span{&constants, 1}))) return {};
        ++next_slot_;
        return {&page, offset};
    }

private:
    // D3D12 constant-buffer views require 256-byte aligned addresses.
    static constexpr std::uint64_t alignment = 256U;
    static constexpr std::uint64_t stride = (sizeof(SceneConstants) + alignment - 1U)
        / alignment * alignment;
    static constexpr std::size_t slots_per_page = 256U;
    std::vector<std::unique_ptr<render::Buffer>> pages_;
    std::size_t next_slot_ = 0U;
};

[[nodiscard]] std::unique_ptr<render::Buffer> create_motion_constant_buffer(
    render::Device& device
) {
    return render::create_frame_buffered_uniform(
        device, sizeof(MotionConstants), "VICE Runtime motion-vector constants"
    );
}

[[nodiscard]] std::unique_ptr<render::Buffer> create_taa_constant_buffer(
    render::Device& device
) {
    return render::create_frame_buffered_uniform(
        device, sizeof(TaaConstants), "VICE Runtime TAA constants"
    );
}

[[nodiscard]] std::unique_ptr<render::Buffer> create_bloom_constant_buffer(
    render::Device& device
) {
    return render::create_frame_buffered_uniform(
        device, sizeof(BloomConstants), "VICE Runtime bloom constants"
    );
}

[[nodiscard]] bool write_bloom_constants(
    render::Buffer& buffer,
    const std::uint32_t width,
    const std::uint32_t height,
    const float threshold,
    const float soft_knee,
    const float strength,
    const float direction_x,
    const float direction_y
) {
    const BloomConstants constants{
        .texel_size = {
            1.0F / static_cast<float>(std::max(1U, width)),
            1.0F / static_cast<float>(std::max(1U, height)),
        },
        .threshold = threshold,
        .soft_knee = soft_knee,
        .strength = strength,
        .direction = {direction_x, direction_y},
    };
    return buffer.write(0U, std::as_bytes(std::span{&constants, 1}));
}

[[nodiscard]] std::unique_ptr<render::Buffer> create_sky_constant_buffer(
    render::Device& device
) {
    return render::create_frame_buffered_uniform(
        device, sizeof(detail::SkyConstants), "VICE Runtime sky constants"
    );
}

[[nodiscard]] std::unique_ptr<render::Buffer> create_star_field_constant_buffer(
    render::Device& device
) {
    return render::create_frame_buffered_uniform(
        device, sizeof(detail::StarFieldConstants), "VICE Runtime star field constants"
    );
}

[[nodiscard]] std::unique_ptr<render::Buffer> create_planet_field_constant_buffer(
    render::Device& device
) {
    return render::create_frame_buffered_uniform(
        device, sizeof(detail::PlanetFieldConstants), "VICE Runtime planet field constants"
    );
}

[[nodiscard]] std::unique_ptr<render::Buffer> create_tone_map_constant_buffer(
    render::Device& device
) {
    return render::create_frame_buffered_uniform(
        device, sizeof(ToneMapConstants), "VICE Runtime tone-map constants"
    );
}

[[nodiscard]] float mesh_radius(const render::MeshAsset& mesh) noexcept {
    float radius_squared = 0.0F;
    for (const auto& vertex : mesh.vertices) {
        const float x = vertex.position[0];
        const float y = vertex.position[1];
        const float z = vertex.position[2];
        radius_squared = std::max(radius_squared, x * x + y * y + z * z);
    }
    return std::sqrt(radius_squared);
}

[[nodiscard]] RuntimeCameraView fallback_camera(
    const std::span<const RenderMeshInstance> instances,
    const CookedMeshCatalog& catalog,
    const float aspect
) noexcept {
    if (instances.empty()) {
        const math::Vec3 target{};
        const math::Vec3 eye{6.0F, 4.5F, 8.0F};
        const math::Vec3 forward = math::normalize(target - eye);
        const math::Vec3 up{0.0F, 1.0F, 0.0F};
        const world::Camera camera{
            .projection = world::CameraProjection::perspective,
            .vertical_fov_radians = runtime_fov,
            .near_plane = 0.05F,
            .far_plane = 250.0F,
            .primary = false,
        };
        return RuntimeCameraView{
            .camera = camera,
            .position = eye,
            .forward = forward,
            .up = up,
            .aspect_ratio = aspect,
            .view_projection = math::multiply(
                math::perspective_rh_zo(
                    camera.vertical_fov_radians,
                    aspect,
                    camera.near_plane,
                    camera.far_plane
                ),
                math::look_at_rh(eye, target, up)
            ),
        };
    }

    math::Vec3 minimum{
        static_cast<float>(instances.front().spatial.global_position.x),
        static_cast<float>(instances.front().spatial.global_position.y),
        static_cast<float>(instances.front().spatial.global_position.z),
    };
    math::Vec3 maximum = minimum;

    for (const auto& instance : instances) {
        const math::Vec3 position{
            static_cast<float>(instance.spatial.global_position.x),
            static_cast<float>(instance.spatial.global_position.y),
            static_cast<float>(instance.spatial.global_position.z),
        };
        float radius = 0.5F;
        if (const auto* record = catalog.find(instance.mesh); record != nullptr) {
            const float scale = std::max({
                std::abs(instance.authored.scale.x),
                std::abs(instance.authored.scale.y),
                std::abs(instance.authored.scale.z),
            });
            const float origin_radius = record->static_backing
                ? record->static_backing->origin_radius : mesh_radius(record->asset);
            radius = std::max(radius, origin_radius * scale);
        }
        minimum.x = std::min(minimum.x, position.x - radius);
        minimum.y = std::min(minimum.y, position.y - radius);
        minimum.z = std::min(minimum.z, position.z - radius);
        maximum.x = std::max(maximum.x, position.x + radius);
        maximum.y = std::max(maximum.y, position.y + radius);
        maximum.z = std::max(maximum.z, position.z + radius);
    }

    const math::Vec3 target{
        (minimum.x + maximum.x) * 0.5F,
        (minimum.y + maximum.y) * 0.5F,
        (minimum.z + maximum.z) * 0.5F,
    };
    const math::Vec3 extent{
        maximum.x - minimum.x,
        maximum.y - minimum.y,
        maximum.z - minimum.z,
    };
    const float radius = std::max(1.0F, 0.5F * std::sqrt(math::dot(extent, extent)));
    const float distance = std::max(5.0F, radius / std::tan(runtime_fov * 0.5F) * 1.35F);
    const math::Vec3 direction = math::normalize({1.0F, 0.7F, 1.0F});
    const math::Vec3 eye = add(target, scaled(direction, distance));
    const math::Vec3 forward = math::normalize(target - eye);
    const math::Vec3 up{0.0F, 1.0F, 0.0F};
    const float far_plane = std::max(250.0F, distance + radius * 6.0F);
    const world::Camera camera{
        .projection = world::CameraProjection::perspective,
        .vertical_fov_radians = runtime_fov,
        .near_plane = 0.05F,
        .far_plane = far_plane,
        .primary = false,
    };

    return RuntimeCameraView{
        .camera = camera,
        .position = eye,
        .forward = forward,
        .up = up,
        .aspect_ratio = aspect,
        .view_projection = math::multiply(
            math::perspective_rh_zo(
                camera.vertical_fov_radians,
                aspect,
                camera.near_plane,
                camera.far_plane
            ),
            math::look_at_rh(eye, target, up)
        ),
    };
}

void set_diagnostics(std::string* const diagnostics, std::string message) {
    if (diagnostics != nullptr) *diagnostics = std::move(message);
}

} // namespace

bool CookedMeshCatalog::load(const std::filesystem::path& content_root) {
    records_.clear();
    diagnostics_.clear();

    std::error_code error;
    if (content_root.empty() || !std::filesystem::is_directory(content_root, error)) {
        diagnostics_ = error
            ? "Could not inspect runtime content root: " + error.message()
            : "Runtime content root is not available.";
        return false;
    }

    std::unordered_set<world::ResourceId, world::ResourceIdHash> seen;
    std::filesystem::recursive_directory_iterator iterator{
        content_root,
        std::filesystem::directory_options::skip_permission_denied,
        error,
    };
    const std::filesystem::recursive_directory_iterator end;
    if (error) {
        diagnostics_ = "Could not enumerate runtime content: " + error.message();
        return false;
    }

    for (; iterator != end; iterator.increment(error)) {
        if (error) {
            diagnostics_ = "Could not enumerate runtime content: " + error.message();
            return false;
        }
        if (iterator->path().extension() == ".vtangc") {
            auto base = iterator->path();
            base.replace_extension(".vmeshc");
            std::error_code pair_error;
            if (!std::filesystem::is_regular_file(base, pair_error) || pair_error) {
                diagnostics_ = "Orphan authored tangent companion: " + iterator->path().generic_string();
                return false;
            }
        }
        if (!iterator->is_regular_file() || iterator->path().extension() != ".vmeshc") continue;

        render::MeshAssetFileReceipt receipt{};
        auto loaded = render::load_mesh_asset(iterator->path(), receipt);
        if (!loaded.asset.has_value()) {
            diagnostics_ = "Could not load cooked runtime mesh `" +
                iterator->path().generic_string() + "`: " + loaded.diagnostics;
            return false;
        }
        if (!render::valid(loaded.asset->stable_id)) {
            diagnostics_ = "Cooked runtime mesh has no stable ID: " +
                iterator->path().generic_string();
            return false;
        }

        const world::ResourceId resource{world::PersistentId{loaded.asset->stable_id}};
        if (!seen.insert(resource).second) {
            diagnostics_ = "Duplicate cooked runtime mesh stable ID `" +
                resource.value.to_string() + "`.";
            return false;
        }
        auto companion_path = iterator->path();
        companion_path.replace_extension(".vtangc");
        auto tangents = render::authored_tangent::load(*loaded.asset, companion_path);
        if (!tangents.diagnostics.empty()) {
            diagnostics_ = "Could not load authored tangent companion: " +
                companion_path.generic_string() + ": " + tangents.diagnostics;
            return false;
        }
        const auto companion_bytes = tangents.stream ?
            static_cast<std::uint64_t>(tangents.stream->tangents.size()) * sizeof(render::authored_tangent::VertexTangent) : 0U;
        records_.push_back(CookedMeshRecord{
            .resource_id = resource,
            .path = iterator->path(),
            .asset = std::move(*loaded.asset),
            .additional_resident_geometry_bytes = companion_bytes,
            .file_receipt = receipt,
            .authored_tangents = std::move(tangents.stream),
        });
    }

    return true;
}

void CookedMeshCatalog::release_static_upload_payloads(
    const std::span<const world::ResourceId> rig_meshes
) {
    const std::unordered_set<world::ResourceId, world::ResourceIdHash> pinned(
        rig_meshes.begin(), rig_meshes.end());
    for (auto& record : records_) {
        if (!pinned.contains(record.resource_id)) detail::release_verified_static_upload_payload(record);
    }
}

const CookedMeshRecord* CookedMeshCatalog::find(const world::ResourceId resource_id) const noexcept {
    const auto iterator = std::find_if(
        records_.begin(),
        records_.end(),
        [resource_id](const CookedMeshRecord& record) {
            return record.resource_id == resource_id;
        }
    );
    return iterator == records_.end() ? nullptr : &*iterator;
}

std::span<const CookedMeshRecord> CookedMeshCatalog::records() const noexcept {
    return records_;
}

const std::string& CookedMeshCatalog::diagnostics() const noexcept {
    return diagnostics_;
}

std::vector<RenderMeshInstance> collect_render_mesh_instances(const world::World& world) {
    std::vector<RenderMeshInstance> instances;
    const auto snapshot = detail::vehicle_lamp_render_snapshot(world);
    for (const auto& entity : snapshot.entities) {
        if (!entity.spatial_state.has_value()) continue;
        std::optional<world::ResourceId> mesh;
        std::optional<world::ResourceId> material;
        for (const auto& reference : entity.resource_references) {
            if (!reference.resource.valid()) continue;
            if (reference.role == world::ResourceRole::render_mesh) mesh = reference.resource;
            if (reference.role == world::ResourceRole::render_material) material = reference.resource;
        }
        if (!entity.material.is_nil()) {
            if (const auto owner=world.find(entity.persistent_id)) material=world.resource_reference(*owner,world::ResourceRole::render_material);
        }
        if (!mesh.has_value()) continue;
        instances.push_back(RenderMeshInstance{
            .entity = entity.persistent_id,
            .mesh = *mesh,
            .material = material,
            .spatial = *entity.spatial_state,
            .authored = entity.authored_transform.value_or(world::AuthoredTransform{}),
        });
    }
    return instances;
}

// Direct surface sunlight from the engine celestial sun. Slightly stronger
// than atmosphere.sun_intensity (4.2) so clear noon reaches a roughly 5-6:1
// lit:shadow ratio with bluish sky-lit shadows. The sky, IBL and clouds keep
// using atmosphere.sun_intensity, so sky brightness is unchanged.
constexpr float celestial_surface_sun_intensity = 5.4F;

std::vector<RuntimeLight> collect_runtime_lights(const world::World& world) {
    std::vector<RuntimeLight> lights;
    lights.reserve(max_runtime_lights);
    const auto snapshot = detail::vehicle_lamp_render_snapshot(world);
    for (const auto& entity : snapshot.entities) {
        if (lights.size() >= max_runtime_lights) break;
        if (!entity.spatial_state.has_value() || !entity.light.has_value() || !entity.light->enabled) {
            continue;
        }

        if (entity.dependency) {
            const auto owner = world.find(entity.persistent_id);
            if (!owner || !world.dependency_available(*owner)) continue;
        }
        lights.push_back(detail::build_runtime_light(
            entity.persistent_id, *entity.light, entity.spatial_state->global_position,
            entity.authored_transform.value_or(world::AuthoredTransform{}).rotation
        ));
    }
    return lights;
}

SceneLightConstants pack_scene_light(const RuntimeLight& source) noexcept {
    const bool directional = source.light.type == world::LightType::directional;
    const auto position_or_direction = directional ? source.direction : source.position;
    SceneLightConstants result{
        .position_or_direction = {position_or_direction.x, position_or_direction.y,
                                  position_or_direction.z, directional ? 0.0F : 1.0F},
        .color_intensity = {source.light.color.red, source.light.color.green,
                            source.light.color.blue, source.light.intensity},
        .parameters = {source.light.range},
    };
    if (source.light.type == world::LightType::spot) {
        constexpr float degrees_to_radians = 0.01745329252F;
        // Preserve the existing constant layout. The fourth position lane is
        // 0 for directional, 1 for point, and 2 + cos(outer angle) for spot.
        result.position_or_direction[3] = 2.0F +
            std::cos(source.light.spot_half_angle_degrees * degrees_to_radians);
        result.parameters[1] = source.direction.x;
        result.parameters[2] = source.direction.y;
        result.parameters[3] = source.direction.z;
    }
    return result;
}


RuntimeAtmosphereFrame runtime_atmosphere_frame(
    const std::span<const RuntimeLight> lights
) noexcept {
    RuntimeAtmosphereFrame frame;
    for (const auto& source : lights) {
        if (!source.light.enabled || source.light.type != world::LightType::directional) continue;
        const math::Vec3 direction = math::normalize(source.direction);
        if (math::dot(direction, direction) < 0.99F) continue;
        frame.sun_direction = {-direction.x, -direction.y, -direction.z};
        frame.sun_color = {
            source.light.color.red,
            source.light.color.green,
            source.light.color.blue,
        };
        frame.sun_intensity = source.light.intensity;
        break;
    }
    return frame;
}

float runtime_atmosphere_optical_depth(
    const float camera_height,
    const float surface_height,
    const float distance,
    const RuntimeAtmosphereSettings& settings
) noexcept {
    if (!std::isfinite(distance) || distance <= 0.0F) return 0.0F;
    const float density = std::isfinite(settings.aerial_density)
        ? std::max(settings.aerial_density, 0.0F)
        : 0.0F;
    if (density <= 0.0F) return 0.0F;
    const float falloff = std::isfinite(settings.height_falloff)
        ? std::max(settings.height_falloff, 0.0F)
        : 0.0F;
    if (falloff <= 0.000001F || !std::isfinite(camera_height) || !std::isfinite(surface_height)) {
        return density * distance;
    }
    const float base = std::isfinite(settings.fog_base_height) ? settings.fog_base_height : 0.0F;
    const float camera_relative_height = camera_height - base;
    const float delta_height = surface_height - camera_height;
    const float scaled = falloff * delta_height;
    if (std::abs(scaled) < 0.0001F) {
        return density * std::exp(-falloff * camera_relative_height) * distance;
    }
    return density * std::exp(-falloff * camera_relative_height) *
        (1.0F - std::exp(-scaled)) / scaled * distance;
}

float runtime_atmosphere_height_transmittance(
    const float camera_height,
    const float surface_height,
    const float distance,
    const RuntimeAtmosphereSettings& settings
) noexcept {
    return std::clamp(
        std::exp(-runtime_atmosphere_optical_depth(
            camera_height, surface_height, distance, settings
        )),
        0.0F,
        1.0F
    );
}

float runtime_atmosphere_transmittance(
    const float distance,
    const RuntimeAtmosphereSettings& settings
) noexcept {
    const float base = std::isfinite(settings.fog_base_height) ? settings.fog_base_height : 0.0F;
    return runtime_atmosphere_height_transmittance(base, base, distance, settings);
}

float runtime_atmosphere_density_scale(
    const float camera_altitude_m,
    const RuntimeAtmosphereSettings& settings
) noexcept {
    const float altitude = std::isfinite(camera_altitude_m)
        ? std::max(camera_altitude_m, 0.0F) : 0.0F;
    const float scale_height = std::isfinite(settings.rayleigh_scale_height_m)
        ? std::max(settings.rayleigh_scale_height_m, 1.0F) : 8'500.0F;
    return std::clamp(std::exp(-altitude / scale_height), 0.0F, 1.0F);
}

float runtime_atmosphere_horizon_dip(
    const float camera_altitude_m,
    const RuntimeAtmosphereSettings& settings
) noexcept {
    const float altitude = std::isfinite(camera_altitude_m)
        ? std::max(camera_altitude_m, 0.0F) : 0.0F;
    const float radius = std::isfinite(settings.planetary_radius_m)
        ? std::max(settings.planetary_radius_m, 1.0F) : 6'371'000.0F;
    const float cosine = radius / (radius + altitude);
    return std::acos(std::clamp(cosine, 0.0F, 1.0F));
}

math::Vec3 evaluate_runtime_sky_radiance(
    math::Vec3 view_direction,
    const RuntimeAtmosphereFrame& atmosphere,
    const float camera_altitude_m,
    const bool include_sun_disk
) noexcept {
    constexpr float pi = 3.14159265358979323846F;
    view_direction = math::normalize(view_direction);
    if (math::dot(view_direction, view_direction) < 0.99F) return {};
    math::Vec3 sun_direction = math::normalize(atmosphere.sun_direction);
    if (math::dot(sun_direction, sun_direction) < 0.99F) {
        sun_direction = {0.431934F, 0.863868F, 0.259161F};
    }

    const float sun_intensity = std::max(atmosphere.sun_intensity, 0.0F);
    const auto& settings = atmosphere.settings;
    const float rayleigh_strength = std::max(settings.rayleigh_strength, 0.0F);
    const float mie_strength = std::max(settings.mie_strength, 0.0F);
    const float g = std::clamp(settings.mie_anisotropy, 0.0F, 0.98F);
    const float sun_radius = std::max(settings.sun_angular_radius, 0.0001F);
    const float horizon_falloff = std::max(settings.horizon_falloff, 0.01F);
    const float atmosphere_density = runtime_atmosphere_density_scale(camera_altitude_m, settings);
    const float horizon_dip = runtime_atmosphere_horizon_dip(camera_altitude_m, settings);
    const float mu = std::clamp(math::dot(view_direction, sun_direction), -1.0F, 1.0F);
    const float rayleigh_phase = (3.0F / (16.0F * pi)) * (1.0F + mu * mu);
    const float mie_denominator = std::max(1.0F + g * g - 2.0F * g * mu, 0.0001F);
    const float mie_phase = ((1.0F - g * g) / (4.0F * pi)) /
        std::pow(mie_denominator, 1.5F);
    const float altitude = std::max(view_direction.y, 0.0F);
    const float air_mass = 1.0F / std::max(0.10F + altitude * 0.90F, 0.10F);
    const float beta_mie = 0.021F * mie_strength;
    const float horizon = std::exp(-altitude / horizon_falloff);
    const float disk_inner = std::cos(sun_radius * 0.55F);
    const float disk_outer = std::cos(sun_radius * 2.2F);
    const float disk_t = std::clamp(
        (mu - disk_outer) / std::max(disk_inner - disk_outer, 0.000001F),
        0.0F,
        1.0F
    );
    const float sun_disk = disk_t * disk_t * (3.0F - 2.0F * disk_t);
    // A spherical planet lowers the visible horizon as the camera climbs.
    const float sky_t = std::clamp(
        (view_direction.y + std::sin(horizon_dip) + 0.08F) / 0.105F,
        0.0F,
        1.0F
    );
    const float sky_weight = sky_t * sky_t * (3.0F - 2.0F * sky_t);
    const float sun_height = std::clamp(sun_direction.y * 0.5F + 0.5F, 0.0F, 1.0F);

    const float beta_rayleigh[3]{
        0.0058F * rayleigh_strength,
        0.0135F * rayleigh_strength,
        0.0331F * rayleigh_strength,
    };
    const float sun_color[3]{
        std::max(atmosphere.sun_color.x, 0.0F),
        std::max(atmosphere.sun_color.y, 0.0F),
        std::max(atmosphere.sun_color.z, 0.0F),
    };
    const float artificial_skyglow_color[3]{
        std::max(atmosphere.artificial_skyglow_color.x, 0.0F),
        std::max(atmosphere.artificial_skyglow_color.y, 0.0F),
        std::max(atmosphere.artificial_skyglow_color.z, 0.0F),
    };
    const float artificial_skyglow = std::max(
        atmosphere.artificial_skyglow_zenith_nits, 0.0F
    ) * 0.02F;
    const float artificial_ground_radiance = std::max(
        atmosphere.artificial_ground_illuminance_lux, 0.0F
    ) * 0.000318309886F;
    const float ground[3]{
        std::max(settings.ground_albedo.x, 0.0F),
        std::max(settings.ground_albedo.y, 0.0F),
        std::max(settings.ground_albedo.z, 0.0F),
    };
    float output[3]{};
    for (std::size_t channel = 0U; channel < 3U; ++channel) {
        const float extinction = std::exp(
            -(beta_rayleigh[channel] + beta_mie) * air_mass * 1.35F
        );
        const float scatter =
            (beta_rayleigh[channel] * rayleigh_phase + beta_mie * mie_phase) *
            air_mass * 24.0F * (0.35F + 0.65F * (1.0F - extinction));
        const float solar_horizon_visibility = std::clamp(
            (std::sin(horizon_dip) +
             sun_direction.y + 0.12F) / 0.16F, 0.0F, 1.0F
        );
        const float solar_visibility_smooth = solar_horizon_visibility * solar_horizon_visibility *
            (3.0F - 2.0F * solar_horizon_visibility);
        float sky = sun_color[channel] * sun_intensity * scatter * atmosphere_density *
            solar_visibility_smooth;
        const float horizon_tint = channel == 0U ? 0.018F : (channel == 1U ? 0.011F : 0.006F);
        sky += sun_color[channel] * sun_intensity * horizon * horizon_tint * atmosphere_density *
            solar_visibility_smooth;
        if (include_sun_disk) {
            sky += sun_color[channel] * sun_intensity * sun_disk * 7.5F;
        }
        const float artificial_horizon_profile = 0.18F + 0.82F * horizon;
        sky += artificial_skyglow_color[channel] * artificial_skyglow *
            artificial_horizon_profile;
        if (atmosphere.moon_ambient_intensity > 0.0F) {
            const math::Vec3 moon_dir = math::normalize(atmosphere.moon_direction);
            const float moon_mu = std::clamp(math::dot(view_direction, moon_dir), -1.0F, 1.0F);
            const float moon_scatter = 0.55F + 0.45F * std::max(moon_mu, 0.0F);
            const float moon_c[3]{
                std::max(atmosphere.moon_color.x, 0.0F),
                std::max(atmosphere.moon_color.y, 0.0F),
                std::max(atmosphere.moon_color.z, 0.0F),
            };
            sky += moon_c[channel] * atmosphere.moon_ambient_intensity * moon_scatter *
                   (0.65F + 0.35F * horizon) * atmosphere_density;
        }
        const float moon_ground_c = std::max(
            channel == 0U ? atmosphere.moon_color.x : (channel == 1U ? atmosphere.moon_color.y : atmosphere.moon_color.z),
            0.0F
        );
        const float ground_radiance = ground[channel] * (
            sun_color[channel] * (0.12F * std::clamp(sun_intensity / 4.2F, 0.0F, 1.0F) + sun_intensity * 0.07F * sun_height) * solar_visibility_smooth +
            moon_ground_c * atmosphere.moon_ambient_intensity * 0.35F +
            artificial_ground_radiance
        );
        output[channel] = std::max(
            ground_radiance + (sky - ground_radiance) * sky_weight,
            0.0F
        );
    }
    return {output[0], output[1], output[2]};
}

math::Vec3 evaluate_runtime_sky_radiance(
    math::Vec3 view_direction,
    const RuntimeAtmosphereFrame& atmosphere
) noexcept {
    return evaluate_runtime_sky_radiance(view_direction, atmosphere, 0.0F, true);
}

math::Vec3 evaluate_runtime_sky_radiance(
    math::Vec3 view_direction,
    const RuntimeAtmosphereFrame& atmosphere,
    const float camera_altitude_m
) noexcept {
    return evaluate_runtime_sky_radiance(view_direction, atmosphere, camera_altitude_m, true);
}

math::Vec3 evaluate_runtime_sky_lighting_radiance(
    math::Vec3 view_direction,
    const RuntimeAtmosphereFrame& atmosphere
) noexcept {
    return evaluate_runtime_sky_radiance(view_direction, atmosphere, 0.0F, false);
}

std::vector<RuntimeReflectionProbe> collect_runtime_reflection_probes(const world::World& world) {
    std::vector<RuntimeReflectionProbe> probes;
    const auto snapshot = world.snapshot(world::ComponentPayloadSnapshot::render);
    for (const auto& entity : snapshot.entities) {
        if (!entity.spatial_state.has_value() || !entity.reflection_probe.has_value() ||
            !entity.reflection_probe->enabled) continue;
        std::optional<world::ResourceId> environment;
        std::optional<world::ResourceId> sky_environment;
        for (const auto& reference : entity.resource_references) {
            if (reference.role == world::ResourceRole::reflection_environment && reference.resource.valid()) {
                environment = reference.resource;
            }
            if (reference.role == world::ResourceRole::sky_environment && reference.resource.valid()) {
                sky_environment = reference.resource;
            }
        }
        if (!environment.has_value()) continue;
        probes.push_back(RuntimeReflectionProbe{
            .entity = entity.persistent_id,
            .probe = *entity.reflection_probe,
            .environment = *environment,
            .position = entity.spatial_state->global_position,
            .authored = entity.authored_transform.value_or(world::AuthoredTransform{}),
            .sky_environment = sky_environment,
        });
    }
    return probes;
}

RuntimeReflectionBlend select_runtime_reflection_probes(
    const world::GlobalPosition point,
    const std::span<const RuntimeReflectionProbe> probes
) noexcept {
    struct Candidate {
        world::ResourceId environment{};
        world::PersistentId entity{};
        std::size_t probe_index = 0U;
        float weight = 0.0F;
        std::int32_t priority = 0;
    };
    std::vector<Candidate> candidates;
    for (std::size_t probe_index = 0U; probe_index < probes.size(); ++probe_index) {
        const auto& probe = probes[probe_index];
        if (!probe.probe.enabled || !world::valid(probe.probe) || !probe.environment.valid()) continue;
        const math::Vec3 offset{
            static_cast<float>(point.x - probe.position.x),
            static_cast<float>(point.y - probe.position.y),
            static_cast<float>(point.z - probe.position.z),
        };
        const world::AuthoredRotation inverse{
            -probe.authored.rotation.x,
            -probe.authored.rotation.y,
            -probe.authored.rotation.z,
            probe.authored.rotation.w,
        };
        const math::Vec3 local = rotate_vector(inverse, offset);
        const math::Vec3 extent{
            probe.probe.half_extents.x * probe.authored.scale.x,
            probe.probe.half_extents.y * probe.authored.scale.y,
            probe.probe.half_extents.z * probe.authored.scale.z,
        };
        if (std::abs(local.x) > extent.x || std::abs(local.y) > extent.y || std::abs(local.z) > extent.z) {
            continue;
        }
        const float edge = std::min({
            extent.x - std::abs(local.x),
            extent.y - std::abs(local.y),
            extent.z - std::abs(local.z),
        });
        const float weight = probe.probe.blend_distance <= 0.0F
            ? 1.0F
            : std::clamp(edge / probe.probe.blend_distance, 0.0F, 1.0F);
        if (weight <= 0.0F) continue;
        candidates.push_back(Candidate{
            probe.environment,
            probe.entity,
            probe_index,
            weight,
            probe.probe.priority,
        });
    }

    RuntimeReflectionBlend result;
    if (candidates.empty()) return result;
    const auto best_priority = std::max_element(candidates.begin(), candidates.end(),
        [](const Candidate& left, const Candidate& right) { return left.priority < right.priority; })->priority;
    std::erase_if(candidates, [best_priority](const Candidate& candidate) {
        return candidate.priority != best_priority;
    });
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& left, const Candidate& right) {
        if (left.weight != right.weight) return left.weight > right.weight;
        return std::lexicographical_compare(
            left.entity.bytes().begin(), left.entity.bytes().end(),
            right.entity.bytes().begin(), right.entity.bytes().end()
        );
    });

    float local_sum = 0.0F;
    for (std::size_t index = 0U; index < result.local_environments.size() && index < candidates.size(); ++index) {
        result.local_environments[index] = candidates[index].environment;
        result.local_probe_indices[index] = candidates[index].probe_index;
        result.local_weights[index] = candidates[index].weight;
        local_sum += candidates[index].weight;
    }
    if (local_sum > 1.0F) {
        const float inverse = 1.0F / local_sum;
        for (float& weight : result.local_weights) weight *= inverse;
        result.global_weight = 0.0F;
    } else {
        result.global_weight = 1.0F - local_sum;
    }
    return result;
}

math::Vec3 parallax_correct_reflection_direction(
    const world::GlobalPosition point,
    const math::Vec3 world_direction,
    const RuntimeReflectionProbe& probe
) noexcept {
    const math::Vec3 direction = math::normalize(world_direction);
    if (!probe.probe.enabled || !world::valid(probe.probe) ||
        math::dot(direction, direction) <= 0.0F) {
        return direction;
    }

    const math::Vec3 world_offset{
        static_cast<float>(point.x - probe.position.x),
        static_cast<float>(point.y - probe.position.y),
        static_cast<float>(point.z - probe.position.z),
    };
    const world::AuthoredRotation inverse{
        -probe.authored.rotation.x,
        -probe.authored.rotation.y,
        -probe.authored.rotation.z,
        probe.authored.rotation.w,
    };
    const math::Vec3 local_position = rotate_vector(inverse, world_offset);
    const math::Vec3 local_direction = math::normalize(rotate_vector(inverse, direction));
    const math::Vec3 extent{
        probe.probe.half_extents.x * probe.authored.scale.x,
        probe.probe.half_extents.y * probe.authored.scale.y,
        probe.probe.half_extents.z * probe.authored.scale.z,
    };
    if (extent.x <= 0.0F || extent.y <= 0.0F || extent.z <= 0.0F ||
        std::abs(local_position.x) > extent.x ||
        std::abs(local_position.y) > extent.y ||
        std::abs(local_position.z) > extent.z) {
        return direction;
    }

    float distance = std::numeric_limits<float>::infinity();
    const auto intersect_axis = [&](const float position, const float ray, const float half_extent) {
        if (std::abs(ray) <= 1.0e-6F) return std::numeric_limits<float>::infinity();
        const float first = (-half_extent - position) / ray;
        const float second = (half_extent - position) / ray;
        return std::max(first, second);
    };
    distance = std::min(distance, intersect_axis(local_position.x, local_direction.x, extent.x));
    distance = std::min(distance, intersect_axis(local_position.y, local_direction.y, extent.y));
    distance = std::min(distance, intersect_axis(local_position.z, local_direction.z, extent.z));
    if (!std::isfinite(distance) || distance <= 0.0F) return direction;

    const math::Vec3 local_hit = add(local_position, scaled(local_direction, distance));
    if (math::dot(local_hit, local_hit) <= 1.0e-10F) return direction;
    return math::normalize(rotate_vector(probe.authored.rotation, math::normalize(local_hit)));
}

std::optional<std::size_t> select_runtime_shadow_light(
    const std::span<const RuntimeLight> lights
) noexcept {
    for (std::size_t index = 0; index < lights.size(); ++index) {
        if (lights[index].light.enabled &&
            lights[index].light.type == world::LightType::directional) {
            return index;
        }
    }
    return std::nullopt;
}

std::array<float, runtime_shadow_cascade_count> runtime_shadow_cascade_splits(
    const RuntimeCameraView& camera
) noexcept {
    std::array<float, runtime_shadow_cascade_count> splits{};
    const float near_plane = std::max(0.001F, camera.camera.near_plane);
    const float far_plane = std::min(camera.camera.far_plane, runtime_shadow_distance);
    if (!std::isfinite(camera.camera.vertical_fov_radians) ||
        !std::isfinite(camera.aspect_ratio) ||
        !std::isfinite(near_plane) || !std::isfinite(far_plane) ||
        camera.camera.vertical_fov_radians <= 0.0F || camera.aspect_ratio <= 0.0F ||
        far_plane <= near_plane) {
        return splits;
    }

    for (std::size_t index = 0; index < splits.size(); ++index) {
        const float ratio = static_cast<float>(index + 1U) /
            static_cast<float>(splits.size());
        const float logarithmic = near_plane * std::pow(far_plane / near_plane, ratio);
        const float uniform = near_plane + (far_plane - near_plane) * ratio;
        splits[index] = runtime_shadow_split_lambda * logarithmic +
            (1.0F - runtime_shadow_split_lambda) * uniform;
    }
    splits.back() = far_plane;
    return splits;
}

namespace {

[[nodiscard]] std::array<math::Vec3, 8U> camera_slice_corners(
    const RuntimeCameraView& camera,
    const float near_plane,
    const float far_plane
) noexcept {
    std::array<math::Vec3, 8U> corners{};
    const math::Vec3 forward = math::normalize(camera.forward);
    const math::Vec3 up = math::normalize(camera.up);
    const math::Vec3 right = math::normalize(math::cross(forward, up));
    const float tangent = std::tan(camera.camera.vertical_fov_radians * 0.5F);

    const auto write_plane = [&](const float distance, const std::size_t offset) {
        const float half_height = tangent * distance;
        const float half_width = half_height * camera.aspect_ratio;
        const math::Vec3 center = add(camera.position, scaled(forward, distance));
        const math::Vec3 horizontal = scaled(right, half_width);
        const math::Vec3 vertical = scaled(up, half_height);
        corners[offset + 0U] = add(add(center, horizontal), vertical);
        corners[offset + 1U] = add(add(center, scaled(horizontal, -1.0F)), vertical);
        corners[offset + 2U] = add(add(center, horizontal), scaled(vertical, -1.0F));
        corners[offset + 3U] = add(
            add(center, scaled(horizontal, -1.0F)),
            scaled(vertical, -1.0F)
        );
    };

    write_plane(near_plane, 0U);
    write_plane(far_plane, 4U);
    return corners;
}

[[nodiscard]] RuntimeShadowCascade fitted_shadow_cascade(
    const RuntimeCameraView& camera,
    const RuntimeLight& light,
    const float split_near,
    const float split_far
) noexcept {
    const auto corners = camera_slice_corners(camera, split_near, split_far);
    math::Vec3 center{};
    for (const auto corner : corners) center = add(center, scaled(corner, 1.0F / 8.0F));

    float radius = 1.0F;
    for (const auto corner : corners) {
        const math::Vec3 offset = corner - center;
        radius = std::max(radius, std::sqrt(math::dot(offset, offset)));
    }
    radius *= 1.05F;
    radius = std::ceil(radius * 16.0F) / 16.0F;

    const math::Vec3 direction = math::normalize(light.direction);
    const math::Vec3 backward = scaled(direction, -1.0F);
    math::Vec3 up_reference{0.0F, 1.0F, 0.0F};
    if (std::abs(math::dot(direction, up_reference)) > 0.95F) {
        up_reference = {0.0F, 0.0F, 1.0F};
    }
    const math::Vec3 light_right = math::normalize(math::cross(up_reference, backward));
    const math::Vec3 light_up = math::cross(backward, light_right);

    const float texel_size = (radius * 2.0F) /
        static_cast<float>(runtime_shadow_map_size);
    const float center_right = math::dot(light_right, center);
    const float center_up = math::dot(light_up, center);
    const float snapped_right = std::round(center_right / texel_size) * texel_size;
    const float snapped_up = std::round(center_up / texel_size) * texel_size;
    const math::Vec3 snapped_center = add(
        center,
        add(
            scaled(light_right, snapped_right - center_right),
            scaled(light_up, snapped_up - center_up)
        )
    );

    const float distance = radius * 4.0F + 50.0F;
    const math::Vec3 eye = add(snapped_center, scaled(direction, -distance));
    const float near_depth = 0.1F;
    const float far_depth = distance * 2.0F;
    return RuntimeShadowCascade{
        .split_near = split_near,
        .split_far = split_far,
        .view_projection = math::multiply(
            math::orthographic_rh_zo(
                -radius,
                radius,
                -radius,
                radius,
                near_depth,
                far_depth
            ),
            math::look_at_rh(eye, snapped_center, up_reference)
        ),
    };
}

} // namespace

RuntimeShadowCascadeBlend runtime_shadow_cascade_blend(
    const float world_depth,
    const std::array<float, runtime_shadow_cascade_count>& splits
) noexcept {
    RuntimeShadowCascadeBlend result{};
    const float depth = std::isfinite(world_depth) ? std::max(world_depth, 0.0F) : 0.0F;
    while (result.primary + 1U < splits.size() && depth > splits[result.primary]) {
        ++result.primary;
    }
    result.secondary = result.primary;
    if (result.primary + 1U >= splits.size()) return result;

    const float split_near = result.primary == 0U ? 0.0F : splits[result.primary - 1U];
    const float split_far = splits[result.primary];
    const float span = split_far - split_near;
    if (!std::isfinite(span) || span <= 0.0001F) return result;
    const float width = span * runtime_shadow_transition_fraction;
    if (width <= 0.0001F) return result;
    const float transition_start = split_far - width;
    if (depth <= transition_start) return result;

    result.secondary = result.primary + 1U;
    result.secondary_weight = std::clamp(
        (depth - transition_start) / width,
        0.0F,
        1.0F
    );
    return result;
}

std::optional<RuntimeShadowView> directional_shadow_view(
    const RuntimeCameraView& camera,
    const std::span<const RuntimeLight> lights
) noexcept {
    const auto light_index = select_runtime_shadow_light(lights);
    if (!light_index.has_value()) return std::nullopt;

    const auto& light = lights[*light_index];
    const math::Vec3 direction = math::normalize(light.direction);
    if (math::dot(direction, direction) < 0.99F) return std::nullopt;

    const auto splits = runtime_shadow_cascade_splits(camera);
    if (splits.front() <= camera.camera.near_plane || splits.back() <= splits.front()) {
        return std::nullopt;
    }

    RuntimeShadowView result{
        .light_entity = light.entity,
        .light_index = *light_index,
    };
    const float camera_near = std::max(0.001F, camera.camera.near_plane);
    for (std::size_t index = 0; index < result.cascades.size(); ++index) {
        float fit_near = index == 0U ? camera_near : splits[index - 1U];
        if (index > 0U) {
            const float previous_near = index == 1U ? 0.0F : splits[index - 2U];
            const float previous_span = splits[index - 1U] - previous_near;
            fit_near = std::max(
                camera_near,
                splits[index - 1U] - previous_span * runtime_shadow_transition_fraction
            );
        }
        result.cascades[index] = fitted_shadow_cascade(
            camera,
            light,
            fit_near,
            splits[index]
        );
    }
    return result;
}

RuntimePointShadowFace runtime_point_shadow_face(const math::Vec3 light_to_point) noexcept {
    const float ax = std::abs(light_to_point.x);
    const float ay = std::abs(light_to_point.y);
    const float az = std::abs(light_to_point.z);
    if (ax >= ay && ax >= az) {
        return light_to_point.x >= 0.0F
            ? RuntimePointShadowFace::positive_x : RuntimePointShadowFace::negative_x;
    }
    if (ay >= az) {
        return light_to_point.y >= 0.0F
            ? RuntimePointShadowFace::positive_y : RuntimePointShadowFace::negative_y;
    }
    return light_to_point.z >= 0.0F
        ? RuntimePointShadowFace::positive_z : RuntimePointShadowFace::negative_z;
}

namespace {

constexpr float point_shadow_face_fov = 1.57079632679489661923F;

std::pair<math::Vec3, math::Vec3> point_shadow_face_basis(
    const RuntimePointShadowFace face
) noexcept {
    math::Vec3 direction{};
    math::Vec3 up{0.0F, -1.0F, 0.0F};
    switch (face) {
    case RuntimePointShadowFace::positive_x: direction = {1.0F, 0.0F, 0.0F}; break;
    case RuntimePointShadowFace::negative_x: direction = {-1.0F, 0.0F, 0.0F}; break;
    case RuntimePointShadowFace::positive_y:
        direction = {0.0F, 1.0F, 0.0F}; up = {0.0F, 0.0F, 1.0F}; break;
    case RuntimePointShadowFace::negative_y:
        direction = {0.0F, -1.0F, 0.0F}; up = {0.0F, 0.0F, -1.0F}; break;
    case RuntimePointShadowFace::positive_z: direction = {0.0F, 0.0F, 1.0F}; break;
    case RuntimePointShadowFace::negative_z: direction = {0.0F, 0.0F, -1.0F}; break;
    }
    return {direction, up};
}

float point_shadow_near_plane(const float range) noexcept {
    return std::min(std::max(range * 0.002F, 0.02F), range * 0.25F);
}

} // namespace

math::Mat4 runtime_point_shadow_face_view_projection(
    const RuntimePointShadowFace face,
    const float range
) noexcept {
    if (!std::isfinite(range) || range <= 0.02F) return math::identity();
    const auto [direction, up] = point_shadow_face_basis(face);
    return math::multiply(
        math::perspective_rh_zo(point_shadow_face_fov, 1.0F, point_shadow_near_plane(range), range),
        math::look_at_rh({}, direction, up)
    );
}

RuntimeVisibilityFrustum runtime_point_shadow_face_frustum(
    const RuntimePointShadowFace face,
    const float range
) noexcept {
    if (!std::isfinite(range) || range <= 0.02F) return {};
    const auto [direction, up] = point_shadow_face_basis(face);
    return runtime_visibility_frustum(
        direction, up, point_shadow_face_fov, 1.0F, point_shadow_near_plane(range), range
    );
}

std::array<std::optional<RuntimePointShadowView>, runtime_point_shadow_light_count>
runtime_point_shadow_views(
    const world::GlobalPosition camera_position,
    const std::span<const RuntimeLight> lights,
    const RuntimeVisibilityFrustum* const receiver_frustum
) noexcept {
    struct Candidate {
        std::size_t light_index = 0U;
        double normalized_distance_squared = 0.0;
        float intensity = 0.0F;
    };
    std::vector<Candidate> candidates;
    for (std::size_t index = 0U; index < lights.size(); ++index) {
        const auto& light = lights[index];
        if (!light.light.enabled || light.light.type == world::LightType::directional ||
            !std::isfinite(light.light.range) || light.light.range <= 0.02F) continue;
        const double dx = light.global_position.x - camera_position.x;
        const double dy = light.global_position.y - camera_position.y;
        const double dz = light.global_position.z - camera_position.z;
        const double range = static_cast<double>(light.light.range);
        // Point lights contribute only inside their authored range. The small
        // padding retains boundary receivers under subpixel projection jitter.
        if (receiver_frustum != nullptr && !runtime_visibility_intersects(*receiver_frustum, {
                .center = {static_cast<float>(dx), static_cast<float>(dy), static_cast<float>(dz)},
                .radius = light.light.range + .02F,
            })) continue;
        candidates.push_back(Candidate{
            .light_index = index,
            .normalized_distance_squared = (dx * dx + dy * dy + dz * dz) / (range * range),
            .intensity = light.light.intensity,
        });
    }
    std::sort(candidates.begin(), candidates.end(), [&](const Candidate& left, const Candidate& right) {
        if (left.normalized_distance_squared != right.normalized_distance_squared) {
            return left.normalized_distance_squared < right.normalized_distance_squared;
        }
        if (left.intensity != right.intensity) return left.intensity > right.intensity;
        const auto& left_id = lights[left.light_index].entity.bytes();
        const auto& right_id = lights[right.light_index].entity.bytes();
        if (left_id != right_id) {
            return std::lexicographical_compare(
                left_id.begin(), left_id.end(), right_id.begin(), right_id.end()
            );
        }
        return left.light_index < right.light_index;
    });

    std::array<std::optional<RuntimePointShadowView>, runtime_point_shadow_light_count> result{};
    const std::size_t count = std::min(result.size(), candidates.size());
    for (std::size_t slot = 0U; slot < count; ++slot) {
        const std::size_t light_index = candidates[slot].light_index;
        const auto& light = lights[light_index];
        RuntimePointShadowView view{
            .light_entity = light.entity,
            .light_index = light_index,
            .global_position = light.global_position,
            .range = light.light.range,
        };
        for (std::size_t face_index = 0U; face_index < runtime_point_shadow_face_count; ++face_index) {
            view.face_view_projections[face_index] = runtime_point_shadow_face_view_projection(
                static_cast<RuntimePointShadowFace>(face_index),
                view.range
            );
        }
        result[slot] = view;
    }
    return result;
}

math::Mat4 runtime_model_matrix_relative_to(
    const RenderMeshInstance& instance,
    const world::GlobalPosition origin
) noexcept {
    auto result = math::translation({
        static_cast<float>(instance.spatial.global_position.x - origin.x),
        static_cast<float>(instance.spatial.global_position.y - origin.y),
        static_cast<float>(instance.spatial.global_position.z - origin.z),
    });
    result = math::multiply(
        result,
        math::rotation({
            instance.authored.rotation.x,
            instance.authored.rotation.y,
            instance.authored.rotation.z,
            instance.authored.rotation.w,
        })
    );
    return math::multiply(result, scale_matrix(instance.authored.scale));
}

math::Mat4 runtime_model_matrix(const RenderMeshInstance& instance) noexcept {
    return runtime_model_matrix_relative_to(instance, {});
}

[[nodiscard]] GpuPbrSceneConstants make_gpu_pbr_scene_constants(
    const math::Mat4& view_projection,
    const RuntimeCameraView& runtime_camera,
    const std::span<const RuntimeLight> runtime_lights,
    const std::optional<RuntimeShadowView>& shadow_view,
    const std::array<
        std::optional<RuntimePointShadowView>,
        runtime_point_shadow_light_count
    >& point_shadow_views,
    const RuntimeAtmosphereFrame& atmosphere,
    const detail::RuntimeEnvironmentBinding& global_environment
) noexcept {
    GpuPbrSceneConstants constants{
        .view_projection = view_projection,
        .camera_position = {
            runtime_camera.position.x,
            runtime_camera.position.y,
            runtime_camera.position.z,
            1.0F,
        },
    };
    const std::size_t packed_light_count = std::min(runtime_lights.size(), max_runtime_lights);
    constants.light_metadata[0] = static_cast<float>(packed_light_count);
    for (std::size_t light_index = 0U; light_index < packed_light_count; ++light_index) {
        constants.lights[light_index] = pack_scene_light(runtime_lights[light_index]);
    }

    if (shadow_view.has_value()) {
        constants.shadow_view_projection = shadow_view->cascades[0].view_projection;
        for (std::size_t cascade_index = 1U; cascade_index < runtime_shadow_cascade_count; ++cascade_index) {
            constants.shadow_cascade_view_projections[cascade_index - 1U] =
                shadow_view->cascades[cascade_index].view_projection;
        }
        for (std::size_t cascade_index = 0U; cascade_index < runtime_shadow_cascade_count; ++cascade_index) {
            constants.shadow_cascade_splits[cascade_index] =
                shadow_view->cascades[cascade_index].split_far;
        }
        constants.shadow_camera_forward[0] = runtime_camera.forward.x;
        constants.shadow_camera_forward[1] = runtime_camera.forward.y;
        constants.shadow_camera_forward[2] = runtime_camera.forward.z;
        constants.shadow_metadata[0] = 1.0F;
        constants.shadow_metadata[1] = static_cast<float>(shadow_view->light_index);
        constants.shadow_metadata[2] = 1.0F / static_cast<float>(runtime_shadow_map_size);
        constants.shadow_metadata[3] = 0.0015F;
    }

    if (global_environment.available) {
        constants.environment_metadata[0] = global_environment.intensity;
        constants.environment_metadata[1] = global_environment.rotation_radians;
        constants.environment_metadata[2] = global_environment.max_specular_lod;
        constants.environment_metadata[3] = 1.0F;
    }

    constants.atmosphere_sun_direction_intensity[0] = atmosphere.sun_direction.x;
    constants.atmosphere_sun_direction_intensity[1] = atmosphere.sun_direction.y;
    constants.atmosphere_sun_direction_intensity[2] = atmosphere.sun_direction.z;
    constants.atmosphere_sun_direction_intensity[3] = atmosphere.sun_intensity;
    constants.atmosphere_sun_color[0] = atmosphere.sun_color.x;
    constants.atmosphere_sun_color[1] = atmosphere.sun_color.y;
    constants.atmosphere_sun_color[2] = atmosphere.sun_color.z;
    constants.atmosphere_sun_color[3] = atmosphere.settings.fog_base_height;
    constants.atmosphere_parameters[0] = atmosphere.settings.rayleigh_strength;
    constants.atmosphere_parameters[1] = atmosphere.settings.mie_strength;
    constants.atmosphere_parameters[2] = atmosphere.settings.mie_anisotropy;
    constants.atmosphere_parameters[3] = atmosphere.settings.aerial_density;
    constants.atmosphere_secondary[0] = atmosphere.settings.sun_angular_radius;
    constants.atmosphere_secondary[1] = atmosphere.settings.horizon_falloff;
    constants.atmosphere_secondary[2] = 1.0F;
    constants.atmosphere_ground_albedo[0] = atmosphere.settings.ground_albedo.x;
    constants.atmosphere_ground_albedo[1] = atmosphere.settings.ground_albedo.y;
    constants.atmosphere_ground_albedo[2] = atmosphere.settings.ground_albedo.z;
    constants.atmosphere_ground_albedo[3] = atmosphere.settings.height_falloff;

    for (std::size_t light_slot = 0U; light_slot < point_shadow_views.size(); ++light_slot) {
        if (!point_shadow_views[light_slot].has_value()) continue;
        const auto& point_view = *point_shadow_views[light_slot];
        auto& point_constants = constants.point_shadows[light_slot];
        point_constants.metadata[0] = 1.0F;
        point_constants.metadata[1] = static_cast<float>(point_view.light_index);
        point_constants.metadata[2] = point_view.range;
        point_constants.metadata[3] = 1.0F / static_cast<float>(runtime_point_shadow_map_size);
        point_constants.face_view_projections = point_view.face_view_projections;
    }
    return constants;
}

std::optional<RuntimeCameraView> primary_camera_view(
    const world::World& world,
    const float aspect_ratio
) noexcept {
    if (!std::isfinite(aspect_ratio) || aspect_ratio <= 0.0F) {
        return std::nullopt;
    }
    const auto entity = world.primary_camera();
    if (!entity.has_value()) {
        return std::nullopt;
    }
    const auto camera = world.camera(*entity); // The authored lens is always authoritative.
    const auto spatial = local_camera_spatial(world,*entity);
    const auto persistent_id = world.persistent_id(*entity);
    if (!camera.has_value() || !spatial.has_value() || !persistent_id.has_value()) {
        return std::nullopt;
    }

    const auto transform = local_camera_transform(world,*entity).value_or(world::AuthoredTransform{});
    const math::Vec3 eye{
        static_cast<float>(spatial->global_position.x),
        static_cast<float>(spatial->global_position.y),
        static_cast<float>(spatial->global_position.z),
    };
    const math::Vec3 forward = math::normalize(rotate_vector(transform.rotation, {0.0F, 0.0F, -1.0F}));
    const math::Vec3 up = math::normalize(rotate_vector(transform.rotation, {0.0F, 1.0F, 0.0F}));
    const math::Vec3 target = add(eye, forward);

    return RuntimeCameraView{
        .entity = *persistent_id,
        .camera = *camera,
        .position = eye,
        .forward = forward,
        .up = up,
        .aspect_ratio = aspect_ratio,
        .view_projection = math::multiply(
            math::perspective_rh_zo(
                camera->vertical_fov_radians,
                aspect_ratio,
                camera->near_plane,
                camera->far_plane
            ),
            math::look_at_rh(eye, target, up)
        ),
    };
}

struct RuntimeSceneRenderer::State {
    std::filesystem::path builtin_shader_root;
    RuntimeAstronomySettings astronomy_settings{};
    const RuntimeEnvironmentDebugController* environment_debug = nullptr;
    RuntimeMoonlightFrame last_moonlight{};
    RuntimeRealityMatrixFrame last_reality_matrix{};
    RuntimeRealityMatrixFrame previous_reality_matrix{};
    std::map<std::uint64_t, RuntimeSurfaceStateIntegrator> surface_states_by_region{};
    std::vector<RuntimeArtificialLightSource> artificial_light_sources{};
    float sky_polarizer_angle_radians = 0.0F;
    float sky_polarizer_strength = 0.0F;
    bool far_field_moon_visible = true;
    RuntimeEnvironmentDebugSnapshot last_environment_snapshot{};
    struct MeshGpu {
        std::unique_ptr<render::Buffer> vertices;
        std::unique_ptr<render::Buffer> indices;
        std::unique_ptr<render::Buffer> previous_vertices;
        std::uint32_t index_count = 0;
        RuntimeBoundingSphere bounds{};
        std::uint64_t source_fingerprint = 0;
        std::uint64_t bind_mesh_fingerprint = 0;
        std::uint64_t previous_fingerprint = 0;
        std::unique_ptr<render::Buffer> authored_tangent_vertices{};
    };

    render::Device* device = nullptr;
    std::unique_ptr<PlanetaryTerrainRenderer> planetary_terrain_renderer;
    std::unique_ptr<RuntimeWaterSurfaceRenderer> water_surface_renderer;
    std::optional<RuntimeWaterSurfaceRenderDesc> water_surface_desc;
    std::optional<RuntimeWaterSurfaceRenderDesc> previous_water_surface_desc;
    std::unique_ptr<RuntimeFoliageRenderer> foliage_renderer;
    struct FoliageSubmission {
        std::vector<RuntimeFoliageVertex> vertices;
        std::vector<std::uint32_t> indices;
        std::vector<RuntimeFoliageVertex> medium_detail_vertices;
        std::vector<std::uint32_t> medium_detail_indices;
        std::vector<RuntimeFoliageVertex> low_detail_vertices;
        std::vector<std::uint32_t> low_detail_indices;
        std::vector<RuntimeFoliagePlantInstance> plants;
        RuntimeFoliageLodSettings lod_settings{};
        math::Mat4 clip_from_world = math::identity();
        math::Mat4 previous_clip_from_world = math::identity();
        math::Vec3 camera_position_world{};
        RuntimeFoliageMaterial material{};
    };
    std::optional<FoliageSubmission> foliage_submission;
    // Foliage has no authored world mesh resource. A private stable identity
    // keeps its camera-relative, CPU-deformed BLAS separate from cooked assets.
    world::ResourceId foliage_ray_mesh_resource{world::PersistentId::random()};
    world::PersistentId foliage_ray_entity{world::PersistentId::random()};
    std::unique_ptr<render::Buffer> foliage_ray_vertices;
    std::unique_ptr<render::Buffer> foliage_ray_indices;
    // Remains set for one refresh after foliage is removed, so the last
    // foliage depth is cleared from cascades before the cache becomes reusable.
    bool foliage_shadow_cache_active = false;
    PlanetaryAtmosphereGpuCache atmosphere_luts;
    PlanetaryTerrainGpuCache* planetary_terrain_cache = nullptr;
    std::optional<world::PlanetaryBodyDesc> planetary_body;
    std::optional<world::PlanetaryBodyPose> planetary_body_pose;
    std::optional<world::PlanetaryBodyDesc> previous_planetary_body;
    std::optional<world::PlanetaryBodyPose> previous_planetary_body_pose;
    std::optional<PlanetaryTerrainCameraFrame> previous_planetary_camera;
    std::vector<world::PlanetaryTerrainTileId> planetary_draw_tiles;
    PlanetaryTerrainMaterial planetary_material{};
    CookedMeshCatalog catalog;
    RuntimeSkinningCache skinning;
    detail::RuntimeMaterialLibrary materials;
    detail::RuntimeEnvironment environment;
    RuntimeVisibilityCuller visibility;
    RuntimeHiZPyramid hiz_pyramid;
    RuntimeHiZOcclusionCuller hiz_occlusion;
    RuntimeGpuMeshletTablePlan gpu_meshlet_plan;
    RuntimeGpuMeshletTable gpu_meshlet_table;
    RuntimeGpuClusterVisibility gpu_cluster_visibility;
    RuntimeGpuDrawBatcher gpu_draw_batches;
    RuntimeGpuDrawBatcher gpu_pbr_draw_batches;
    std::unique_ptr<render::Buffer> visibility_profile_readback;
    RuntimeGpuDrawBatcher gpu_cluster_default_draw_batches;
    RuntimeGpuDrawBatcher gpu_cluster_pbr_draw_batches;
    RuntimeGpuDrawBatcher gpu_motion_draw_batches, gpu_camera_depth_draw_batches;
    RuntimeGpuClusterInstanceRemap gpu_cluster_default_instances;
    RuntimeGpuClusterInstanceRemap gpu_cluster_pbr_instances;
    RuntimeGpuInstanceTable gpu_instances;
    RuntimeGpuInstanceTable gpu_cluster_instances;
    RuntimeGpuInstanceTable gpu_previous_instances;
    RuntimeRayTracingSceneExecutor ray_tracing_scene;
    RuntimeRayTracingExecutionCounters ray_tracing_counters{};
    std::array<RuntimeGpuInstanceTable, runtime_point_shadow_light_count> gpu_point_shadow_instances;
    std::unique_ptr<render::Buffer> point_shadow_caster_upload;
    std::unique_ptr<render::Buffer> point_shadow_caster_indices;
    detail::RuntimeGpuMaterialSceneResources gpu_material_scene;
    std::unique_ptr<render::Buffer> gpu_default_frame;
    std::unique_ptr<render::Buffer> gpu_pbr_frame;
    std::array<std::unique_ptr<render::Buffer>, runtime_shadow_cascade_count> gpu_shadow_frames;
    std::array<
        std::array<std::unique_ptr<render::Buffer>, runtime_point_shadow_face_count>,
        runtime_point_shadow_light_count
    > gpu_point_shadow_frames;
    std::unique_ptr<render::ShaderModule> gpu_pbr_vertex_shader;
    std::unique_ptr<render::ShaderModule> gpu_pbr_fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> gpu_pbr_pipeline;
    std::unique_ptr<render::GraphicsPipeline> gpu_pbr_depth_pipeline;
    std::unique_ptr<render::ShaderModule> vertex_shader;
    std::unique_ptr<render::ShaderModule> fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> pipeline;
    std::unique_ptr<render::ShaderModule> sky_vertex_shader;
    std::unique_ptr<render::ShaderModule> sky_fragment_shader;
    std::unique_ptr<render::ShaderModule> panorama_fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> panorama_pipeline;
    world::ResourceId previous_sky{};
    std::unique_ptr<render::GraphicsPipeline> sky_pipeline;
    std::unique_ptr<render::Buffer> sky_constants;
    std::unique_ptr<render::ShaderModule> star_vertex_shader;
    std::unique_ptr<render::ShaderModule> star_fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> star_pipeline;
    std::unique_ptr<render::Buffer> star_constants;
    std::unique_ptr<render::Buffer> star_instance_buffer;
    std::uint32_t star_catalog_count = 0U;
    std::unique_ptr<render::ShaderModule> planet_vertex_shader;
    std::unique_ptr<render::ShaderModule> planet_fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> planet_pipeline;
    std::unique_ptr<render::Buffer> planet_constants;
    std::unique_ptr<render::ShaderModule> motion_vertex_shader;
    std::unique_ptr<render::ShaderModule> motion_fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> motion_pipeline;
    std::unique_ptr<render::Buffer> gpu_motion_frame;
    std::unique_ptr<render::ShaderModule> taa_vertex_shader;
    std::unique_ptr<render::ShaderModule> taa_fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> taa_pipeline;
    std::unique_ptr<render::Sampler> taa_linear_sampler;
    std::unique_ptr<render::Sampler> taa_point_sampler;
    std::unique_ptr<render::Buffer> taa_constants;
    std::unique_ptr<render::ShaderModule> bloom_vertex_shader;
    std::unique_ptr<render::ShaderModule> bloom_extract_fragment_shader;
    std::unique_ptr<render::ShaderModule> bloom_blur_fragment_shader;
    std::unique_ptr<render::ShaderModule> bloom_composite_fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> bloom_extract_pipeline;
    std::unique_ptr<render::GraphicsPipeline> bloom_blur_pipeline;
    std::unique_ptr<render::GraphicsPipeline> bloom_composite_pipeline;
    std::unique_ptr<render::Sampler> bloom_sampler;
    std::array<std::unique_ptr<render::Buffer>, 4U> bloom_constants;
    std::unique_ptr<render::ShaderModule> tone_map_vertex_shader;
    std::unique_ptr<render::ShaderModule> tone_map_fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> tone_map_pipeline;
    std::unique_ptr<render::Sampler> tone_map_sampler;
    std::unique_ptr<render::Buffer> tone_map_constants;
    std::unique_ptr<render::ShaderModule> exposure_meter_shader;
    std::unique_ptr<render::GraphicsPipeline> exposure_meter_pipeline;
    std::unique_ptr<render::Buffer> exposure_meter_constants;
    std::array<std::unique_ptr<render::Texture>,2> exposure_history;
    std::optional<std::uint64_t> exposure_tick;
    std::size_t exposure_write_index = 0;
    bool adapt_exposure = false;
    std::unique_ptr<render::ShaderModule> gpu_shadow_vertex_shader;
    std::unique_ptr<render::GraphicsPipeline> gpu_shadow_pipeline;
    std::unique_ptr<render::ShaderModule> shadow_tile_clear_shader;
    std::unique_ptr<render::GraphicsPipeline> shadow_tile_clear_pipeline;
    std::unique_ptr<render::ShaderModule> masked_shadow_vertex_shader;
    std::unique_ptr<render::ShaderModule> masked_shadow_fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> masked_shadow_pipeline;
    std::unique_ptr<render::Buffer> cascade_caster_indices;
    std::unique_ptr<render::Buffer> cascade_caster_upload;
    std::array<std::unique_ptr<render::Texture>, runtime_shadow_cascade_count> shadow_maps;
    detail::PointShadowSnapshot point_history{};
    detail::PointShadowSnapshot point_pending{};
    detail::DirectionalShadowSnapshot directional_shadow_snapshot;
    detail::DirectionalShadowSnapshot next_directional_shadow_snapshot;
    std::vector<std::uint32_t> directional_shadow_caster_indices;
    std::array<
        std::array<std::unique_ptr<render::Texture>, runtime_point_shadow_face_count>,
        runtime_point_shadow_light_count
    > point_shadow_maps;
    std::unique_ptr<render::Sampler> shadow_sampler;
    std::unique_ptr<render::Texture> scene_color;
    std::array<std::unique_ptr<render::Texture>, 2U> temporal_color_history;
    // Set while a temporal upscaler owns the temporal resolve. The TAA color
    // history is then released, and recreated before the next frame that needs it.
    bool temporal_color_history_released = false;
    std::array<std::unique_ptr<render::Texture>, 2U> depth_history;
    std::unique_ptr<render::Texture> motion_vectors;
    std::unique_ptr<render::Texture> bloom_extract;
    std::unique_ptr<render::Texture> bloom_blur;
    std::unique_ptr<render::Texture> bloom_composite;
    std::unique_ptr<render::Texture> presentation_hdr;
    std::unique_ptr<render::Upscaler> upscaler;
    render::DynamicResolutionController dynamic_resolution;
    std::unordered_map<world::ResourceId, MeshGpu, world::ResourceIdHash> meshes;
    DirectSceneConstants direct_scene_constants;
    std::unordered_map<world::PersistentId, math::Mat4, world::PersistentIdHash> previous_models;
    std::uint32_t depth_width = 0;
    std::uint32_t depth_height = 0;
    std::uint32_t bloom_width = 0;
    std::uint32_t bloom_height = 0;
    RuntimeTemporalHistory temporal_history;
    std::optional<world::Camera> previous_camera_lens;
    math::Mat4 previous_camera_relative_view_projection{};
    detail::RuntimeHiZHistory hiz_history;
    std::optional<world::PersistentId> previous_local_viewer;
    RuntimePostProcessPlan post_process_plan = default_runtime_post_process_plan();
    RuntimeRenderResourceBudgets resource_budgets{};
    std::uint64_t gpu_material_texture_generation = 0U;
    std::size_t history_write_index = 0U;
    float exposure = 1.0F;
    float bloom_threshold = runtime_default_bloom_threshold;
    float bloom_soft_knee = runtime_default_bloom_soft_knee;
    float bloom_strength = runtime_default_bloom_strength;
    float vignette_intensity = runtime_default_vignette_intensity;
    RuntimeColorGradeSettings color_grade = default_runtime_color_grade();
    RuntimeVisualQualitySettings visual_quality =
        runtime_visual_quality_settings(RenderQualityTier::medium);
    RuntimeCloudWeatherSettings cloud_weather{};
    RuntimeWeatherTransition weather_transition{
        .from = runtime_weather_state_from_cloud_settings(RuntimeCloudWeatherSettings{}),
        .to = runtime_weather_state_from_cloud_settings(RuntimeCloudWeatherSettings{}),
        .start_ticks = 0U,
        .duration_ticks = 0U,
        .enabled = false,
    };
    RuntimeVolumetricCloudPass volumetric_clouds{};
    RuntimeWeatherWindIntegrator weather_wind{};
    RuntimeWeatherState previous_weather_state{};
    bool previous_weather_state_valid = false;
    bool weather_authored = false;
    RuntimeWeatherSimSettings weather_sim_settings{};
    RuntimeWeatherSimState cached_weather_sim{};
    double cached_weather_sim_unix = 0.0;
    bool cached_weather_sim_valid = false;
    RuntimeWeatherSource last_weather_source = RuntimeWeatherSource::simulation;
    bool volumetric_clouds_active_last_frame = false;
    bool volumetric_clouds_composited_last_frame = false;
    RuntimeWeatherPlanetFrame weather_planet{};
    float background_blur_pixels = 0.0F;
    float uploaded_blur_pixels = 0.0F;
    bool initialized = false;
    struct PendingSceneFrame {
        render::SubmissionId submission = render::invalid_submission;
        bool complete_ray_scene = false;
        bool swap_cascades = false;
        std::array<bool, runtime_point_shadow_light_count> swap_point_slots{};
        double gpu_start = 0.0;
    };
    std::array<PendingSceneFrame, render::max_frames_in_flight> pending_frames{};
    std::uint64_t scene_frame_index = 0U;
    double last_completed_gpu_seconds = 0.0;
    double last_frame_seconds = 0.0;
    std::chrono::steady_clock::time_point last_frame_time{};
};

[[nodiscard]] ToneMapConstants make_tone_map_constants(
    const float exposure,
    const float vignette_intensity,
    const float background_blur_pixels,
    const RuntimeColorGradeSettings& grade
) noexcept {
    return ToneMapConstants{
        .exposure = exposure,
        .vignette_intensity = vignette_intensity,
        .background_blur_pixels = background_blur_pixels,
        .contrast = grade.contrast,
        .saturation = grade.saturation,
        .temperature = grade.temperature,
        .tint = grade.tint,
        .lift = {grade.lift.x, grade.lift.y, grade.lift.z, 0.0F},
        .gamma = {grade.gamma.x, grade.gamma.y, grade.gamma.z, 0.0F},
        .gain = {grade.gain.x, grade.gain.y, grade.gain.z, 0.0F},
    };
}

RuntimeSceneRenderer::RuntimeSceneRenderer() : state_{std::make_unique<State>()} {}
RuntimeSceneRenderer::~RuntimeSceneRenderer() {
    if (state_ != nullptr && state_->device != nullptr) {
        (void)state_->device->wait_idle();
    }
}
RuntimeSceneRenderer::RuntimeSceneRenderer(RuntimeSceneRenderer&&) noexcept = default;
RuntimeSceneRenderer& RuntimeSceneRenderer::operator=(RuntimeSceneRenderer&&) noexcept = default;

bool RuntimeSceneRenderer::initialize(
    render::Device& device,
    const render::TextureFormat color_format,
    const std::filesystem::path& content_root,
    std::string* const diagnostics
) {
    frame_profile_ = {};
    if (state_ == nullptr) {
        set_diagnostics(diagnostics, "Runtime scene renderer state is unavailable.");
        return false;
    }
    state_->builtin_shader_root=content_root/"runtime-shaders";
    std::error_code shader_path_error;
    if(!std::filesystem::is_directory(state_->builtin_shader_root,shader_path_error)) state_->builtin_shader_root.clear();
    detail::packaged_shader_root=state_->builtin_shader_root;
    state_->device = &device;
    state_->planetary_terrain_renderer.reset();
    state_->planetary_terrain_cache = nullptr;
    state_->planetary_body.reset();
    state_->planetary_body_pose.reset();
    state_->previous_planetary_body.reset();
    state_->previous_planetary_body_pose.reset();
    state_->previous_planetary_camera.reset();
    state_->planetary_draw_tiles.clear();
    state_->uploaded_blur_pixels = 0.0F;
    state_->point_history = {};
    state_->point_pending = {};
    state_->directional_shadow_snapshot = {};
    state_->next_directional_shadow_snapshot = {};
    state_->directional_shadow_caster_indices.clear();
    state_->point_shadow_caster_upload.reset();
    state_->point_shadow_caster_indices.reset();
    if (!state_->catalog.load(content_root)) {
        set_diagnostics(diagnostics, state_->catalog.diagnostics());
        return false;
    }
    if (!state_->skinning.reset(content_root, diagnostics)) return false;
    auto gpu_meshlet_build = build_runtime_visibility_meshlet_table_plan(state_->catalog.records());
    if (!gpu_meshlet_build) {
        set_diagnostics(diagnostics, gpu_meshlet_build.diagnostics);
        return false;
    }
    state_->gpu_meshlet_plan = std::move(gpu_meshlet_build.plan);
    state_->catalog.release_static_upload_payloads(state_->skinning.rig_meshes());
    if (!state_->materials.initialize(
            device,
            render::TextureFormat::rgba16_float,
            mesh_layouts,
            content_root,
            diagnostics
        )) {
        return false;
    }
    auto gpu_material_build = build_runtime_gpu_material_table_plan(
        RuntimeGpuMaterialTableBuildInput{
            .materials = state_->materials.catalog().records(),
            .validate_texture_references = false,
        }
    );
    if (!gpu_material_build) {
        set_diagnostics(diagnostics, gpu_material_build.diagnostics);
        return false;
    }
    if (!state_->gpu_material_scene.initialize(
            device,
            std::move(gpu_material_build.plan),
            state_->materials,
            diagnostics
        )) {
        return false;
    }
    if (!state_->environment.initialize(device, content_root, diagnostics)) {
        return false;
    }
    if (!state_->visibility.initialize(device, diagnostics) ||
        !state_->hiz_pyramid.initialize(device, diagnostics) ||
        !state_->hiz_occlusion.initialize(device, diagnostics) ||
        !state_->gpu_meshlet_table.initialize(device, diagnostics) ||
        !state_->gpu_cluster_visibility.initialize(device, diagnostics) ||
        !state_->gpu_draw_batches.initialize(device, diagnostics) ||
        !state_->gpu_pbr_draw_batches.initialize(device, diagnostics) ||
        !state_->gpu_cluster_default_draw_batches.initialize(device, diagnostics) ||
        !state_->gpu_cluster_pbr_draw_batches.initialize(device, diagnostics) ||
        !state_->gpu_motion_draw_batches.initialize(device, diagnostics) ||
        !state_->gpu_camera_depth_draw_batches.initialize(device, diagnostics) ||
        !state_->gpu_cluster_default_instances.initialize(device, diagnostics) ||
        !state_->gpu_cluster_pbr_instances.initialize(device, diagnostics) ||
        !state_->gpu_instances.initialize(device, diagnostics) ||
        !state_->gpu_cluster_instances.initialize(device, diagnostics) ||
        !state_->gpu_previous_instances.initialize(device, diagnostics)) {
        return false;
    }
    for (auto& table : state_->gpu_point_shadow_instances) {
        if (!table.initialize(device, diagnostics)) return false;
    }
    auto meshlet_commands = device.create_command_list();
    if (!meshlet_commands || !state_->gpu_meshlet_table.upload(
            *meshlet_commands, state_->gpu_meshlet_plan, diagnostics
        )) {
        set_diagnostics(diagnostics, "VICE Runtime could not upload immutable GPU meshlet metadata.");
        return false;
    }
    const auto meshlet_submission = device.submit(std::move(meshlet_commands));
    if (meshlet_submission == render::invalid_submission ||
        !device.wait_for_submission(meshlet_submission)) {
        set_diagnostics(diagnostics, "VICE Runtime GPU meshlet metadata submission failed.");
        return false;
    }
    state_->gpu_default_frame = create_gpu_default_frame_buffer(device);
    if (!state_->gpu_default_frame) {
        set_diagnostics(diagnostics, "VICE Runtime could not create GPU default frame constants.");
        return false;
    }
    for (auto& frame : state_->gpu_shadow_frames) {
        frame = create_gpu_shadow_frame_buffer(device);
        if (!frame) {
            set_diagnostics(diagnostics, "VICE Runtime could not create GPU directional shadow frame constants.");
            return false;
        }
    }
    for (auto& light_frames : state_->gpu_point_shadow_frames) {
        for (auto& frame : light_frames) {
            frame = create_gpu_shadow_frame_buffer(device);
            if (!frame) {
                set_diagnostics(diagnostics, "VICE Runtime could not create GPU point-shadow frame constants.");
                return false;
            }
        }
    }

    const bool metal = device.backend() == render::Backend::metal;
    render::ShaderModuleDesc vertex_desc;
    vertex_desc.stage = render::ShaderStage::vertex;
    vertex_desc.language = metal ? render::ShaderSourceLanguage::metal : render::ShaderSourceLanguage::hlsl;
    vertex_desc.source = metal ? detail::fallback_metal_source : detail::fallback_hlsl_source;
    vertex_desc.resources = vertex_resources;
    vertex_desc.entry_point = "vice_runtime_mesh_vs";
    vertex_desc.debug_name = "VICE Runtime mesh vertex fallback";

    render::ShaderModuleDesc fragment_desc;
    fragment_desc.stage = render::ShaderStage::fragment;
    fragment_desc.language = vertex_desc.language;
    fragment_desc.source = vertex_desc.source;
    fragment_desc.entry_point = "vice_runtime_mesh_fs";
    fragment_desc.resources = detail::fallback_environment_fragment_resources;
    fragment_desc.debug_name = "VICE Runtime mesh fragment fallback";
    state_->vertex_shader = device.create_shader_module(vertex_desc);
    state_->fragment_shader = device.create_shader_module(fragment_desc);
    if (!state_->vertex_shader || !state_->fragment_shader) {
        set_diagnostics(diagnostics, "VICE Runtime could not create fallback scene shaders.");
        return false;
    }

    render::GraphicsPipelineDesc pipeline_desc;
    pipeline_desc.vertex_shader = state_->vertex_shader.get();
    pipeline_desc.fragment_shader = state_->fragment_shader.get();
    pipeline_desc.color_format = render::TextureFormat::rgba16_float;
    pipeline_desc.write_alpha = false;
    pipeline_desc.cull_mode = render::CullMode::none;
    pipeline_desc.depth.format = render::TextureFormat::depth32_float;
    pipeline_desc.depth.test_enabled = true;
    pipeline_desc.depth.write_enabled = true;
    pipeline_desc.depth.compare = render::CompareOp::less_equal;
    pipeline_desc.vertex_buffers = mesh_layouts;
    pipeline_desc.debug_name = "VICE Runtime mesh fallback pipeline";
    state_->pipeline = device.create_graphics_pipeline(pipeline_desc);
    if (!state_->pipeline) {
        set_diagnostics(diagnostics, "VICE Runtime could not create the fallback scene graphics pipeline.");
        return false;
    }

    const auto material_records = state_->materials.catalog().records();
    const auto gpu_pbr_material = std::find_if(
        material_records.begin(),
        material_records.end(),
        [](const CookedRenderMaterialRecord& record) {
            return render::render_material_uses_gpu_scene_pbr(record.asset.version);
        }
    );
    if (gpu_pbr_material != material_records.end()) {
        const auto vertex_manifest = (
            gpu_pbr_material->path.parent_path() /
            gpu_pbr_material->asset.vertex_shader_manifest
        ).lexically_normal();
        const auto fragment_manifest = (
            gpu_pbr_material->path.parent_path() /
            gpu_pbr_material->asset.fragment_shader_manifest
        ).lexically_normal();
        auto gpu_pbr_vertex = render::load_cooked_shader(device, vertex_manifest);
        auto gpu_pbr_fragment = render::load_cooked_shader(device, fragment_manifest);
        if (!gpu_pbr_vertex || !gpu_pbr_fragment ||
            gpu_pbr_vertex.module->stage() != render::ShaderStage::vertex ||
            gpu_pbr_fragment.module->stage() != render::ShaderStage::fragment) {
            set_diagnostics(
                diagnostics,
                "VICE Runtime could not load the standard GPU PBR shader pair."
            );
            return false;
        }
        state_->gpu_pbr_vertex_shader = std::move(gpu_pbr_vertex.module);
        state_->gpu_pbr_fragment_shader = std::move(gpu_pbr_fragment.module);

        render::GraphicsPipelineDesc gpu_pbr_pipeline_desc;
        gpu_pbr_pipeline_desc.vertex_shader = state_->gpu_pbr_vertex_shader.get();
        gpu_pbr_pipeline_desc.fragment_shader = state_->gpu_pbr_fragment_shader.get();
        gpu_pbr_pipeline_desc.color_format = render::TextureFormat::rgba16_float;
        gpu_pbr_pipeline_desc.write_alpha = false;
        gpu_pbr_pipeline_desc.cull_mode = render::CullMode::none;
        gpu_pbr_pipeline_desc.depth.format = render::TextureFormat::depth32_float;
        gpu_pbr_pipeline_desc.depth.test_enabled = true;
        gpu_pbr_pipeline_desc.depth.write_enabled = true;
        gpu_pbr_pipeline_desc.depth.compare = render::CompareOp::less_equal;
        gpu_pbr_pipeline_desc.vertex_buffers = mesh_layouts;
        gpu_pbr_pipeline_desc.debug_name = "VICE Runtime indexed GPU PBR pipeline";
        state_->gpu_pbr_pipeline = device.create_graphics_pipeline(gpu_pbr_pipeline_desc);
        gpu_pbr_pipeline_desc.fragment_shader = nullptr;
        gpu_pbr_pipeline_desc.color_format = render::TextureFormat::undefined;
        gpu_pbr_pipeline_desc.debug_name = "VICE Runtime GPU PBR camera depth pipeline";
        state_->gpu_pbr_depth_pipeline = device.create_graphics_pipeline(gpu_pbr_pipeline_desc);
        state_->gpu_pbr_frame = create_gpu_pbr_frame_buffer(device);
        if (!state_->gpu_pbr_pipeline || !state_->gpu_pbr_depth_pipeline || !state_->gpu_pbr_frame) {
            set_diagnostics(diagnostics, "VICE Runtime could not create indexed GPU PBR resources.");
            return false;
        }
    }

    render::ShaderModuleDesc sky_vertex_desc;
    sky_vertex_desc.stage = render::ShaderStage::vertex;
    sky_vertex_desc.language = vertex_desc.language;
    sky_vertex_desc.source = metal ? detail::sky_metal_source : detail::sky_hlsl_source;
    sky_vertex_desc.entry_point = "vice_runtime_sky_vs";
    sky_vertex_desc.debug_name = "VICE Runtime sky vertex";

    render::ShaderModuleDesc sky_fragment_desc;
    sky_fragment_desc.stage = render::ShaderStage::fragment;
    sky_fragment_desc.language = vertex_desc.language;
    sky_fragment_desc.source = sky_vertex_desc.source;
    sky_fragment_desc.resources = detail::sky_fragment_resources;
    sky_fragment_desc.entry_point = "vice_runtime_sky_fs";
    sky_fragment_desc.debug_name = "VICE Runtime sky fragment";
    state_->sky_vertex_shader = device.create_shader_module(sky_vertex_desc);
    state_->sky_fragment_shader = device.create_shader_module(sky_fragment_desc);
    if (!state_->sky_vertex_shader || !state_->sky_fragment_shader) {
        set_diagnostics(diagnostics, "VICE Runtime could not create sky/atmosphere shaders.");
        return false;
    }

    render::GraphicsPipelineDesc sky_pipeline_desc;
    sky_pipeline_desc.vertex_shader = state_->sky_vertex_shader.get();
    sky_pipeline_desc.fragment_shader = state_->sky_fragment_shader.get();
    sky_pipeline_desc.color_format = render::TextureFormat::rgba16_float;
    sky_pipeline_desc.write_alpha = false;
    sky_pipeline_desc.cull_mode = render::CullMode::none;
    sky_pipeline_desc.debug_name = "VICE Runtime sky/atmosphere pipeline";
    state_->sky_pipeline = device.create_graphics_pipeline(sky_pipeline_desc);
    if (state_->environment.binding().authored) {
        sky_fragment_desc.resources = detail::sky_background_fragment_resources;
        sky_fragment_desc.entry_point = "vice_runtime_panorama_fs";
        sky_fragment_desc.debug_name = "VICE Runtime panorama fragment";
        state_->panorama_fragment_shader = device.create_shader_module(sky_fragment_desc);
        if (!state_->panorama_fragment_shader) {
            set_diagnostics(diagnostics, "VICE Runtime could not create a panorama shader.");
            return false;
        }
        sky_pipeline_desc.fragment_shader = state_->panorama_fragment_shader.get();
        sky_pipeline_desc.debug_name = "VICE Runtime panorama pipeline";
        state_->panorama_pipeline = device.create_graphics_pipeline(sky_pipeline_desc);
        if (!state_->panorama_pipeline) {
            set_diagnostics(diagnostics, "VICE Runtime could not create a panorama pipeline.");
            return false;
        }
    }
    state_->sky_constants = create_sky_constant_buffer(device);
    if (!state_->sky_pipeline || !state_->sky_constants ||
        !state_->volumetric_clouds.initialize(device, diagnostics)) {
        set_diagnostics(diagnostics, "VICE Runtime could not create sky/atmosphere or volumetric cloud resources.");
        return false;
    }

    {
        render::ShaderModuleDesc star_vertex_desc;
        star_vertex_desc.stage = render::ShaderStage::vertex;
        star_vertex_desc.language = vertex_desc.language;
        star_vertex_desc.source = metal ? detail::star_field_metal_source : detail::star_field_hlsl_source;
        star_vertex_desc.resources = detail::star_field_vertex_resources;
        star_vertex_desc.entry_point = "vice_runtime_stars_vs";
        star_vertex_desc.debug_name = "VICE Runtime star field vertex";

        render::ShaderModuleDesc star_fragment_desc;
        star_fragment_desc.stage = render::ShaderStage::fragment;
        star_fragment_desc.language = vertex_desc.language;
        star_fragment_desc.source = star_vertex_desc.source;
        star_fragment_desc.resources = detail::star_field_fragment_resources;
        star_fragment_desc.entry_point = "vice_runtime_stars_fs";
        star_fragment_desc.debug_name = "VICE Runtime star field fragment";

        state_->star_vertex_shader = device.create_shader_module(star_vertex_desc);
        state_->star_fragment_shader = device.create_shader_module(star_fragment_desc);
        if (!state_->star_vertex_shader || !state_->star_fragment_shader) {
            set_diagnostics(diagnostics, "VICE Runtime could not create star field shaders.");
            return false;
        }

        render::GraphicsPipelineDesc star_pipeline_desc;
        star_pipeline_desc.vertex_shader = state_->star_vertex_shader.get();
        star_pipeline_desc.fragment_shader = state_->star_fragment_shader.get();
        star_pipeline_desc.color_format = render::TextureFormat::rgba16_float;
        star_pipeline_desc.blend = render::BlendMode::additive;
        star_pipeline_desc.write_alpha = false;
        star_pipeline_desc.cull_mode = render::CullMode::none;
        star_pipeline_desc.debug_name = "VICE Runtime star field pipeline";
        state_->star_pipeline = device.create_graphics_pipeline(star_pipeline_desc);
        state_->star_constants = create_star_field_constant_buffer(device);

        std::vector<GpuStarInstance> star_instances;
        build_gpu_star_instances(star_instances);
        state_->star_catalog_count = static_cast<std::uint32_t>(star_instances.size());
        const std::uint64_t star_bytes =
            static_cast<std::uint64_t>(star_instances.size()) * sizeof(GpuStarInstance);
        const std::uint64_t alloc_bytes =
            std::max<std::uint64_t>(star_bytes, sizeof(GpuStarInstance));
        state_->star_instance_buffer = device.create_buffer(render::BufferDesc{
            .size = alloc_bytes,
            .usage = render::BufferUsage::storage | render::BufferUsage::copy_destination,
            .memory = render::MemoryLocation::gpu_only,
            .debug_name = "VICE Runtime bright star catalog buffer",
        });
        auto star_staging = device.create_buffer(render::BufferDesc{
            .size = alloc_bytes,
            .usage = render::BufferUsage::copy_source,
            .memory = render::MemoryLocation::cpu_to_gpu,
            .debug_name = "VICE Runtime bright star catalog staging",
        });
        if (!state_->star_pipeline || !state_->star_constants ||
            !state_->star_instance_buffer || !star_staging ||
            (!star_instances.empty() &&
             !star_staging->write(0U, std::as_bytes(std::span{star_instances})))) {
            set_diagnostics(diagnostics, "VICE Runtime could not create star field GPU resources.");
            return false;
        }
        if (!star_instances.empty()) {
            auto upload_cmds = device.create_command_list();
            if (!upload_cmds ||
                !upload_cmds->copy_buffer(*star_staging, 0U, *state_->star_instance_buffer, 0U, star_bytes)) {
                set_diagnostics(diagnostics, "VICE Runtime could not upload star field catalog buffer.");
                return false;
            }
            const render::SubmissionId upload_sub = device.submit(std::move(upload_cmds));
            if (upload_sub == render::invalid_submission || !device.wait_for_submission(upload_sub)) {
                set_diagnostics(diagnostics, "VICE Runtime could not complete star field catalog upload.");
                return false;
            }
        }
    }

    {
        render::ShaderModuleDesc planet_vertex_desc;
        planet_vertex_desc.stage = render::ShaderStage::vertex;
        planet_vertex_desc.language = vertex_desc.language;
        planet_vertex_desc.source = metal ? detail::planet_field_metal_source : detail::planet_field_hlsl_source;
        planet_vertex_desc.resources = detail::planet_field_vertex_resources;
        planet_vertex_desc.entry_point = "vice_runtime_planets_vs";
        planet_vertex_desc.debug_name = "VICE Runtime planet field vertex";

        render::ShaderModuleDesc planet_fragment_desc;
        planet_fragment_desc.stage = render::ShaderStage::fragment;
        planet_fragment_desc.language = vertex_desc.language;
        planet_fragment_desc.source = planet_vertex_desc.source;
        planet_fragment_desc.resources = detail::planet_field_fragment_resources;
        planet_fragment_desc.entry_point = "vice_runtime_planets_fs";
        planet_fragment_desc.debug_name = "VICE Runtime planet field fragment";

        state_->planet_vertex_shader = device.create_shader_module(planet_vertex_desc);
        state_->planet_fragment_shader = device.create_shader_module(planet_fragment_desc);
        if (!state_->planet_vertex_shader || !state_->planet_fragment_shader) {
            set_diagnostics(diagnostics, "VICE Runtime could not create planet field shaders.");
            return false;
        }

        render::GraphicsPipelineDesc planet_pipeline_desc;
        planet_pipeline_desc.vertex_shader = state_->planet_vertex_shader.get();
        planet_pipeline_desc.fragment_shader = state_->planet_fragment_shader.get();
        planet_pipeline_desc.color_format = render::TextureFormat::rgba16_float;
        planet_pipeline_desc.blend = render::BlendMode::additive;
        planet_pipeline_desc.write_alpha = false;
        planet_pipeline_desc.cull_mode = render::CullMode::none;
        planet_pipeline_desc.debug_name = "VICE Runtime planet field pipeline";
        state_->planet_pipeline = device.create_graphics_pipeline(planet_pipeline_desc);
        state_->planet_constants = create_planet_field_constant_buffer(device);
        if (!state_->planet_pipeline || !state_->planet_constants) {
            set_diagnostics(diagnostics, "VICE Runtime could not create planet field GPU resources.");
            return false;
        }
    }

    render::ShaderModuleDesc motion_vertex_desc;
    motion_vertex_desc.stage = render::ShaderStage::vertex;
    motion_vertex_desc.language = vertex_desc.language;
    motion_vertex_desc.source = metal ? motion_metal_source : motion_hlsl_source;
    motion_vertex_desc.resources = motion_vertex_resources;
    motion_vertex_desc.entry_point = "vice_runtime_motion_vs";
    motion_vertex_desc.debug_name = "VICE Runtime motion-vector vertex";

    render::ShaderModuleDesc motion_fragment_desc;
    motion_fragment_desc.stage = render::ShaderStage::fragment;
    motion_fragment_desc.language = vertex_desc.language;
    motion_fragment_desc.source = motion_vertex_desc.source;
    motion_fragment_desc.entry_point = "vice_runtime_motion_fs";
    motion_fragment_desc.debug_name = "VICE Runtime motion-vector fragment";

    state_->motion_vertex_shader = device.create_shader_module(motion_vertex_desc);
    state_->motion_fragment_shader = device.create_shader_module(motion_fragment_desc);
    if (!state_->motion_vertex_shader || !state_->motion_fragment_shader) {
        set_diagnostics(diagnostics, "VICE Runtime could not create motion-vector shaders.");
        return false;
    }

    render::GraphicsPipelineDesc motion_pipeline_desc;
    motion_pipeline_desc.vertex_shader = state_->motion_vertex_shader.get();
    motion_pipeline_desc.fragment_shader = state_->motion_fragment_shader.get();
    motion_pipeline_desc.color_format = render::TextureFormat::rgba16_float;
    motion_pipeline_desc.cull_mode = render::CullMode::none;
    motion_pipeline_desc.depth.format = render::TextureFormat::depth32_float;
    motion_pipeline_desc.depth.test_enabled = true;
    motion_pipeline_desc.depth.write_enabled = false;
    motion_pipeline_desc.depth.compare = render::CompareOp::less_equal;
    static constexpr std::array previous_position_attributes{render::VertexAttributeDesc{.semantic="POSITION", .semantic_index=1, .shader_location=4, .format=render::VertexFormat::float32x3, .offset=0}};
    const std::array motion_layouts{mesh_layouts[0], render::VertexBufferLayoutDesc{.stride=sizeof(render::MeshVertex), .step_mode=render::VertexStepMode::per_vertex, .step_rate=1, .attributes=previous_position_attributes}};
    motion_pipeline_desc.vertex_buffers = motion_layouts;
    motion_pipeline_desc.debug_name = "VICE Runtime motion-vector pipeline";
    state_->motion_pipeline = device.create_graphics_pipeline(motion_pipeline_desc);
    state_->gpu_motion_frame = create_motion_constant_buffer(device);
    if (!state_->motion_pipeline || !state_->gpu_motion_frame) {
        set_diagnostics(diagnostics, "VICE Runtime could not create the motion-vector pipeline/resources.");
        return false;
    }

    render::ShaderModuleDesc taa_vertex_desc;
    taa_vertex_desc.stage = render::ShaderStage::vertex;
    taa_vertex_desc.language = vertex_desc.language;
    taa_vertex_desc.source = metal ? detail::taa_metal_source : detail::taa_hlsl_source;
    taa_vertex_desc.entry_point = "vice_runtime_taa_vs";
    taa_vertex_desc.debug_name = "VICE Runtime TAA vertex";

    render::ShaderModuleDesc taa_fragment_desc;
    taa_fragment_desc.stage = render::ShaderStage::fragment;
    taa_fragment_desc.language = vertex_desc.language;
    taa_fragment_desc.source = taa_vertex_desc.source;
    taa_fragment_desc.resources = detail::taa_fragment_resources;
    taa_fragment_desc.entry_point = "vice_runtime_taa_fs";
    taa_fragment_desc.debug_name = "VICE Runtime TAA fragment";

    state_->taa_vertex_shader = device.create_shader_module(taa_vertex_desc);
    state_->taa_fragment_shader = device.create_shader_module(taa_fragment_desc);
    if (!state_->taa_vertex_shader || !state_->taa_fragment_shader) {
        set_diagnostics(diagnostics, "VICE Runtime could not create TAA shaders.");
        return false;
    }

    render::GraphicsPipelineDesc taa_pipeline_desc;
    taa_pipeline_desc.vertex_shader = state_->taa_vertex_shader.get();
    taa_pipeline_desc.fragment_shader = state_->taa_fragment_shader.get();
    taa_pipeline_desc.color_format = render::TextureFormat::rgba16_float;
    taa_pipeline_desc.cull_mode = render::CullMode::none;
    taa_pipeline_desc.debug_name = "VICE Runtime TAA pipeline";
    state_->taa_pipeline = device.create_graphics_pipeline(taa_pipeline_desc);
    if (!state_->taa_pipeline) {
        set_diagnostics(diagnostics, "VICE Runtime could not create the TAA pipeline.");
        return false;
    }

    render::SamplerDesc taa_linear_sampler_desc;
    taa_linear_sampler_desc.min_filter = render::Filter::linear;
    taa_linear_sampler_desc.mag_filter = render::Filter::linear;
    taa_linear_sampler_desc.mip_filter = render::Filter::linear;
    taa_linear_sampler_desc.address_u = render::AddressMode::clamp_to_edge;
    taa_linear_sampler_desc.address_v = render::AddressMode::clamp_to_edge;
    taa_linear_sampler_desc.address_w = render::AddressMode::clamp_to_edge;
    taa_linear_sampler_desc.debug_name = "VICE Runtime TAA linear sampler";
    state_->taa_linear_sampler = device.create_sampler(taa_linear_sampler_desc);

    render::SamplerDesc taa_point_sampler_desc = taa_linear_sampler_desc;
    taa_point_sampler_desc.min_filter = render::Filter::nearest;
    taa_point_sampler_desc.mag_filter = render::Filter::nearest;
    taa_point_sampler_desc.mip_filter = render::Filter::nearest;
    taa_point_sampler_desc.debug_name = "VICE Runtime TAA point sampler";
    state_->taa_point_sampler = device.create_sampler(taa_point_sampler_desc);
    state_->taa_constants = create_taa_constant_buffer(device);
    if (!state_->taa_linear_sampler || !state_->taa_point_sampler || !state_->taa_constants) {
        set_diagnostics(diagnostics, "VICE Runtime could not create TAA resources.");
        return false;
    }

    render::ShaderModuleDesc bloom_vertex_desc;
    bloom_vertex_desc.stage = render::ShaderStage::vertex;
    bloom_vertex_desc.language = vertex_desc.language;
    bloom_vertex_desc.source = metal ? detail::bloom_metal_source : detail::bloom_hlsl_source;
    bloom_vertex_desc.entry_point = "vice_runtime_bloom_vs";
    bloom_vertex_desc.debug_name = "VICE Runtime bloom vertex";

    render::ShaderModuleDesc bloom_extract_fragment_desc;
    bloom_extract_fragment_desc.stage = render::ShaderStage::fragment;
    bloom_extract_fragment_desc.language = vertex_desc.language;
    bloom_extract_fragment_desc.source = bloom_vertex_desc.source;
    bloom_extract_fragment_desc.resources = detail::bloom_extract_fragment_resources;
    bloom_extract_fragment_desc.entry_point = "vice_runtime_bloom_extract_fs";
    bloom_extract_fragment_desc.debug_name = "VICE Runtime bloom extract fragment";

    render::ShaderModuleDesc bloom_blur_fragment_desc = bloom_extract_fragment_desc;
    bloom_blur_fragment_desc.resources = detail::bloom_single_fragment_resources;
    bloom_blur_fragment_desc.entry_point = "vice_runtime_bloom_blur_fs";
    bloom_blur_fragment_desc.debug_name = "VICE Runtime bloom blur fragment";

    render::ShaderModuleDesc bloom_composite_fragment_desc = bloom_extract_fragment_desc;
    bloom_composite_fragment_desc.resources = detail::bloom_composite_fragment_resources;
    bloom_composite_fragment_desc.entry_point = "vice_runtime_bloom_composite_fs";
    bloom_composite_fragment_desc.debug_name = "VICE Runtime bloom composite fragment";

    state_->bloom_vertex_shader = device.create_shader_module(bloom_vertex_desc);
    state_->bloom_extract_fragment_shader = device.create_shader_module(bloom_extract_fragment_desc);
    state_->bloom_blur_fragment_shader = device.create_shader_module(bloom_blur_fragment_desc);
    state_->bloom_composite_fragment_shader = device.create_shader_module(bloom_composite_fragment_desc);
    if (!state_->bloom_vertex_shader || !state_->bloom_extract_fragment_shader ||
        !state_->bloom_blur_fragment_shader || !state_->bloom_composite_fragment_shader) {
        set_diagnostics(diagnostics, "VICE Runtime could not create bloom shaders.");
        return false;
    }

    render::GraphicsPipelineDesc bloom_pipeline_desc;
    bloom_pipeline_desc.vertex_shader = state_->bloom_vertex_shader.get();
    bloom_pipeline_desc.fragment_shader = state_->bloom_extract_fragment_shader.get();
    bloom_pipeline_desc.color_format = render::TextureFormat::rgba16_float;
    bloom_pipeline_desc.cull_mode = render::CullMode::none;
    bloom_pipeline_desc.debug_name = "VICE Runtime bloom extract pipeline";
    state_->bloom_extract_pipeline = device.create_graphics_pipeline(bloom_pipeline_desc);

    bloom_pipeline_desc.fragment_shader = state_->bloom_blur_fragment_shader.get();
    bloom_pipeline_desc.debug_name = "VICE Runtime bloom blur pipeline";
    state_->bloom_blur_pipeline = device.create_graphics_pipeline(bloom_pipeline_desc);

    bloom_pipeline_desc.fragment_shader = state_->bloom_composite_fragment_shader.get();
    bloom_pipeline_desc.debug_name = "VICE Runtime bloom composite pipeline";
    state_->bloom_composite_pipeline = device.create_graphics_pipeline(bloom_pipeline_desc);
    if (!state_->bloom_extract_pipeline || !state_->bloom_blur_pipeline ||
        !state_->bloom_composite_pipeline) {
        set_diagnostics(diagnostics, "VICE Runtime could not create bloom pipelines.");
        return false;
    }

    render::SamplerDesc bloom_sampler_desc;
    bloom_sampler_desc.min_filter = render::Filter::linear;
    bloom_sampler_desc.mag_filter = render::Filter::linear;
    bloom_sampler_desc.mip_filter = render::Filter::linear;
    bloom_sampler_desc.address_u = render::AddressMode::clamp_to_edge;
    bloom_sampler_desc.address_v = render::AddressMode::clamp_to_edge;
    bloom_sampler_desc.address_w = render::AddressMode::clamp_to_edge;
    bloom_sampler_desc.debug_name = "VICE Runtime bloom sampler";
    state_->bloom_sampler = device.create_sampler(bloom_sampler_desc);
    if (!state_->bloom_sampler) {
        set_diagnostics(diagnostics, "VICE Runtime could not create the bloom sampler.");
        return false;
    }
    for (auto& constants : state_->bloom_constants) {
        constants = create_bloom_constant_buffer(device);
        if (!constants) {
            set_diagnostics(diagnostics, "VICE Runtime could not create bloom constants.");
            return false;
        }
    }
    if (!write_bloom_constants(*state_->bloom_constants[0], 1U, 1U,
            state_->bloom_threshold, state_->bloom_soft_knee, state_->bloom_strength, 0.0F, 0.0F) ||
        !write_bloom_constants(*state_->bloom_constants[1], 1U, 1U,
            state_->bloom_threshold, state_->bloom_soft_knee, state_->bloom_strength, 1.0F, 0.0F) ||
        !write_bloom_constants(*state_->bloom_constants[2], 1U, 1U,
            state_->bloom_threshold, state_->bloom_soft_knee, state_->bloom_strength, 0.0F, 1.0F) ||
        !write_bloom_constants(*state_->bloom_constants[3], 1U, 1U,
            state_->bloom_threshold, state_->bloom_soft_knee, state_->bloom_strength, 0.0F, 0.0F)) {
        set_diagnostics(diagnostics, "VICE Runtime could not initialize bloom constants.");
        return false;
    }

    render::ShaderModuleDesc tone_vertex_desc;
    tone_vertex_desc.stage = render::ShaderStage::vertex;
    tone_vertex_desc.language = vertex_desc.language;
    tone_vertex_desc.source = metal ? tone_map_metal_source : tone_map_hlsl_source;
    tone_vertex_desc.entry_point = "vice_runtime_tonemap_vs";
    tone_vertex_desc.debug_name = "VICE Runtime tone-map vertex";

    render::ShaderModuleDesc tone_fragment_desc;
    tone_fragment_desc.stage = render::ShaderStage::fragment;
    tone_fragment_desc.language = vertex_desc.language;
    tone_fragment_desc.source = tone_vertex_desc.source;
    tone_fragment_desc.resources = tone_map_fragment_resources;
    tone_fragment_desc.entry_point = "vice_runtime_tonemap_fs";
    tone_fragment_desc.debug_name = "VICE Runtime tone-map fragment";

    state_->tone_map_vertex_shader = device.create_shader_module(tone_vertex_desc);
    state_->tone_map_fragment_shader = device.create_shader_module(tone_fragment_desc);
    if (!state_->tone_map_vertex_shader || !state_->tone_map_fragment_shader) {
        set_diagnostics(diagnostics, "VICE Runtime could not create tone-map shaders.");
        return false;
    }

    render::GraphicsPipelineDesc tone_pipeline_desc;
    tone_pipeline_desc.vertex_shader = state_->tone_map_vertex_shader.get();
    tone_pipeline_desc.fragment_shader = state_->tone_map_fragment_shader.get();
    tone_pipeline_desc.color_format = color_format;
    tone_pipeline_desc.cull_mode = render::CullMode::none;
    tone_pipeline_desc.debug_name = "VICE Runtime tone-map pipeline";
    state_->tone_map_pipeline = device.create_graphics_pipeline(tone_pipeline_desc);
    if (!state_->tone_map_pipeline) {
        set_diagnostics(diagnostics, "VICE Runtime could not create the tone-map pipeline.");
        return false;
    }

    render::SamplerDesc tone_sampler_desc;
    tone_sampler_desc.min_filter = render::Filter::linear;
    tone_sampler_desc.mag_filter = render::Filter::linear;
    tone_sampler_desc.mip_filter = render::Filter::linear;
    tone_sampler_desc.address_u = render::AddressMode::clamp_to_edge;
    tone_sampler_desc.address_v = render::AddressMode::clamp_to_edge;
    tone_sampler_desc.address_w = render::AddressMode::clamp_to_edge;
    tone_sampler_desc.debug_name = "VICE Runtime tone-map sampler";
    state_->tone_map_sampler = device.create_sampler(tone_sampler_desc);
    state_->tone_map_constants = create_tone_map_constant_buffer(device);
    if (!state_->tone_map_sampler || !state_->tone_map_constants) {
        set_diagnostics(diagnostics, "VICE Runtime could not create tone-map resources.");
        return false;
    }
    const ToneMapConstants default_tone_map_constants = make_tone_map_constants(
        state_->exposure,
        state_->vignette_intensity,
        state_->uploaded_blur_pixels,
        state_->color_grade
    );
    if (!state_->tone_map_constants->write(
            0U,
            std::as_bytes(std::span{&default_tone_map_constants, 1})
        )) {
        set_diagnostics(diagnostics, "VICE Runtime could not initialize tone-map exposure.");
        return false;
    }

    auto meter_fragment_desc = tone_fragment_desc;
    meter_fragment_desc.entry_point = "vice_runtime_meter_fs";
    meter_fragment_desc.debug_name = "VICE Runtime exposure meter fragment";
    state_->exposure_meter_shader = device.create_shader_module(meter_fragment_desc);
    auto meter_pipeline_desc = tone_pipeline_desc;
    meter_pipeline_desc.fragment_shader = state_->exposure_meter_shader.get();
    meter_pipeline_desc.color_format = render::TextureFormat::rgba16_float;
    meter_pipeline_desc.debug_name = "VICE Runtime exposure meter pipeline";
    if (state_->exposure_meter_shader)
        state_->exposure_meter_pipeline = device.create_graphics_pipeline(meter_pipeline_desc);
    state_->exposure_meter_constants = create_tone_map_constant_buffer(device);
    for (auto& history : state_->exposure_history) {
        history = device.create_texture({
            .width = 1U, .height = 1U,
            .format = render::TextureFormat::rgba16_float,
            .usage = render::TextureUsage::color_attachment | render::TextureUsage::sampled,
            .debug_name = "VICE Runtime exposure history",
        });
    }
    if (!state_->exposure_meter_pipeline || !state_->exposure_meter_constants ||
        !state_->exposure_history[0] || !state_->exposure_history[1]) {
        set_diagnostics(diagnostics, "VICE Runtime could not create exposure metering resources.");
        return false;
    }

    state_->upscaler = render::create_upscaler(device, render::UpscalerKind::automatic);
    state_->dynamic_resolution.configure(render::DynamicResolutionSettings{});

    render::ShaderModuleDesc gpu_shadow_vertex_desc;
    gpu_shadow_vertex_desc.stage = render::ShaderStage::vertex;
    gpu_shadow_vertex_desc.language = vertex_desc.language;
    gpu_shadow_vertex_desc.source = metal ? detail::gpu_shadow_metal_source : detail::gpu_shadow_hlsl_source;
    gpu_shadow_vertex_desc.resources = vertex_resources;
    gpu_shadow_vertex_desc.entry_point = "vice_runtime_gpu_shadow_vs";
    gpu_shadow_vertex_desc.debug_name = "VICE Runtime GPU directional shadow vertex";
    state_->gpu_shadow_vertex_shader = device.create_shader_module(gpu_shadow_vertex_desc);
    if (!state_->gpu_shadow_vertex_shader) {
        set_diagnostics(diagnostics, "VICE Runtime could not create the GPU directional shadow shader.");
        return false;
    }

    render::GraphicsPipelineDesc gpu_shadow_pipeline_desc;
    gpu_shadow_pipeline_desc.vertex_shader = state_->gpu_shadow_vertex_shader.get();
    gpu_shadow_pipeline_desc.fragment_shader = nullptr;
    gpu_shadow_pipeline_desc.color_format = render::TextureFormat::undefined;
    gpu_shadow_pipeline_desc.cull_mode = render::CullMode::none;
    gpu_shadow_pipeline_desc.depth.format = render::TextureFormat::depth32_float;
    gpu_shadow_pipeline_desc.depth.test_enabled = true;
    gpu_shadow_pipeline_desc.depth.write_enabled = true;
    gpu_shadow_pipeline_desc.depth.compare = render::CompareOp::less;
    gpu_shadow_pipeline_desc.vertex_buffers = mesh_layouts;
    gpu_shadow_pipeline_desc.debug_name = "VICE Runtime GPU directional shadow pipeline";
    state_->gpu_shadow_pipeline = device.create_graphics_pipeline(gpu_shadow_pipeline_desc);
    if (!state_->gpu_shadow_pipeline) {
        set_diagnostics(diagnostics, "VICE Runtime could not create the GPU directional shadow pipeline.");
        return false;
    }

    // Optional optimization: if the depth-only clear program is unsupported,
    // retain the existing unconditional full-map clear/draw behavior.
    auto clear_vertex_desc=gpu_shadow_vertex_desc;
    clear_vertex_desc.entry_point="vice_shadow_clear_vs";
    clear_vertex_desc.debug_name="VICE directional shadow tile clear vertex";
    clear_vertex_desc.resources={};
    state_->shadow_tile_clear_shader=device.create_shader_module(clear_vertex_desc);
    if (state_->shadow_tile_clear_shader) {
        auto desc=gpu_shadow_pipeline_desc;
        desc.vertex_shader=state_->shadow_tile_clear_shader.get();
        desc.vertex_buffers={};
        desc.depth.compare=render::CompareOp::always;
        desc.debug_name="VICE directional shadow tile clear";
        state_->shadow_tile_clear_pipeline=device.create_graphics_pipeline(desc);
    }
    auto masked_vertex_desc = gpu_shadow_vertex_desc;
    masked_vertex_desc.entry_point = "vice_runtime_masked_shadow_vs";
    masked_vertex_desc.debug_name = "VICE Runtime masked directional shadow vertex";
    state_->masked_shadow_vertex_shader = device.create_shader_module(masked_vertex_desc);
    constexpr std::array masked_fragment_resources{
        render::ShaderResourceBindingDesc{.register_class = render::ShaderRegisterClass::constant_buffer, .binding = 1U},
        render::ShaderResourceBindingDesc{.register_class = render::ShaderRegisterClass::shader_resource, .binding = 0U},
        render::ShaderResourceBindingDesc{.register_class = render::ShaderRegisterClass::sampler, .binding = 0U},
    };
    auto masked_fragment_desc = masked_vertex_desc;
    masked_fragment_desc.stage = render::ShaderStage::fragment;
    masked_fragment_desc.entry_point = "vice_runtime_masked_shadow_fs";
    masked_fragment_desc.debug_name = "VICE Runtime masked directional shadow fragment";
    masked_fragment_desc.resources = masked_fragment_resources;
    state_->masked_shadow_fragment_shader = device.create_shader_module(masked_fragment_desc);
    if (!state_->masked_shadow_vertex_shader || !state_->masked_shadow_fragment_shader) {
        set_diagnostics(diagnostics, "VICE Runtime could not create masked directional shadow shaders.");
        return false;
    }
    auto masked_pipeline_desc = gpu_shadow_pipeline_desc;
    masked_pipeline_desc.vertex_shader = state_->masked_shadow_vertex_shader.get();
    masked_pipeline_desc.fragment_shader = state_->masked_shadow_fragment_shader.get();
    masked_pipeline_desc.debug_name = "VICE Runtime masked directional shadow pipeline";
    state_->masked_shadow_pipeline = device.create_graphics_pipeline(masked_pipeline_desc);
    if (!state_->masked_shadow_pipeline) {
        set_diagnostics(diagnostics, "VICE Runtime could not create masked directional shadow pipeline.");
        return false;
    }

    render::TextureDesc shadow_desc;
    shadow_desc.width = runtime_shadow_map_size;
    shadow_desc.height = runtime_shadow_map_size;
    shadow_desc.format = render::TextureFormat::depth32_float;
    shadow_desc.usage = render::TextureUsage::depth_attachment | render::TextureUsage::sampled;
    shadow_desc.debug_name = "VICE Runtime directional shadow cascade";
    for (auto& shadow_map : state_->shadow_maps) {
        shadow_map = device.create_texture(shadow_desc);
        if (!shadow_map) {
            set_diagnostics(diagnostics, "VICE Runtime could not create a directional shadow cascade.");
            return false;
        }
    }

    render::TextureDesc point_shadow_desc = shadow_desc;
    point_shadow_desc.width = runtime_point_shadow_map_size;
    point_shadow_desc.height = runtime_point_shadow_map_size;
    point_shadow_desc.debug_name = "VICE Runtime point-light shadow face";
    for (auto& point_light_maps : state_->point_shadow_maps) {
        for (auto& shadow_face : point_light_maps) {
            shadow_face = device.create_texture(point_shadow_desc);
            if (!shadow_face) {
                set_diagnostics(diagnostics, "VICE Runtime could not create a point-light shadow face.");
                return false;
            }
        }
    }

    render::SamplerDesc shadow_sampler_desc;
    shadow_sampler_desc.min_filter = render::Filter::nearest;
    shadow_sampler_desc.mag_filter = render::Filter::nearest;
    shadow_sampler_desc.mip_filter = render::Filter::nearest;
    shadow_sampler_desc.address_u = render::AddressMode::clamp_to_edge;
    shadow_sampler_desc.address_v = render::AddressMode::clamp_to_edge;
    shadow_sampler_desc.address_w = render::AddressMode::clamp_to_edge;
    shadow_sampler_desc.debug_name = "VICE Runtime directional shadow sampler";
    state_->shadow_sampler = device.create_sampler(shadow_sampler_desc);
    if (!state_->shadow_sampler) {
        set_diagnostics(diagnostics, "VICE Runtime could not create the directional shadow sampler.");
        return false;
    }


    state_->initialized = true;
    state_->visual_quality = runtime_visual_quality_settings(
        select_default_render_quality_tier(device.capabilities())
    );
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeSceneRenderer::complete_pending_scene_slot(
    const std::uint32_t slot,
    std::string* const diagnostics
) {
    if (state_ == nullptr || slot >= state_->pending_frames.size()) {
        return true;
    }
    auto& pending = state_->pending_frames[slot];
    if (pending.submission == render::invalid_submission) {
        return true;
    }
    if (state_->device == nullptr || !state_->device->wait_for_submission(pending.submission)) {
        set_diagnostics(diagnostics, "VICE Runtime scene submission failed.");
        return false;
    }
    if (pending.complete_ray_scene &&
        !state_->ray_tracing_scene.complete_synchronous_frame(*state_->device, pending.submission)) {
        set_diagnostics(diagnostics, "VICE Runtime could not confirm the completed ray-tracing frame.");
        return false;
    }
    for (std::size_t point_slot = 0; point_slot < pending.swap_point_slots.size(); ++point_slot) {
        if (!pending.swap_point_slots[point_slot]) continue;
        std::swap(state_->point_history[point_slot], state_->point_pending[point_slot]);
        for (auto& face : state_->point_history[point_slot]) face.valid = true;
    }
    if (pending.swap_cascades) {
        std::swap(state_->directional_shadow_snapshot, state_->next_directional_shadow_snapshot);
    }
    state_->last_completed_gpu_seconds =
        state_->device->submitted_gpu_seconds() - pending.gpu_start;
    pending = {};
    return true;
}

bool RuntimeSceneRenderer::complete_pending_scene_frame(std::string* const diagnostics) {
    if (state_ == nullptr) return true;
    for (std::uint32_t slot = 0; slot < state_->pending_frames.size(); ++slot) {
        if (!complete_pending_scene_slot(slot, diagnostics)) return false;
    }
    return true;
}

bool RuntimeSceneRenderer::resize(
    const platform::WindowMetrics metrics,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->initialized || state_->device == nullptr) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    if (!complete_pending_scene_frame(diagnostics)) {
        return false;
    }
    if (!state_->device->wait_idle()) {
        set_diagnostics(diagnostics, "VICE Runtime could not synchronize the device before resize.");
        return false;
    }
    if (metrics.drawable_width == 0U || metrics.drawable_height == 0U) {
        state_->scene_color.reset();
        for (auto& color : state_->temporal_color_history) color.reset();
        state_->temporal_color_history_released = false;
        for (auto& depth : state_->depth_history) depth.reset();
        state_->motion_vectors.reset();
        state_->bloom_extract.reset();
        state_->bloom_blur.reset();
        state_->bloom_composite.reset();
        state_->previous_models.clear();
        state_->temporal_history.reset();
        state_->hiz_history.reset();
        state_->history_write_index = 0U;
        state_->depth_width = 0;
        state_->depth_height = 0;
        state_->bloom_width = 0;
        state_->bloom_height = 0;
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }
    const bool temporal_color_history_ready = state_->temporal_color_history_released ||
        (state_->temporal_color_history[0] && state_->temporal_color_history[1]);
    if (state_->scene_color && temporal_color_history_ready && state_->depth_history[0] &&
        state_->depth_history[1] && state_->motion_vectors && state_->bloom_extract &&
        state_->bloom_blur && state_->bloom_composite &&
        state_->depth_width == metrics.drawable_width &&
        state_->depth_height == metrics.drawable_height) {
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    render::TextureDesc depth_desc;
    depth_desc.width = metrics.drawable_width;
    depth_desc.height = metrics.drawable_height;
    depth_desc.format = render::TextureFormat::depth32_float;
    depth_desc.usage = render::TextureUsage::depth_attachment | render::TextureUsage::sampled;
    depth_desc.debug_name = "VICE Runtime TAA depth history";
    std::array<std::unique_ptr<render::Texture>, 2U> depth_history;
    for (auto& depth : depth_history) {
        depth = state_->device->create_texture(depth_desc);
        if (!depth) {
            set_diagnostics(diagnostics, "VICE Runtime could not create TAA depth-history targets.");
            return false;
        }
    }

    render::TextureDesc scene_color_desc;
    scene_color_desc.width = metrics.drawable_width;
    scene_color_desc.height = metrics.drawable_height;
    scene_color_desc.format = render::TextureFormat::rgba16_float;
    scene_color_desc.usage = render::TextureUsage::color_attachment | render::TextureUsage::sampled |
        render::TextureUsage::copy_source;
    scene_color_desc.debug_name = "VICE Runtime raw HDR scene color";
    auto scene_color = state_->device->create_texture(scene_color_desc);
    if (!scene_color) {
        set_diagnostics(diagnostics, "VICE Runtime could not create the raw HDR scene target.");
        return false;
    }

    scene_color_desc.debug_name = "VICE Runtime TAA color history";
    std::array<std::unique_ptr<render::Texture>, 2U> temporal_color_history;
    for (auto& history_color : temporal_color_history) {
        history_color = state_->device->create_texture(scene_color_desc);
        if (!history_color) {
            set_diagnostics(diagnostics, "VICE Runtime could not create TAA color-history targets.");
            return false;
        }
    }

    render::TextureDesc motion_desc;
    motion_desc.width = metrics.drawable_width;
    motion_desc.height = metrics.drawable_height;
    motion_desc.format = render::TextureFormat::rgba16_float;
    motion_desc.usage = render::TextureUsage::color_attachment | render::TextureUsage::sampled |
        render::TextureUsage::copy_source;
    motion_desc.debug_name = "VICE Runtime motion vectors";
    auto motion_vectors = state_->device->create_texture(motion_desc);
    if (!motion_vectors) {
        set_diagnostics(diagnostics, "VICE Runtime could not create the motion-vector target.");
        return false;
    }

    const std::uint32_t bloom_width = std::max(1U, (metrics.drawable_width + 1U) / 2U);
    const std::uint32_t bloom_height = std::max(1U, (metrics.drawable_height + 1U) / 2U);
    render::TextureDesc bloom_desc;
    bloom_desc.width = bloom_width;
    bloom_desc.height = bloom_height;
    bloom_desc.format = render::TextureFormat::rgba16_float;
    bloom_desc.usage = render::TextureUsage::color_attachment | render::TextureUsage::sampled;
    bloom_desc.debug_name = "VICE Runtime bloom extract";
    auto bloom_extract = state_->device->create_texture(bloom_desc);
    bloom_desc.debug_name = "VICE Runtime bloom blur";
    auto bloom_blur = state_->device->create_texture(bloom_desc);

    render::TextureDesc bloom_composite_desc = scene_color_desc;
    bloom_composite_desc.debug_name = "VICE Runtime bloom composite";
    auto bloom_composite = state_->device->create_texture(bloom_composite_desc);
    if (!bloom_extract || !bloom_blur || !bloom_composite) {
        set_diagnostics(diagnostics, "VICE Runtime could not create bloom frame targets.");
        return false;
    }

    if (!write_bloom_constants(*state_->bloom_constants[0], bloom_width, bloom_height,
            state_->bloom_threshold, state_->bloom_soft_knee, state_->bloom_strength, 0.0F, 0.0F) ||
        !write_bloom_constants(*state_->bloom_constants[1], bloom_width, bloom_height,
            state_->bloom_threshold, state_->bloom_soft_knee, state_->bloom_strength, 1.0F, 0.0F) ||
        !write_bloom_constants(*state_->bloom_constants[2], bloom_width, bloom_height,
            state_->bloom_threshold, state_->bloom_soft_knee, state_->bloom_strength, 0.0F, 1.0F) ||
        !write_bloom_constants(*state_->bloom_constants[3], bloom_width, bloom_height,
            state_->bloom_threshold, state_->bloom_soft_knee, state_->bloom_strength, 0.0F, 0.0F)) {
        set_diagnostics(diagnostics, "VICE Runtime could not update bloom constants for the drawable size.");
        return false;
    }

    if (!state_->hiz_pyramid.resize(
            metrics.drawable_width,
            metrics.drawable_height,
            diagnostics
        )) {
        return false;
    }

    state_->scene_color = std::move(scene_color);
    state_->temporal_color_history = std::move(temporal_color_history);
    state_->temporal_color_history_released = false;
    state_->depth_history = std::move(depth_history);
    state_->motion_vectors = std::move(motion_vectors);
    state_->bloom_extract = std::move(bloom_extract);
    state_->bloom_blur = std::move(bloom_blur);
    state_->bloom_composite = std::move(bloom_composite);
    state_->previous_models.clear();
    state_->temporal_history.reset();
    state_->hiz_history.reset();
    state_->history_write_index = 0U;
    state_->depth_width = metrics.drawable_width;
    state_->depth_height = metrics.drawable_height;
    state_->bloom_width = bloom_width;
    state_->bloom_height = bloom_height;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeSceneRenderer::set_astronomy_settings(
    RuntimeAstronomySettings settings,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !runtime_astronomy_settings_valid(settings)) {
        set_diagnostics(diagnostics, "Runtime astronomy requires a finite epoch and latitude/longitude within their valid ranges.");
        return false;
    }
    state_->astronomy_settings = settings;
    state_->cached_weather_sim_valid = false;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

void RuntimeSceneRenderer::set_environment_debug(
    const RuntimeEnvironmentDebugController* const controller
) noexcept {
    if (state_ != nullptr) {
        state_->environment_debug = controller;
    }
}

RuntimeMoonlightFrame RuntimeSceneRenderer::last_moonlight_frame() const noexcept {
    return state_ == nullptr ? RuntimeMoonlightFrame{} : state_->last_moonlight;
}

RuntimeRealityMatrixFrame RuntimeSceneRenderer::last_reality_matrix_frame() const noexcept {
    return state_ == nullptr ? RuntimeRealityMatrixFrame{} : state_->last_reality_matrix;
}

RuntimeEnvironmentDebugSnapshot RuntimeSceneRenderer::last_environment_snapshot() const noexcept {
    return state_ == nullptr ? RuntimeEnvironmentDebugSnapshot{} : state_->last_environment_snapshot;
}

bool RuntimeSceneRenderer::set_artificial_light_sources(
    const std::span<const RuntimeArtificialLightSource> sources,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->initialized) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    if (!runtime_artificial_light_sources_valid(sources)) {
        set_diagnostics(diagnostics, "Artificial-light atlas sources are invalid or exceed the 4096-source frame budget.");
        return false;
    }
    state_->artificial_light_sources.assign(sources.begin(), sources.end());
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeSceneRenderer::set_sky_polarizer(
    const float angle_radians,
    const float strength,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->initialized) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    if (!std::isfinite(angle_radians) || !std::isfinite(strength) ||
        strength < 0.0F || strength > 1.0F) {
        set_diagnostics(diagnostics, "Sky polarizer angle must be finite and strength must be in [0, 1].");
        return false;
    }
    state_->sky_polarizer_angle_radians = std::remainder(
        angle_radians, 6.2831853071795864769F
    );
    state_->sky_polarizer_strength = strength;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

void RuntimeSceneRenderer::set_far_field_moon_visible(const bool visible) noexcept {
    if (state_ != nullptr) state_->far_field_moon_visible = visible;
}

void RuntimeSceneRenderer::set_background_blur_pixels(float pixels) noexcept {
    if (state_) {
        state_->background_blur_pixels = std::isfinite(pixels) ? std::clamp(pixels, 0.0F, 6.0F) : 0.0F;
    }
}

void RuntimeSceneRenderer::set_adaptive_exposure(bool enabled) noexcept {
    state_->adapt_exposure = enabled;
    state_->exposure_tick.reset();
}


bool RuntimeSceneRenderer::set_exposure(
    const float exposure,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->initialized || state_->tone_map_constants == nullptr) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    if (!std::isfinite(exposure) || exposure <= 0.0F) {
        set_diagnostics(diagnostics, "Runtime exposure must be finite and greater than zero.");
        return false;
    }
    // The previously selected ring slot may still be submitted. Store only
    // the requested state; the next frame uploads it after slot completion.
    state_->exposure = exposure;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}


bool RuntimeSceneRenderer::set_bloom(
    const float threshold,
    const float soft_knee,
    const float strength,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->initialized ||
        !state_->bloom_constants[0] || !state_->bloom_constants[1] ||
        !state_->bloom_constants[2] || !state_->bloom_constants[3]) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    if (!std::isfinite(threshold) || threshold < 0.0F ||
        !std::isfinite(soft_knee) || soft_knee < 0.0F || soft_knee > 1.0F ||
        !std::isfinite(strength) || strength < 0.0F) {
        set_diagnostics(
            diagnostics,
            "Runtime bloom requires a non-negative finite threshold/strength and soft knee in [0, 1]."
        );
        return false;
    }

    // The previously selected ring slots may still be submitted. Store only
    // the requested state; the next frame uploads it after slot completion.
    state_->bloom_threshold = threshold;
    state_->bloom_soft_knee = soft_knee;
    state_->bloom_strength = strength;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeSceneRenderer::set_color_grade(
    const RuntimeColorGradeSettings settings,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->initialized || state_->tone_map_constants == nullptr) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    if (!runtime_color_grade_settings_valid(settings)) {
        set_diagnostics(diagnostics, "Runtime color grade settings must be finite and physically usable.");
        return false;
    }
    // The previously selected ring slot may still be submitted. Store only
    // the requested state; the next frame uploads it after slot completion.
    state_->color_grade = settings;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

RuntimeColorGradeSettings RuntimeSceneRenderer::color_grade() const noexcept {
    return state_ == nullptr ? default_runtime_color_grade() : state_->color_grade;
}

bool RuntimeSceneRenderer::set_visual_quality_tier(
    const RenderQualityTier tier,
    std::string* const diagnostics
) {
    if (state_ == nullptr) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    const RenderQualityTier resolved = tier == RenderQualityTier::automatic
        ? (state_->device != nullptr
            ? select_default_render_quality_tier(state_->device->capabilities())
            : RenderQualityTier::medium)
        : tier;
    state_->visual_quality = runtime_visual_quality_settings(resolved);
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

RuntimeVisualQualitySettings RuntimeSceneRenderer::visual_quality() const noexcept {
    return state_ == nullptr
        ? runtime_visual_quality_settings(RenderQualityTier::medium)
        : state_->visual_quality;
}

bool RuntimeSceneRenderer::set_cloud_weather(
    const RuntimeCloudWeatherSettings settings,
    std::string* const diagnostics
) {
    if (state_ == nullptr) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    if (!runtime_cloud_weather_settings_valid(settings)) {
        set_diagnostics(diagnostics, "Runtime cloud weather settings must be finite, with coverage and density in [0, 1] and a positive feature size.");
        return false;
    }
    // Store CPU state only. The next frame uploads the cloud constants to the
    // active ring slot after that slot's submission has completed.
    state_->cloud_weather = settings;
    state_->weather_authored = true;
    const RuntimeWeatherState weather = runtime_weather_state_from_cloud_settings(settings);
    state_->weather_transition = RuntimeWeatherTransition{
        .from = weather, .to = weather, .start_ticks = 0U,
        .duration_ticks = 0U, .enabled = false,
    };
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

RuntimeCloudWeatherSettings RuntimeSceneRenderer::cloud_weather() const noexcept {
    return state_ == nullptr ? RuntimeCloudWeatherSettings{} : state_->cloud_weather;
}

bool RuntimeSceneRenderer::set_weather_state(
    RuntimeWeatherState settings,
    std::string* const diagnostics
) {
    if (state_ == nullptr) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    if (!runtime_weather_state_valid(settings)) {
        set_diagnostics(diagnostics, "Runtime weather state contains invalid layer or atmospheric values.");
        return false;
    }
    state_->cloud_weather = runtime_cloud_settings_from_weather_state(settings);
    state_->weather_authored = true;
    state_->weather_transition = RuntimeWeatherTransition{
        .from = settings, .to = settings, .start_ticks = 0U,
        .duration_ticks = 0U, .enabled = false,
    };
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeSceneRenderer::set_weather_transition(
    RuntimeWeatherTransition transition,
    std::string* const diagnostics
) {
    if (state_ == nullptr) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    if (!runtime_weather_state_valid(transition.from) ||
        !runtime_weather_state_valid(transition.to)) {
        set_diagnostics(diagnostics, "Runtime weather transition endpoints must be valid.");
        return false;
    }
    state_->cloud_weather = runtime_cloud_settings_from_weather_state(transition.to);
    state_->weather_authored = true;
    state_->weather_transition = std::move(transition);
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

RuntimeWeatherState RuntimeSceneRenderer::weather_state() const noexcept {
    if (state_ == nullptr) {
        return runtime_weather_preset(RuntimeWeatherPreset::partly_cloudy);
    }
    if (!state_->weather_authored && state_->cached_weather_sim_valid) {
        return state_->cached_weather_sim.weather;
    }
    return state_->weather_transition.to;
}

void RuntimeSceneRenderer::clear_authored_weather() noexcept {
    if (state_ == nullptr) return;
    state_->weather_authored = false;
}

bool RuntimeSceneRenderer::set_weather_sim_settings(
    const RuntimeWeatherSimSettings settings,
    std::string* const diagnostics
) {
    if (state_ == nullptr) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    if (!runtime_weather_sim_settings_valid(settings)) {
        set_diagnostics(diagnostics, "Runtime weather simulation settings require a finite coastal_factor in [0, 1] or < 0 for auto.");
        return false;
    }
    state_->weather_sim_settings = settings;
    state_->cached_weather_sim_valid = false;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

RuntimeWeatherSimSettings RuntimeSceneRenderer::weather_sim_settings() const noexcept {
    return state_ == nullptr ? RuntimeWeatherSimSettings{} : state_->weather_sim_settings;
}

RuntimeWeatherSimState RuntimeSceneRenderer::last_weather_sim_state() const noexcept {
    return state_ == nullptr ? RuntimeWeatherSimState{} : state_->cached_weather_sim;
}

RuntimeWeatherSource RuntimeSceneRenderer::last_weather_source() const noexcept {
    return state_ == nullptr ? RuntimeWeatherSource::simulation : state_->last_weather_source;
}

bool RuntimeSceneRenderer::set_vignette(
    const float intensity,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->initialized || state_->tone_map_constants == nullptr) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    if (!std::isfinite(intensity) || intensity < 0.0F || intensity > 1.0F) {
        set_diagnostics(diagnostics, "Runtime vignette intensity must be finite and in [0, 1].");
        return false;
    }
    // The previously selected ring slot may still be submitted. Store only
    // the requested state; the next frame uploads it after slot completion.
    state_->vignette_intensity = intensity;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeSceneRenderer::set_resource_budgets(
    const RuntimeRenderResourceBudgets budgets,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->initialized) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    state_->resource_budgets = budgets;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeSceneRenderer::set_planetary_terrain(
    PlanetaryTerrainGpuCache& cache,
    const world::PlanetaryBodyDesc& body,
    const world::PlanetaryBodyPose& pose,
    const std::span<const world::PlanetaryTerrainTileId> draw_tiles,
    const PlanetaryTerrainMaterial material,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->initialized || state_->device == nullptr) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    if (!world::planetary_body_desc_valid(body) ||
        pose.body_id != body.id || pose.center != body.center ||
        !world::planetary_quaternion_valid(pose.body_to_global) ||
        !world::planetary_quaternion_valid(pose.global_to_body) ||
        !cache.valid() ||
        (!draw_tiles.empty() && !cache.uses_device(*state_->device))) {
        set_diagnostics(diagnostics, "Invalid planetary body, pose or GPU cache for Runtime scene submission.");
        return false;
    }
    if (draw_tiles.size() > 256U) {
        set_diagnostics(diagnostics, "Runtime planetary terrain submission exceeds the 256-tile frame budget.");
        return false;
    }
    for (std::size_t index = 0U; index < draw_tiles.size(); ++index) {
        if (!world::planetary_terrain_tile_id_valid(draw_tiles[index]) ||
            draw_tiles[index].body != body.id) {
            set_diagnostics(diagnostics, "Runtime planetary terrain submission contains an invalid or foreign tile.");
            return false;
        }
        for (std::size_t previous = 0U; previous < index; ++previous) {
            if (draw_tiles[index] == draw_tiles[previous]) {
                set_diagnostics(diagnostics, "Runtime planetary terrain submission contains duplicate tiles.");
                return false;
            }
        }
    }

    if (state_->planetary_terrain_renderer == nullptr) {
        auto renderer = std::make_unique<PlanetaryTerrainRenderer>();
        if (!renderer->initialize(
                *state_->device, render::TextureFormat::rgba16_float, diagnostics
            )) {
            return false;
        }
        state_->planetary_terrain_renderer = std::move(renderer);
    }

    if ((state_->planetary_body.has_value() &&
         (state_->planetary_body->id != body.id ||
          state_->planetary_body->equatorial_radius_m != body.equatorial_radius_m ||
          state_->planetary_body->polar_radius_m != body.polar_radius_m)) ||
        (state_->planetary_terrain_cache != nullptr &&
         state_->planetary_terrain_cache != &cache)) {
        state_->previous_planetary_body.reset();
        state_->previous_planetary_body_pose.reset();
        state_->previous_planetary_camera.reset();
    }
    const auto resolved_draw_tiles = cache.resolve_draw_tiles(draw_tiles);
    if (resolved_draw_tiles.empty()) {
        state_->previous_planetary_body.reset();
        state_->previous_planetary_body_pose.reset();
        state_->previous_planetary_camera.reset();
    }
    state_->planetary_terrain_cache = &cache;
    state_->planetary_body = body;
    state_->planetary_body_pose = pose;
    state_->planetary_draw_tiles = resolved_draw_tiles;
    state_->planetary_material = material;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

void RuntimeSceneRenderer::clear_planetary_terrain() noexcept {
    if (state_ == nullptr) return;
    state_->planetary_terrain_cache = nullptr;
    state_->planetary_body.reset();
    state_->planetary_body_pose.reset();
    state_->previous_planetary_body.reset();
    state_->previous_planetary_body_pose.reset();
    state_->previous_planetary_camera.reset();
    state_->planetary_draw_tiles.clear();
}


bool RuntimeSceneRenderer::set_water_surface(
    RuntimeWaterSurfaceRenderDesc desc,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->initialized || state_->device == nullptr) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    state_->water_surface_desc = std::move(desc);
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

void RuntimeSceneRenderer::clear_water_surface() noexcept {
    if (state_ != nullptr) {
        state_->water_surface_desc.reset();
        state_->previous_water_surface_desc.reset();
    }
}

bool RuntimeSceneRenderer::set_foliage(
    const RuntimeFoliageRenderDesc& desc,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->initialized || state_->device == nullptr) {
        set_diagnostics(diagnostics, "Runtime scene renderer must be initialized before submitting foliage.");
        return false;
    }
    if (desc.vertices.empty() || desc.indices.empty() || desc.plants.empty() ||
        desc.indices.size() % 3U != 0U) {
        set_diagnostics(diagnostics, "Foliage submission requires indexed triangle geometry and plant instances.");
        return false;
    }
    State::FoliageSubmission submission;
    submission.vertices.assign(desc.vertices.begin(), desc.vertices.end());
    submission.indices.assign(desc.indices.begin(), desc.indices.end());
    submission.medium_detail_vertices.assign(
        desc.medium_detail_vertices.begin(), desc.medium_detail_vertices.end());
    submission.medium_detail_indices.assign(
        desc.medium_detail_indices.begin(), desc.medium_detail_indices.end());
    submission.low_detail_vertices.assign(
        desc.low_detail_vertices.begin(), desc.low_detail_vertices.end());
    submission.low_detail_indices.assign(
        desc.low_detail_indices.begin(), desc.low_detail_indices.end());
    submission.plants.assign(desc.plants.begin(), desc.plants.end());
    submission.lod_settings = desc.lod_settings;
    submission.clip_from_world = desc.clip_from_world;
    submission.previous_clip_from_world = desc.previous_clip_from_world;
    submission.camera_position_world = desc.camera_position_world;
    submission.material = desc.material;
    state_->foliage_submission = std::move(submission);
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeSceneRenderer::update_foliage_instances(
    const std::span<const RuntimeFoliagePlantInstance> plants,
    const math::Mat4 clip_from_world,
    const math::Mat4 previous_clip_from_world,
    const math::Vec3 camera_position_world,
    const RuntimeFoliageMaterial material,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->foliage_submission.has_value()) {
        set_diagnostics(diagnostics, "Submit foliage geometry with set_foliage() before updating its instances.");
        return false;
    }
    if (plants.empty()) {
        set_diagnostics(diagnostics, "Foliage frame update requires at least one plant instance.");
        return false;
    }
    auto& submission = *state_->foliage_submission;
    submission.plants.assign(plants.begin(), plants.end());
    submission.clip_from_world = clip_from_world;
    submission.previous_clip_from_world = previous_clip_from_world;
    submission.camera_position_world = camera_position_world;
    submission.material = material;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

void RuntimeSceneRenderer::clear_foliage() noexcept {
    if (state_ != nullptr) state_->foliage_submission.reset();
}
bool RuntimeSceneRenderer::render_legacy(
    const world::World& world,
    render::Swapchain* const swapchain,
    render::Texture* const target,
    const platform::WindowMetrics metrics,
    const platform::WindowMetrics output_metrics,
    const render::Color clear_color,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->initialized || state_->device == nullptr ||
        !state_->pipeline || !state_->sky_pipeline || !state_->sky_constants ||
        !state_->motion_pipeline || !state_->taa_pipeline ||
        !state_->taa_linear_sampler || !state_->taa_point_sampler || !state_->taa_constants ||
        !state_->bloom_extract_pipeline || !state_->bloom_blur_pipeline ||
        !state_->bloom_composite_pipeline || !state_->bloom_sampler ||
        !state_->tone_map_pipeline || !state_->tone_map_sampler || !state_->tone_map_constants) {
        set_diagnostics(diagnostics, "Runtime scene renderer is not initialized.");
        return false;
    }
    const auto frame_slot = render::frame_upload_slot_for_index(state_->scene_frame_index);
    render::set_frame_upload_slot(frame_slot);
    detail::runtime_screen_space_diffuse_gi_note_scene_frame(state_->scene_frame_index);
    if (!complete_pending_scene_slot(frame_slot, diagnostics)) {
        return false;
    }
    if (metrics.drawable_width == 0U || metrics.drawable_height == 0U) {
        state_->hiz_history.reset();
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }
    if (!resize(metrics, diagnostics)) return false;
    const RuntimeVolumetricCloudQualitySettings cloud_quality{
        .raymarch = state_->visual_quality.volumetric_clouds,
        .resolution_scale = state_->visual_quality.cloud_resolution_scale,
        .view_steps = state_->visual_quality.cloud_view_steps,
        .light_steps = state_->visual_quality.cloud_light_steps,
        .history_weight = state_->visual_quality.cloud_history_weight,
        .depth_aware_upsample = state_->visual_quality.volumetric_clouds,
    };
    // The live swapchain rotates independently allocated uniform buffers.
    // A global blur-dirty flag cannot establish which slot holds valid values.
    const ToneMapConstants frame_tone_map = make_tone_map_constants(
        state_->exposure,
        state_->vignette_intensity,
        state_->background_blur_pixels,
        state_->color_grade
    );
    if (!detail::upload_tone_map_frame_constants(*state_->tone_map_constants, frame_tone_map)) {
        set_diagnostics(diagnostics, "VICE Runtime could not update frame tone-map constants.");
        return false;
    }
    state_->uploaded_blur_pixels = state_->background_blur_pixels;
    const std::uint32_t bloom_width = std::max(1U, state_->bloom_width);
    const std::uint32_t bloom_height = std::max(1U, state_->bloom_height);
    if (!write_bloom_constants(*state_->bloom_constants[0], bloom_width, bloom_height,
            state_->bloom_threshold, state_->bloom_soft_knee, state_->bloom_strength, 0.0F, 0.0F) ||
        !write_bloom_constants(*state_->bloom_constants[1], bloom_width, bloom_height,
            state_->bloom_threshold, state_->bloom_soft_knee, state_->bloom_strength, 1.0F, 0.0F) ||
        !write_bloom_constants(*state_->bloom_constants[2], bloom_width, bloom_height,
            state_->bloom_threshold, state_->bloom_soft_knee, state_->bloom_strength, 0.0F, 1.0F) ||
        !write_bloom_constants(*state_->bloom_constants[3], bloom_width, bloom_height,
            state_->bloom_threshold, state_->bloom_soft_knee, state_->bloom_strength, 0.0F, 0.0F)) {
        set_diagnostics(diagnostics, "VICE Runtime could not update frame bloom constants.");
        return false;
    }
    const bool temporal_color_history_ready = state_->temporal_color_history_released ||
        (state_->temporal_color_history[0] && state_->temporal_color_history[1]);
    if (!state_->scene_color || !temporal_color_history_ready || !state_->depth_history[0] ||
        !state_->depth_history[1] || !state_->motion_vectors || !state_->bloom_extract ||
        !state_->bloom_blur || !state_->bloom_composite) {
        set_diagnostics(diagnostics, "VICE Runtime post-process frame targets are unavailable.");
        return false;
    }

    using Clock = std::chrono::steady_clock;
    const auto elapsed = [](const auto start, const auto end) {
        return std::chrono::duration<double>(end - start).count();
    };
    const auto residency_start = Clock::now();
    const double gpu_start = state_->device->submitted_gpu_seconds();
    legacy_forward_profile_.clear();
    state_->direct_scene_constants.begin_frame();

    // Keep the exact presentation aspect even when one scene dimension rounds
    // to a nearby integer pixel. The full-range tone-map UV maps it to output.
    const float aspect = static_cast<float>(output_metrics.drawable_width) /
        static_cast<float>(output_metrics.drawable_height);
    auto resident_scene_build = build_runtime_render_resident_scene(world, aspect);
    if (!resident_scene_build) {
        set_diagnostics(diagnostics, resident_scene_build.diagnostics);
        return false;
    }
    auto& resident_scene = resident_scene_build.scene;
    auto resource_residency_build = build_runtime_render_resource_residency(
        resident_scene,
        state_->catalog,
        state_->materials.catalog(),
        state_->materials.texture_catalog(),
        state_->resource_budgets
    );
    if (!resource_residency_build) {
        set_diagnostics(diagnostics, resource_residency_build.diagnostics);
        return false;
    }
    const auto& resource_residency = resource_residency_build.residency;

    if (!state_->materials.set_texture_mip_residency(
            resource_residency.texture_requests,
            diagnostics
        )) {
        return false;
    }
    const std::uint64_t texture_generation = state_->materials.texture_residency_generation();
    if (texture_generation != state_->gpu_material_texture_generation) {
        if (!state_->gpu_material_scene.refresh_resources(
                *state_->device,
                state_->materials,
                diagnostics
            )) {
            return false;
        }
        state_->gpu_material_texture_generation = texture_generation;
    }

    std::erase_if(state_->meshes, [&](const auto& entry) {
        return !resource_residency.geometry.resident(entry.first);
    });
    for (const world::ResourceId resource : resource_residency.geometry.resources) {
        if (state_->meshes.contains(resource)) {
            if (const auto view = state_->skinning.find(resource)) {
                auto &gpu = state_->meshes.at(resource);
                if (!gpu.previous_vertices ||
                    gpu.vertices->size() != view->asset->vertices.size() * sizeof(render::MeshVertex) ||
                    gpu.indices->size() != view->asset->indices.size() * sizeof(std::uint32_t)) {
                    gpu.vertices = create_buffer_with_data(*state_->device, render::BufferUsage::vertex, std::as_bytes(std::span{view->asset->vertices}), "VICE Runtime resized skin vertices");
                    gpu.indices = create_buffer_with_data(*state_->device, render::BufferUsage::index, std::as_bytes(std::span{view->asset->indices}), "VICE Runtime resized skin indices");
                    gpu.previous_vertices = create_buffer_with_data(*state_->device, render::BufferUsage::vertex, std::as_bytes(view->previous), "VICE Runtime resized previous skin vertices");
                    gpu.index_count = static_cast<std::uint32_t>(view->asset->indices.size());
                    if (!gpu.vertices || !gpu.indices || !gpu.previous_vertices) { set_diagnostics(diagnostics, "Could not resize skinned geometry streams."); return false; }
                    gpu.bounds = runtime_mesh_bounding_sphere(view->asset->vertices);
                    gpu.source_fingerprint = view->asset->source_fingerprint;
                    gpu.bind_mesh_fingerprint = view->bind_mesh_fingerprint;
                    gpu.previous_fingerprint = view->previous_fingerprint;
                    continue;
                }
                const bool rebound = gpu.bind_mesh_fingerprint != view->bind_mesh_fingerprint;
                if (rebound) {
                    if (!gpu.indices->write(0, std::as_bytes(std::span{view->asset->indices}))) { set_diagnostics(diagnostics, "Could not update skin topology."); return false; }
                }
                if (rebound || gpu.source_fingerprint != view->asset->source_fingerprint) {
                    if (!gpu.vertices->write(0, std::as_bytes(std::span{view->asset->vertices}))) { set_diagnostics(diagnostics, "Could not update skinned vertex stream."); return false; }
                    gpu.source_fingerprint = view->asset->source_fingerprint;
                    gpu.bounds = runtime_mesh_bounding_sphere(view->asset->vertices);
                }
                if (rebound || gpu.previous_fingerprint != view->previous_fingerprint) {
                    if (!gpu.previous_vertices->write(0, std::as_bytes(view->previous))) { set_diagnostics(diagnostics, "Could not update previous skinned vertex stream."); return false; }
                    gpu.previous_fingerprint = view->previous_fingerprint;
                }
                gpu.bind_mesh_fingerprint = view->bind_mesh_fingerprint;
            }
            continue;
        }
        const auto* const record = state_->catalog.find(resource);
        if (record == nullptr) {
            set_diagnostics(
                diagnostics,
                "Runtime geometry residency references missing cooked mesh `" +
                    resource.value.to_string() + "`."
            );
            return false;
        }
        // One lease per first upload or reupload. It owns the exact decoded
        // streams until both synchronous buffer writes have completed.
        render::MeshAssetDecodeResult lease;
        const auto* upload = detail::acquire_static_mesh_upload(*record, lease, diagnostics);
        if (!upload || !detail::validate_authored_tangent_upload(*record, *upload, diagnostics)) return false;
        auto vertices = create_buffer_with_data(
            *state_->device,
            render::BufferUsage::vertex,
            std::as_bytes(std::span{upload->vertices}),
            "VICE Runtime resident mesh vertices"
        );
        auto indices = create_buffer_with_data(
            *state_->device,
            render::BufferUsage::index,
            std::as_bytes(std::span{upload->indices}),
            "VICE Runtime resident mesh indices"
        );
        std::unique_ptr<render::Buffer> authored_tangent_vertices{};
        if (record->authored_tangents) {
            authored_tangent_vertices = create_buffer_with_data(*state_->device,
                render::BufferUsage::vertex,
                std::as_bytes(std::span{record->authored_tangents->tangents}),
                "VICE Runtime resident authored static tangents");
        }
        if (!vertices || !indices || (record->authored_tangents && !authored_tangent_vertices)) {
            set_diagnostics(
                diagnostics,
                "VICE Runtime could not upload resident cooked mesh `" +
                    record->path.generic_string() + "`."
            );
            return false;
        }
        state_->meshes.emplace(
            resource,
            State::MeshGpu{
                .vertices = std::move(vertices),
                .indices = std::move(indices),
                .index_count = static_cast<std::uint32_t>(upload->indices.size()),
                .bounds = record->static_backing ? record->static_backing->bounds : runtime_mesh_bounding_sphere(upload->vertices),
                .source_fingerprint = record->asset.source_fingerprint,
                .authored_tangent_vertices = std::move(authored_tangent_vertices),
            }
        );
        if (const auto view = state_->skinning.find(resource)) {
            auto &gpu = state_->meshes.at(resource);
            gpu.previous_vertices = create_buffer_with_data(*state_->device, render::BufferUsage::vertex, std::as_bytes(view->previous), "VICE Runtime previous skin vertices");
            if (!gpu.previous_vertices) { set_diagnostics(diagnostics, "Could not create previous skin vertex stream."); return false; }
            gpu.bind_mesh_fingerprint = view->bind_mesh_fingerprint;
            gpu.previous_fingerprint = view->previous_fingerprint;
        }
    }

    auto instances = filter_runtime_resident_geometry(
        resident_scene.meshes,
        resource_residency.geometry
    );
    for (const auto& instance : instances) {
        const auto* mesh_record = state_->catalog.find(instance.mesh);
        const bool companion = mesh_record && mesh_record->authored_tangents.has_value();
        const bool requested = instance.material &&
            state_->materials.find(*instance.material).authored_tangent_stream;
        if (!render::authored_tangent::mesh_material_pair(
                companion, requested, !mesh_record || mesh_record->runtime_generated) ||
            (requested && (state_->skinning.find(instance.mesh) ||
                !state_->meshes.at(instance.mesh).authored_tangent_vertices))) {
            set_diagnostics(diagnostics, "Authored tangent mesh/material/stream pairing is incomplete or unsupported: " +
                instance.mesh.value.to_string());
            return false;
        }
        if (instance.material.has_value()) {
            const auto* const material_record = state_->materials.catalog().find(*instance.material);
            if (material_record == nullptr) {
                set_diagnostics(
                    diagnostics,
                    "Runtime World references missing cooked render material `" +
                        instance.material->value.to_string() + "`."
                );
                return false;
            }
            if (render::render_material_uses_gpu_scene_pbr(material_record->asset.version)) {
                if (state_->gpu_pbr_pipeline == nullptr || state_->gpu_pbr_frame == nullptr) {
                    set_diagnostics(
                        diagnostics,
                        "Runtime World references a V4 GPU PBR material but the shared GPU PBR pipeline is unavailable."
                    );
                    return false;
                }
            } else if (state_->materials.find(*instance.material).pipeline == nullptr) {
                set_diagnostics(
                    diagnostics,
                    "Runtime World references missing cooked render material `" +
                        instance.material->value.to_string() + "`."
                );
                return false;
            }
        }
    }

    const auto authored_camera = primary_camera_view(world, aspect);
    RuntimeCameraView runtime_camera = authored_camera.has_value()
        ? *authored_camera
        : fallback_camera(instances, state_->catalog, aspect);
    // Debug capture camera orientation. Keeps the camera position and lens and
    // only turns the view. Yaw is the compass azimuth (0 = north/-Z,
    // 90 = east/+X, 180 = south/+Z); pitch is elevation, positive up.
    if (state_->environment_debug != nullptr && state_->environment_debug->camera_override_enabled()) {
        constexpr float deg_to_rad = 0.017453292519943295F;
        const float yaw = state_->environment_debug->camera_yaw_degrees() * deg_to_rad;
        const float pitch = state_->environment_debug->camera_pitch_degrees() * deg_to_rad;
        const float cos_pitch = std::cos(pitch);
        const math::Vec3 forward{std::sin(yaw) * cos_pitch, std::sin(pitch), -std::cos(yaw) * cos_pitch};
        const math::Vec3 up = std::abs(forward.y) > 0.9999F
            ? math::Vec3{0.0F, 0.0F, forward.y > 0.0F ? 1.0F : -1.0F}
            : math::Vec3{0.0F, 1.0F, 0.0F};
        runtime_camera.forward = math::normalize(forward);
        runtime_camera.up = up;
        runtime_camera.view_projection = math::multiply(
            math::perspective_rh_zo(
                runtime_camera.camera.vertical_fov_radians,
                runtime_camera.aspect_ratio,
                runtime_camera.camera.near_plane,
                runtime_camera.camera.far_plane
            ),
            math::look_at_rh(runtime_camera.position, add(runtime_camera.position, runtime_camera.forward), up)
        );
    }
    const math::Mat4 unjittered_view_projection = runtime_camera.view_projection;
    const bool scene_needs_upscale =
        metrics.drawable_width != output_metrics.drawable_width ||
        metrics.drawable_height != output_metrics.drawable_height;
    if (scene_needs_upscale && state_->upscaler != nullptr && state_->upscaler->temporal()) {
        render::UpscalerDesc early_desc{
            .kind = state_->upscaler->kind(),
            .color_format = render::TextureFormat::rgba16_float,
            .input_width = metrics.drawable_width,
            .input_height = metrics.drawable_height,
            .output_width = output_metrics.drawable_width,
            .output_height = output_metrics.drawable_height,
        };
        if (!state_->upscaler->configure(early_desc, diagnostics)) {
            if (!state_->upscaler->temporal()) {
                return false;
            }
            // Temporal creation can succeed and still fail to configure for
            // this extent. Keep the frame on the spatial path.
            state_->upscaler = render::create_upscaler(
                *state_->device,
                render::UpscalerKind::spatial
            );
            if (state_->upscaler == nullptr ||
                !state_->upscaler->configure(early_desc, diagnostics)) {
                set_diagnostics(diagnostics, "VICE Runtime could not configure a fallback spatial upscaler.");
                return false;
            }
        }
    }
    const bool temporal_upscale_this_frame = scene_needs_upscale &&
        state_->upscaler != nullptr && state_->upscaler->temporal();
    // Issue #619: while a temporal upscaler owns the temporal resolve, the engine
    // skips TAA and nothing writes the TAA color history. Release both textures
    // for those frames, and recreate them before any TAA frame or consumer needs
    // them again. resize() and mode switches wait for the device to go idle, so
    // released textures are never still referenced by in-flight GPU work.
    if (temporal_upscale_this_frame) {
        if (!state_->temporal_color_history_released) {
            if (!complete_pending_scene_frame(diagnostics) || !state_->device->wait_idle()) {
                set_diagnostics(diagnostics, "VICE Runtime could not synchronize the device before releasing TAA color history.");
                return false;
            }
            for (auto& color : state_->temporal_color_history) color.reset();
            state_->temporal_color_history_released = true;
            state_->temporal_history.reset();
        }
    } else if (state_->temporal_color_history_released) {
        if (!complete_pending_scene_frame(diagnostics) || !state_->device->wait_idle()) {
            set_diagnostics(diagnostics, "VICE Runtime could not synchronize the device before recreating TAA color history.");
            return false;
        }
        render::TextureDesc history_desc;
        history_desc.width = metrics.drawable_width;
        history_desc.height = metrics.drawable_height;
        history_desc.format = render::TextureFormat::rgba16_float;
        history_desc.usage = render::TextureUsage::color_attachment | render::TextureUsage::sampled |
            render::TextureUsage::copy_source;
        history_desc.debug_name = "VICE Runtime TAA color history";
        std::array<std::unique_ptr<render::Texture>, 2U> restored_history;
        for (auto& history_color : restored_history) {
            history_color = state_->device->create_texture(history_desc);
            if (!history_color) {
                set_diagnostics(diagnostics, "VICE Runtime could not recreate TAA color-history targets.");
                return false;
            }
        }
        state_->temporal_color_history = std::move(restored_history);
        state_->temporal_color_history_released = false;
        state_->temporal_history.reset();
        state_->history_write_index = 0U;
    }
    const auto jitter = (render_diagnostics_.temporal_antialiasing || temporal_upscale_this_frame)
        ? runtime_taa_jitter(
            state_->temporal_history.completed_frames(),
            metrics.drawable_width,
            metrics.drawable_height
        ) : RuntimeTemporalJitter{};
    const math::Mat4 view_projection = runtime_apply_projection_jitter(
        unjittered_view_projection,
        jitter
    );
    const math::Vec3 camera_position = runtime_camera.position;
    world::GlobalPosition camera_global_position{
        static_cast<double>(camera_position.x),
        static_cast<double>(camera_position.y),
        static_cast<double>(camera_position.z),
    };
    const auto camera_entity = world.primary_camera();
    if (camera_entity.has_value()) {
        if (const auto spatial = local_camera_spatial(world,*camera_entity); spatial.has_value()) {
            camera_global_position = spatial->global_position;
        }
    }
    std::optional<PlanetaryTerrainCameraFrame> planetary_camera_frame;
    if (state_->planetary_terrain_renderer != nullptr &&
        state_->planetary_terrain_cache != nullptr &&
        state_->planetary_body.has_value() &&
        state_->planetary_body_pose.has_value() &&
        !state_->planetary_draw_tiles.empty()) {
        const math::Mat4 terrain_projection = runtime_apply_projection_jitter(
            math::perspective_rh_zo(
                runtime_camera.camera.vertical_fov_radians,
                runtime_camera.aspect_ratio,
                runtime_camera.camera.near_plane,
                runtime_camera.camera.far_plane
            ),
            jitter
        );
        planetary_camera_frame = PlanetaryTerrainCameraFrame{
            .camera_position = camera_global_position,
            .clip_from_camera = terrain_projection,
            .world_to_camera_rotation = math::look_at_rh(
                {}, runtime_camera.forward, runtime_camera.up
            ),
        };
    }
    if (state_->previous_camera_lens) {
        const auto& previous = *state_->previous_camera_lens;
        const auto& current = runtime_camera.camera;
        if (previous.near_plane != current.near_plane || previous.far_plane != current.far_plane ||
            std::abs(previous.vertical_fov_radians - current.vertical_fov_radians) > 0.12F) {
            state_->temporal_history.reset();
        }
    }
    state_->previous_camera_lens = runtime_camera.camera;
    // Global .venv assets remain loadable for non-sky metadata (weather preset,
    // aerial density, and reflection-probe sky_environment matching). Visible sky
    // radiance and sky IBL always come from the engine's physical sky simulation.
    auto environment_profile = state_->environment.binding();
    if (camera_entity) {
        if (const auto sky = world.resource_reference(*camera_entity, world::ResourceRole::sky_environment)) {
            environment_profile = state_->environment.binding(*sky);
            if (!environment_profile.available || environment_profile.scope != render::EnvironmentScope::global) {
                set_diagnostics(diagnostics, "Runtime camera references a missing or non-global sky environment.");
                return false;
            }
        }
    }
    const world::ResourceId sky_profile_id = environment_profile.resource_id;
    if (sky_profile_id != state_->previous_sky) {
        state_->temporal_history.reset();
        state_->previous_sky = sky_profile_id;
    }
    const auto* local_view=ScopedLocalFirstPerson::current(world,runtime_camera.entity);
    const auto local_viewer=local_view ? std::optional<world::PersistentId>{local_view->viewer} : std::nullopt;
    if (state_->previous_local_viewer!=local_viewer) {
        state_->temporal_history.reset();
        state_->hiz_history.reset();
        state_->previous_local_viewer=local_viewer;
    }
    const auto temporal_frame = state_->temporal_history.begin_frame(
        runtime_camera.entity,
        unjittered_view_projection,
        view_projection,
        jitter,
        runtime_camera.position,
        runtime_camera.forward,
        camera_global_position
    );
    const auto camera_relative_view_projection = math::multiply(
        math::perspective_rh_zo(
            runtime_camera.camera.vertical_fov_radians,
            runtime_camera.aspect_ratio,
            runtime_camera.camera.near_plane,
            runtime_camera.camera.far_plane
        ),
        math::look_at_rh({}, runtime_camera.forward, runtime_camera.up)
    );
    // TLAS hits are measured from the camera origin. Motion vectors keep using
    // the world-space matrices for their world-space instance transforms.
    auto ray_temporal_frame = temporal_frame;
    ray_temporal_frame.previous_unjittered_view_projection = temporal_frame.history_valid
        ? state_->previous_camera_relative_view_projection : camera_relative_view_projection;
    auto* const scene_color = state_->scene_color.get();
    auto* const temporal_output = state_->temporal_color_history[state_->history_write_index].get();
    // While the TAA color history is released, fall back to the raw scene color.
    // Consumers that need previous lit color already treat it as unwritten,
    // because the TAA resolve that writes it was skipped.
    auto* const previous_history_color =
        state_->temporal_color_history[1U - state_->history_write_index].get();
    auto* const previous_scene_color = temporal_frame.history_valid && previous_history_color != nullptr
        ? previous_history_color
        : scene_color;
    auto* const current_depth = state_->depth_history[state_->history_write_index].get();
    auto* const hiz_previous_depth =
        state_->depth_history[1U - state_->history_write_index].get();
    auto* const previous_depth = temporal_frame.history_valid
        ? state_->depth_history[1U - state_->history_write_index].get()
        : current_depth;

    const auto& authored_lights = resident_scene.lights;
    // Rebuilt below from the full light list once the engine celestial
    // sun/moon directional light has been added. See the shadow rebuild.
    auto shadow_view = directional_shadow_view(runtime_camera, authored_lights);
    bool has_masked_shadow_casters = shadow_view.has_value() && std::ranges::any_of(
        instances, [&](const RenderMeshInstance& instance) {
            return instance.material && state_->materials.casts_masked_directional_shadows(*instance.material);
        }
    );
    // The ray scene currently stores opaque BLAS geometry. Raster cascades
    // can represent the authored cutout without turning the cards into solid occluders.
    auto directional_shadow_path = has_masked_shadow_casters ? RuntimeDirectionalShadowPath::cascaded
        : resolve_runtime_directional_shadow_path(
        RuntimeDirectionalShadowMode::automatic,
        state_->device->capabilities().ray_tracing
    );
    const float camera_world_height_m = static_cast<float>(std::max(
        camera_global_position.y, 0.0
    ));
    // Precedence (ADR 0058): debug weather override > runtime weather API >
    // authored .venv environment weather > engine weather simulation.
    RuntimeWeatherSource base_weather_source = RuntimeWeatherSource::simulation;
    RuntimeWeatherFrame weather_frame = make_runtime_weather_frame(
        state_->weather_transition, world.world_clock()
    );
    if (state_->weather_authored) {
        base_weather_source = RuntimeWeatherSource::runtime_api;
    } else if (environment_profile.weather_preset &&
               *environment_profile.weather_preset < render::environment_weather_preset_count) {
        base_weather_source = RuntimeWeatherSource::environment;
        const RuntimeWeatherState environment_weather = runtime_weather_preset(
            static_cast<RuntimeWeatherPreset>(*environment_profile.weather_preset)
        );
        weather_frame = make_runtime_weather_frame(
            RuntimeWeatherTransition{
                .from = environment_weather, .to = environment_weather, .start_ticks = 0U,
                .duration_ticks = 0U, .enabled = false,
            },
            world.world_clock()
        );
    }
    bool moon_phase_overridden = false;
    RuntimeCelestialFrame celestial{};
    RuntimeMoonlightFrame moonlight{};
    if (state_->environment_debug != nullptr && state_->environment_debug->active()) {
        const auto env_eval = state_->environment_debug->evaluate(
            state_->astronomy_settings,
            world.world_clock().ticks,
            weather_frame.state,
            camera_world_height_m,
            state_->weather_sim_settings,
            base_weather_source,
            base_weather_source == RuntimeWeatherSource::simulation
        );
        celestial = env_eval.celestial;
        moonlight = env_eval.moonlight;
        moon_phase_overridden = env_eval.snapshot.moon_phase_override;
        state_->last_environment_snapshot = env_eval.snapshot;
        state_->cached_weather_sim = env_eval.weather_sim;
        state_->cached_weather_sim_unix = env_eval.snapshot.unix_seconds;
        state_->cached_weather_sim_valid = true;
        state_->last_weather_source = env_eval.snapshot.weather_source;
        if (env_eval.weather_overridden || base_weather_source == RuntimeWeatherSource::simulation) {
            RuntimeWeatherTransition effective_transition{
                .from = env_eval.weather,
                .to = env_eval.weather,
                .start_ticks = 0U,
                .duration_ticks = 0U,
                .enabled = false,
            };
            weather_frame = make_runtime_weather_frame(effective_transition, world.world_clock());
        }
    } else {
        const double effective_unix = state_->astronomy_settings.epoch_unix_seconds +
            static_cast<double>(world.world_clock().ticks) /
                static_cast<double>(world::world_ticks_per_second);
        // Re-evaluate the deterministic weather simulation at most 4 Hz at 1x speed
        // (and immediately when settings change or time jumps).
        if (!state_->cached_weather_sim_valid ||
            std::abs(effective_unix - state_->cached_weather_sim_unix) >= 0.25) {
            state_->cached_weather_sim = evaluate_runtime_weather_sim_at_unix_seconds(
                effective_unix, state_->astronomy_settings, state_->weather_sim_settings
            );
            state_->cached_weather_sim_unix = effective_unix;
            state_->cached_weather_sim_valid = true;
        }
        if (base_weather_source == RuntimeWeatherSource::simulation &&
            state_->weather_sim_settings.enabled) {
            RuntimeWeatherTransition sim_transition{
                .from = state_->cached_weather_sim.weather,
                .to = state_->cached_weather_sim.weather,
                .start_ticks = 0U,
                .duration_ticks = 0U,
                .enabled = false,
            };
            weather_frame = make_runtime_weather_frame(sim_transition, world.world_clock());
        }
        state_->last_weather_source = base_weather_source;
        celestial = evaluate_runtime_celestial_frame(
            world.world_clock().ticks, state_->astronomy_settings, camera_world_height_m
        );
        RuntimeAtmosphereSettings moon_atmo_settings;
        moon_atmo_settings.planetary_radius_m =
            static_cast<float>(state_->astronomy_settings.planetary_radius_m);
        moon_atmo_settings.rayleigh_scale_height_m =
            static_cast<float>(state_->astronomy_settings.atmospheric_scale_height_m);
        moonlight = evaluate_runtime_moonlight(
            celestial,
            runtime_atmosphere_horizon_dip(camera_world_height_m, moon_atmo_settings),
            weather_frame.direct_sun_transmittance,
            weather_frame.sky_ambient_factor
        );
        float max_cov = 0.0F;
        for (const auto& layer : weather_frame.state.layers) {
            max_cov = std::max(max_cov, layer.coverage);
        }
        state_->last_environment_snapshot = RuntimeEnvironmentDebugSnapshot{
            .active = false,
            .paused = false,
            .unix_seconds = effective_unix,
            .utc_iso8601 = format_iso8601_utc(effective_unix),
            .time_of_day_hours = unix_seconds_to_utc(effective_unix).time_of_day_hours(),
            .time_scale = 1.0,
            .cycle_24h_period_seconds = 0.0,
            .sun_direction = celestial.sun_direction,
            .moon_phase = celestial.moon_phase,
            .moon_illumination = celestial.moon_illumination,
            .moon_direct_intensity = moonlight.direct_intensity,
            .moon_ambient_intensity = moonlight.ambient_intensity,
            .moon_direction = celestial.moon_direction,
            .weather_override = false,
            .cloud_coverage = max_cov,
            .precipitation_mm_h = weather_frame.state.precipitation_mm_h,
            .turbidity = weather_frame.state.turbidity,
            .weather_source = base_weather_source,
            .weather_sim_seed = state_->weather_sim_settings.seed,
            .weather_sim_coastal_factor = state_->cached_weather_sim.effective_coastal_factor,
            .weather_regime = state_->cached_weather_sim.regime,
            .temperature_c = state_->cached_weather_sim.temperature_c,
            .relative_humidity = state_->cached_weather_sim.relative_humidity,
            .pressure_hpa = state_->cached_weather_sim.pressure_hpa,
            .wind_speed_m_s = state_->cached_weather_sim.wind_speed_m_s,
            .wind_direction_deg = state_->cached_weather_sim.wind_direction_deg,
            .visibility_m = state_->cached_weather_sim.visibility_m,
            .fog_density = state_->cached_weather_sim.fog_density,
            .surface_wetness = state_->cached_weather_sim.surface_wetness,
        };
    }

    // Publish one shared Reality Matrix frame after the existing weather-source
    // and debug-override precedence has been resolved. All downstream render
    // consumers now receive the same celestial/weather/lighting snapshot.
    RuntimeWeatherSimState resolved_meteorology = state_->cached_weather_sim;
    resolved_meteorology.weather = weather_frame.state;
    RuntimeRealityMatrixInput reality_input{};
    reality_input.clock = world.world_clock();
    reality_input.astronomy = state_->astronomy_settings;
    reality_input.weather = state_->weather_sim_settings;
    reality_input.quality = state_->visual_quality.tier;
    reality_input.atmosphere.planet_radius_m = static_cast<float>(
        state_->astronomy_settings.planetary_radius_m
    );
    reality_input.atmosphere.rayleigh_scale_height_m = static_cast<float>(
        state_->astronomy_settings.atmospheric_scale_height_m
    );
    reality_input.observer_altitude_m = camera_world_height_m;
    reality_input.artificial_light_sources =
        std::span<const RuntimeArtificialLightSource>(state_->artificial_light_sources);
    reality_input.celestial_override = celestial;
    reality_input.meteorology_override = resolved_meteorology;
    reality_input.weather_state_override = weather_frame.state;
    RuntimeRealityMatrixFrame reality_matrix =
        evaluate_runtime_reality_matrix(reality_input);
    if (reality_matrix.valid) {
        const auto latitude_cell = static_cast<std::uint32_t>(std::clamp(
            static_cast<int>(std::floor(
                (state_->astronomy_settings.observer_latitude_degrees + 90.0) * 2.0
            )), 0, 359
        ));
        const auto longitude_cell = static_cast<std::uint32_t>(std::clamp(
            static_cast<int>(std::floor(
                (state_->astronomy_settings.observer_longitude_degrees + 180.0) * 2.0
            )), 0, 719
        ));
        const std::uint64_t surface_region_key =
            (static_cast<std::uint64_t>(latitude_cell) << 32U) |
            static_cast<std::uint64_t>(longitude_cell);
        auto& regional_surface_state =
            state_->surface_states_by_region[surface_region_key];
        advance_runtime_surface_state(
            regional_surface_state,
            world.world_clock().ticks,
            reality_matrix.meteorology,
            reality_matrix.surface
        );
        // Bound persistent regional state. Evict the least recently advanced
        // cell deterministically, using the packed geocell key as tie-breaker.
        if (state_->surface_states_by_region.size() > 4'096U) {
            auto eviction = state_->surface_states_by_region.end();
            for (auto it = state_->surface_states_by_region.begin();
                it != state_->surface_states_by_region.end(); ++it) {
                if (it->first == surface_region_key) continue;
                if (eviction == state_->surface_states_by_region.end() ||
                    it->second.last_world_ticks < eviction->second.last_world_ticks ||
                    (it->second.last_world_ticks == eviction->second.last_world_ticks &&
                     it->first < eviction->first)) {
                    eviction = it;
                }
            }
            if (eviction != state_->surface_states_by_region.end()) {
                state_->surface_states_by_region.erase(eviction);
            }
        }
        state_->previous_reality_matrix = state_->last_reality_matrix;
        state_->last_reality_matrix = reality_matrix;
        celestial = reality_matrix.celestial;
        weather_frame = reality_matrix.weather;
        moonlight = reality_matrix.moonlight;
    }
    state_->last_moonlight = moonlight;

    // Clouds follow the effective weather only. An authored sky panorama never
    // drops clouds by itself; only weather with no visible cloud coverage does.
    const bool volumetric_clouds_active =
        cloud_quality.raymarch &&
        runtime_weather_has_visible_clouds(weather_frame.state);
    state_->volumetric_clouds_active_last_frame = volumetric_clouds_active;
    auto runtime_lights = authored_lights;
    const bool has_authored_directional = std::ranges::any_of(runtime_lights,
        [](const RuntimeLight& light) {
            return light.light.enabled && light.light.type == world::LightType::directional &&
                   light.light.intensity > 0.0F;
        });
    // The engine's astronomy simulation owns the sky, sun, and moon. Surface
    // sun/moon directional lighting is suppressed only when the scene authors
    // its own directional light, to avoid double counting.
    if (has_authored_directional) {
        static std::atomic<bool> authored_directional_logged{false};
        if (!authored_directional_logged.exchange(true, std::memory_order_relaxed)) {
            core::log(
                core::LogLevel::warning,
                "VICE Runtime: scene authored a directional light; suppressing engine "
                "celestial sun/moon directional light on surfaces to avoid double counting. "
                "Prefer the engine's celestial simulation light."
            );
        }
    } else {
        RuntimeAtmosphereSettings planetary_atmosphere_settings;
        planetary_atmosphere_settings.planetary_radius_m =
            static_cast<float>(state_->astronomy_settings.planetary_radius_m);
        planetary_atmosphere_settings.rayleigh_scale_height_m =
            static_cast<float>(state_->astronomy_settings.atmospheric_scale_height_m);
        const float solar_horizon = std::sin(runtime_atmosphere_horizon_dip(
            camera_world_height_m, planetary_atmosphere_settings
        ));
        const bool sun_above_planet_horizon = celestial.sun_direction.y + solar_horizon > 0.0F;
        std::vector<RuntimeLight> celestial_lights;
        if (sun_above_planet_horizon) {
            celestial_lights.push_back(RuntimeLight{
                .light = world::Light{
                    .type = world::LightType::directional,
                    .color = {1.0F, 0.952381F, 0.880952F},
                    .intensity = celestial_surface_sun_intensity,
                    .range = 0.0F,
                    .enabled = true,
                },
                .direction = {
                    -celestial.sun_direction.x,
                    -celestial.sun_direction.y,
                    -celestial.sun_direction.z,
                },
            });
        } else if (moonlight.active) {
            celestial_lights.push_back(RuntimeLight{
                .light = world::Light{
                    .type = world::LightType::directional,
                    .color = {moonlight.color.x, moonlight.color.y, moonlight.color.z},
                    .intensity = moonlight.direct_intensity,
                    .range = 0.0F,
                    .enabled = true,
                },
                .direction = {
                    -moonlight.direction.x,
                    -moonlight.direction.y,
                    -moonlight.direction.z,
                },
            });
        } else {
            celestial_lights.push_back(RuntimeLight{
                .light = world::Light{
                    .type = world::LightType::directional,
                    .color = {1.0F, 0.952381F, 0.880952F},
                    .intensity = 4.2F,
                    .range = 0.0F,
                    .enabled = false,
                },
                .direction = {
                    -celestial.sun_direction.x,
                    -celestial.sun_direction.y,
                    -celestial.sun_direction.z,
                },
            });
        }
        // Slot 0 is reserved for the engine celestial directional light so a
        // scene that already fills max_runtime_lights with local lights can
        // never push the sun or moon out of the packed light array.
        if (!celestial_lights.empty()) {
            if (runtime_lights.size() >= max_runtime_lights) {
                runtime_lights.resize(max_runtime_lights - 1U);
            }
            runtime_lights.insert(runtime_lights.begin(), celestial_lights.front());
        }
    }

    // Shadow rebuild: the shadow setup above only saw authored lights. When the
    // scene authors no directional light, the engine celestial sun (or the moon
    // at night) is the surface directional light, so it must also drive the
    // shadow cascades. The shadow view records the light index inside
    // runtime_lights, which the shaders compare against to shadow only that light.
    shadow_view = directional_shadow_view(runtime_camera, runtime_lights);
    has_masked_shadow_casters = shadow_view.has_value() && std::ranges::any_of(
        instances, [&](const RenderMeshInstance& instance) {
            return instance.material && state_->materials.casts_masked_directional_shadows(*instance.material);
        }
    );
    directional_shadow_path = has_masked_shadow_casters ? RuntimeDirectionalShadowPath::cascaded
        : resolve_runtime_directional_shadow_path(
        RuntimeDirectionalShadowMode::automatic,
        state_->device->capabilities().ray_tracing
    );
    const bool use_camera_depth_prepass =
        volumetric_clouds_active ||
        (shadow_view.has_value() && runtime_directional_shadow_requires_depth_prepass(directional_shadow_path)) ||
        detail::runtime_ray_ambient_occlusion_needs_camera_depth_prepass() ||
        detail::runtime_reflection_surface_guide_needs_camera_depth_prepass(state_->device) ||
        detail::runtime_screen_space_reflections_needed_for(*this) ||
        detail::runtime_screen_space_diffuse_gi_needed_for(*this) ||
        (state_->foliage_submission.has_value() && ray_diffuse_gi_settings().enabled);

    auto atmosphere = runtime_atmosphere_frame(authored_lights);
    atmosphere.polarizer_angle_radians = state_->sky_polarizer_angle_radians;
    atmosphere.polarizer_strength = state_->sky_polarizer_strength;
    const RuntimeCloudWeatherSettings weather_cloud_settings =
        runtime_cloud_settings_from_weather_state(weather_frame.state);
    // Integrate wind over WorldClock deltas so wind changes never teleport
    // clouds, for the volumetric layers and the Low tier analytic layer.
    runtime_weather_integrate_wind(
        state_->weather_wind, weather_frame, weather_cloud_settings, world.world_clock().ticks
    );
    const bool weather_jumped = state_->previous_weather_state_valid &&
        runtime_weather_state_jumped(state_->previous_weather_state, weather_frame.state);
    state_->previous_weather_state = weather_frame.state;
    state_->previous_weather_state_valid = true;
    const bool has_planet = state_->planetary_body.has_value() &&
        state_->planetary_body_pose.has_value();
    state_->weather_planet = runtime_weather_planet_frame(
        has_planet,
        has_planet ? state_->planetary_body_pose->center.x : 0.0,
        has_planet ? state_->planetary_body_pose->center.y : 0.0,
        has_planet ? state_->planetary_body_pose->center.z : 0.0,
        has_planet ? state_->planetary_body->equatorial_radius_m : 0.0,
        camera_global_position.x,
        camera_global_position.y,
        camera_global_position.z
    );
    atmosphere.settings.planetary_radius_m = static_cast<float>(state_->astronomy_settings.planetary_radius_m);
    atmosphere.settings.rayleigh_scale_height_m =
        static_cast<float>(state_->astronomy_settings.atmospheric_scale_height_m);
    if (!has_authored_directional) {
        // Preserve the ephemeris for the visible sky even while the direct
        // world-light component is disabled below the local planetary limb.
        atmosphere.sun_direction = celestial.sun_direction;
        atmosphere.sun_color = {1.0F, 0.952381F, 0.880952F};
        atmosphere.sun_intensity = 4.2F;
    }
    // Physical moonlight always feeds the sky, volumetric clouds, and aerial haze.
    atmosphere.moon_direction = moonlight.direction;
    atmosphere.moon_color = moonlight.color;
    atmosphere.moon_direct_intensity = moonlight.direct_intensity;
    atmosphere.moon_ambient_intensity = moonlight.ambient_intensity;
    const auto& artificial_night = state_->last_reality_matrix.night_environment;
    atmosphere.artificial_skyglow_color = {
        artificial_night.skyglow_color_r,
        artificial_night.skyglow_color_g,
        artificial_night.skyglow_color_b
    };
    atmosphere.artificial_skyglow_zenith_nits =
        artificial_night.artificial_skyglow_zenith_nits;
    atmosphere.artificial_ground_illuminance_lux =
        artificial_night.artificial_ground_illuminance_lux;
    // The camera's resolved global environment profile may still specify aerial density.
    if (environment_profile.aerial_density_per_meter)
        atmosphere.settings.aerial_density = *environment_profile.aerial_density_per_meter;
    const float shared_aerosol_scale = std::clamp(
        state_->last_reality_matrix.atmosphere.turbidity / 2.0F,
        0.25F, 4.0F
    );
    atmosphere.settings.mie_strength *= shared_aerosol_scale;
    atmosphere.settings.aerial_density *= shared_aerosol_scale;
    const float camera_altitude_m = static_cast<float>(std::max(
        camera_global_position.y - static_cast<double>(atmosphere.settings.fog_base_height), 0.0
    ));
    const auto& storm_flash = state_->last_reality_matrix.storm;
    if (storm_flash.flash_active && storm_flash.flash_intensity > 0.001F) {
        constexpr float assumed_lightning_cloud_base_m = 7'000.0F;
        const float flash_elevation = std::atan2(
            assumed_lightning_cloud_base_m - camera_altitude_m,
            std::max(storm_flash.strike_distance_m, 50.0F)
        );
        const float horizontal = std::cos(flash_elevation);
        atmosphere.lightning_flash_direction = {
            std::sin(storm_flash.strike_bearing_radians) * horizontal,
            std::sin(flash_elevation),
            -std::cos(storm_flash.strike_bearing_radians) * horizontal
        };
        atmosphere.lightning_flash_intensity = storm_flash.flash_intensity /
            (1.0F + storm_flash.strike_distance_m / 15'000.0F);
    } else {
        atmosphere.lightning_flash_intensity = 0.0F;
    }
    if (!state_->environment.sync_procedural_sky(atmosphere, diagnostics)) {
        return false;
    }
    const auto global_environment = state_->environment.procedural_sky_binding();
    const float sun_altitude_radians = std::asin(std::clamp(
        atmosphere.sun_direction.y, -1.0F, 1.0F
    ));
    const float night_visibility = std::clamp(
        (-sun_altitude_radians - 0.10471976F) / 0.20943952F, 0.0F, 1.0F
    );
    const float night_smooth = night_visibility * night_visibility *
        (3.0F - 2.0F * night_visibility);
    const float atmospheric_density = runtime_atmosphere_density_scale(
        camera_altitude_m, atmosphere.settings
    );
    const auto sun_shadow_quality = runtime_sun_shadow_quality_settings(visual_quality().tier);
    const std::array<double, 2U> analytic_wind_offset{
        state_->weather_wind.analytic_offset_x_m,
        state_->weather_wind.analytic_offset_z_m,
    };
    const auto cloud_shadow_frame = make_runtime_cloud_shadow_frame(
        world.world_clock(),
        atmospheric_density,
        weather_cloud_settings,
        !cloud_quality.raymarch,
        analytic_wind_offset.data()
    );
    if (!state_->atmosphere_luts.update(
            *state_->device,
            state_->weather_planet.radius_m,
            weather_frame.state.turbidity,
            state_->visual_quality.tier,
            state_->weather_planet.spherical,
            diagnostics
        )) {
        return false;
    }
    const PlanetaryAtmosphereGpuResources atmosphere_gpu = state_->atmosphere_luts.current();
    const float space_t = std::clamp((atmospheric_density - 0.001F) / 0.009F, 0.0F, 1.0F);
    const float space_visibility = 1.0F - space_t * space_t * (3.0F - 2.0F * space_t);
    celestial.star_visibility = std::max(night_smooth, space_visibility);
    if (!moon_phase_overridden) {
        const float sun_moon_alignment = std::clamp(
            math::dot(atmosphere.sun_direction, celestial.moon_direction), -1.0F, 1.0F
        );
        celestial.moon_illumination = 0.5F * (1.0F - sun_moon_alignment);
    }
    const auto point_receivers = runtime_visibility_frustum(
        runtime_camera.forward, runtime_camera.up, runtime_camera.camera.vertical_fov_radians,
        runtime_camera.aspect_ratio, runtime_camera.camera.near_plane, runtime_camera.camera.far_plane
    );
    const auto point_shadow_views = runtime_point_shadow_views(
        camera_global_position, runtime_lights, &point_receivers
    );
    auto& reflection_probes = resident_scene.reflection_probes;
    std::erase_if(reflection_probes, [&](const RuntimeReflectionProbe& probe) {
        return !render_diagnostics_.local_reflection_probes ||
            (probe.sky_environment && *probe.sky_environment != sky_profile_id);
    });
    for (const auto& probe : reflection_probes) {
        const auto binding = state_->environment.binding(probe.environment);
        if (!binding.available || binding.scope != render::EnvironmentScope::local_probe) {
            set_diagnostics(diagnostics,
                "Runtime reflection probe references a missing or non-local environment `" +
                probe.environment.value.to_string() + "`.");
            return false;
        }
    }

    // Indexed opaque draws share a frame binding. Supply the nearest resident
    // local volumes and evaluate their influence at the shaded world position.
    std::array<const RuntimeReflectionProbe*, runtime_local_reflection_probe_count> indexed_probes{};
    std::array<detail::RuntimeEnvironmentBinding, runtime_local_reflection_probe_count> indexed_environments{};
    const auto probe_distance_squared = [&](const RuntimeReflectionProbe& probe) {
        const math::Vec3 displacement{
            static_cast<float>(camera_global_position.x - probe.position.x),
            static_cast<float>(camera_global_position.y - probe.position.y),
            static_cast<float>(camera_global_position.z - probe.position.z),
        };
        const auto local = rotate_vector({
            -probe.authored.rotation.x, -probe.authored.rotation.y,
            -probe.authored.rotation.z, probe.authored.rotation.w,
        }, displacement);
        const float x = std::max(0.0F, std::abs(local.x) - probe.probe.half_extents.x * probe.authored.scale.x);
        const float y = std::max(0.0F, std::abs(local.y) - probe.probe.half_extents.y * probe.authored.scale.y);
        const float z = std::max(0.0F, std::abs(local.z) - probe.probe.half_extents.z * probe.authored.scale.z);
        return x * x + y * y + z * z;
    };
    for (const auto& probe : reflection_probes) {
        const auto before = [&](const RuntimeReflectionProbe* other) {
            if (other == nullptr) return true;
            const float distance = probe_distance_squared(probe);
            const float other_distance = probe_distance_squared(*other);
            if (distance != other_distance) return distance < other_distance;
            if (probe.probe.priority != other->probe.priority) return probe.probe.priority > other->probe.priority;
            return std::lexicographical_compare(
                probe.entity.bytes().begin(), probe.entity.bytes().end(),
                other->entity.bytes().begin(), other->entity.bytes().end()
            );
        };
        const auto insertion = std::find_if(indexed_probes.begin(), indexed_probes.end(), before);
        if (insertion == indexed_probes.end()) continue;
        std::move_backward(insertion, indexed_probes.end() - 1, indexed_probes.end());
        *insertion = &probe;
    }
    for (std::size_t index = 0; index < indexed_probes.size(); ++index) {
        if (indexed_probes[index]) indexed_environments[index] = state_->environment.binding(indexed_probes[index]->environment);
    }

    auto commands = state_->device->create_command_list();
    if (!commands) {
        set_diagnostics(diagnostics, "VICE Runtime could not create scene commands.");
        return false;
    }

    // Render alpha-blended surfaces after opaque surfaces. They share the opaque
    // depth buffer and are excluded from the opaque shadow, ray and motion passes.
    const auto transparent = std::stable_partition(
        instances.begin(), instances.end(), [&](const RenderMeshInstance& instance) {
            if (!instance.material) return true;
            const auto* material = state_->materials.catalog().find(*instance.material);
            return !render::render_material_uses_alpha_blending(material->asset.version);
        });
    const auto sort_depth = [&](const RenderMeshInstance& instance) {
        const auto& position = instance.spatial.global_position;
        return (position.x - camera_global_position.x) * runtime_camera.forward.x +
               (position.y - camera_global_position.y) * runtime_camera.forward.y +
               (position.z - camera_global_position.z) * runtime_camera.forward.z;
    };
    const auto opaque_count = static_cast<std::size_t>(transparent - instances.begin());
    if (render_diagnostics_.blended_surfaces) {
        std::stable_sort(transparent, instances.end(), [&](const auto& left, const auto& right) {
            return sort_depth(left) > sort_depth(right);
        });
    } else {
        instances.erase(transparent, instances.end());
    }
    const auto prepare_start = Clock::now();
    frame_profile_.residency_seconds = elapsed(residency_start, prepare_start);
    frame_profile_.geometry_bytes = resource_residency.geometry.resident_bytes;
    frame_profile_.texture_bytes = state_->materials.resident_texture_bytes();
    frame_profile_.geometry_resources = resource_residency.geometry.resources.size();
    frame_profile_.texture_resources = resource_residency.textures.resources.size();

    const auto opaque_instances = std::span{instances}.first(opaque_count);

    if (render_diagnostics_.build_ray_scene) {
        auto ray_tracing_plan = build_runtime_ray_tracing_scene_plan(
            opaque_instances,
            state_->catalog.records(),
            camera_global_position
        );
        if (!ray_tracing_plan) {
            set_diagnostics(diagnostics, ray_tracing_plan.diagnostics);
            return false;
        }

        // Bake the exact current Reality Matrix deformation and selected LOD
        // geometry into one camera-relative BLAS. The TLAS instance is identity
        // because positions are already in the ray scene's camera-relative frame.
        if (state_->foliage_submission.has_value() &&
            state_->device->capabilities().ray_tracing) {
            const auto& foliage = *state_->foliage_submission;
            const RuntimeFoliageRenderDesc foliage_desc{
                .vertices = foliage.vertices,
                .indices = foliage.indices,
                .medium_detail_vertices = foliage.medium_detail_vertices,
                .medium_detail_indices = foliage.medium_detail_indices,
                .low_detail_vertices = foliage.low_detail_vertices,
                .low_detail_indices = foliage.low_detail_indices,
                .plants = foliage.plants,
                .lod_settings = foliage.lod_settings,
                .clip_from_world = foliage.clip_from_world,
                .previous_clip_from_world = foliage.previous_clip_from_world,
                .camera_position_world = foliage.camera_position_world,
                .material = foliage.material,
            };
            const auto foliage_geometry = build_runtime_foliage_ray_tracing_geometry(
                state_->last_reality_matrix, foliage_desc
            );
            if (!foliage_geometry) {
                set_diagnostics(
                    diagnostics,
                    "VICE Runtime could not build deformed foliage ray geometry: " +
                        foliage_geometry.diagnostics
                );
                return false;
            }
            if (!foliage_geometry.positions.empty() && !foliage_geometry.indices.empty()) {
                const auto vertex_bytes = std::as_bytes(
                    std::span<const math::Vec3>{foliage_geometry.positions}
                );
                const auto index_bytes = std::as_bytes(
                    std::span<const std::uint32_t>{foliage_geometry.indices}
                );
                const auto ensure_foliage_buffer = [&](std::unique_ptr<render::Buffer>& buffer,
                                                       const std::uint64_t required_size,
                                                       const render::BufferUsage usage,
                                                       const char* const debug_name) {
                    if (buffer == nullptr || buffer->size() < required_size) {
                        render::BufferDesc desc{
                            .size = required_size,
                            .usage = usage,
                            .memory = render::MemoryLocation::cpu_to_gpu,
                            .debug_name = debug_name,
                        };
                        auto replacement = state_->device->create_buffer(desc);
                        if (!replacement) return false;
                        buffer = std::move(replacement);
                    }
                    return true;
                };
                if (!ensure_foliage_buffer(
                        state_->foliage_ray_vertices, vertex_bytes.size(),
                        render::BufferUsage::vertex, "VICE deformed foliage ray vertices"
                    ) ||
                    !ensure_foliage_buffer(
                        state_->foliage_ray_indices, index_bytes.size(),
                        render::BufferUsage::index, "VICE deformed foliage ray indices"
                    ) ||
                    !state_->foliage_ray_vertices->write(0U, vertex_bytes) ||
                    !state_->foliage_ray_indices->write(0U, index_bytes)) {
                    set_diagnostics(diagnostics, "VICE Runtime could not upload deformed foliage ray geometry.");
                    return false;
                }
                if (foliage_geometry.positions.size() > std::numeric_limits<std::uint32_t>::max() ||
                    foliage_geometry.indices.size() > std::numeric_limits<std::uint32_t>::max()) {
                    set_diagnostics(diagnostics, "VICE Runtime foliage ray geometry exceeds the BLAS index range.");
                    return false;
                }
                RuntimeRayTracingBlasKey foliage_key{
                    .mesh = state_->foliage_ray_mesh_resource,
                    .stable_id = state_->foliage_ray_mesh_resource.value.bytes(),
                    .source_fingerprint = foliage_geometry.source_fingerprint,
                    .vertex_count = static_cast<std::uint32_t>(foliage_geometry.positions.size()),
                    .index_count = static_cast<std::uint32_t>(foliage_geometry.indices.size()),
                };
                const std::uint32_t foliage_blas_index =
                    static_cast<std::uint32_t>(ray_tracing_plan.blases.size());
                ray_tracing_plan.blases.push_back(RuntimeRayTracingBlasPlan{.key = foliage_key});
                std::uint32_t foliage_instance_id = render::acceleration_structure_instance_id_max;
                const auto instance_id_used = [&](const std::uint32_t candidate) {
                    return std::ranges::any_of(ray_tracing_plan.instances, [&](const auto& instance) {
                        return instance.instance_id == candidate;
                    });
                };
                while (instance_id_used(foliage_instance_id)) {
                    if (foliage_instance_id == 0U) {
                        set_diagnostics(diagnostics, "VICE Runtime exhausted ray-scene instance IDs for foliage.");
                        return false;
                    }
                    --foliage_instance_id;
                }
                ray_tracing_plan.instances.push_back(RuntimeRayTracingInstancePlan{
                    .entity = state_->foliage_ray_entity,
                    .instance_id = foliage_instance_id,
                    .blas_index = foliage_blas_index,
                    .mask = render::acceleration_structure_instance_mask_max,
                });
                // The diffuse-GI hit shader deliberately treats this unmapped
                // scene index as an opaque occluder; foliage remains a receiver
                // through the camera depth + octahedral normal guide passes.
                ray_tracing_plan.scene_instance_indices.push_back(
                    runtime_ray_tracing_invalid_scene_instance
                );
            }
        }

        const auto ray_tracing_execution = state_->ray_tracing_scene.execute_synchronous_frame(
            *state_->device,
            *commands,
            ray_tracing_plan,
            [&](const RuntimeRayTracingBlasKey& key)
                -> std::optional<RuntimeRayTracingGeometryBinding> {
                if (key.mesh == state_->foliage_ray_mesh_resource) {
                    if (!state_->foliage_ray_vertices || !state_->foliage_ray_indices) {
                        return std::nullopt;
                    }
                    return RuntimeRayTracingGeometryBinding{
                        .vertex_buffer = state_->foliage_ray_vertices.get(),
                        .vertex_offset = 0U,
                        .vertex_stride = static_cast<std::uint32_t>(sizeof(math::Vec3)),
                        .vertex_format = render::VertexFormat::float32x3,
                        .index_buffer = state_->foliage_ray_indices.get(),
                        .index_offset = 0U,
                        .index_format = render::IndexFormat::uint32,
                        .opaque = true,
                        .bind_mesh_fingerprint = 1U,
                    };
                }
                const auto found = state_->meshes.find(key.mesh);
                if (found == state_->meshes.end() || !found->second.vertices || !found->second.indices) {
                    return std::nullopt;
                }
                const auto skin = state_->skinning.find(key.mesh);
                return RuntimeRayTracingGeometryBinding{
                    .vertex_buffer = found->second.vertices.get(),
                    .vertex_offset = 0U,
                    .vertex_stride = static_cast<std::uint32_t>(sizeof(render::MeshVertex)),
                    .vertex_format = render::VertexFormat::float32x3,
                    .index_buffer = found->second.indices.get(),
                    .index_offset = 0U,
                    .index_format = render::IndexFormat::uint32,
                    .opaque = true,
                    .bind_mesh_fingerprint = skin ? skin->bind_mesh_fingerprint : 0U,
                };
            }
        );
        if (!ray_tracing_execution) {
            set_diagnostics(diagnostics, ray_tracing_execution.diagnostics);
            return false;
        }
        state_->ray_tracing_counters = ray_tracing_execution.counters;
    } else {
        state_->ray_tracing_counters = {};
    }

    if (instances.size() > std::numeric_limits<std::uint32_t>::max()) {
        set_diagnostics(diagnostics, "Runtime scene instance count exceeds the GPU visibility contract.");
        return false;
    }
    const auto visibility_frustum = runtime_visibility_frustum(
        runtime_camera.forward,
        runtime_camera.up,
        runtime_camera.camera.vertical_fov_radians,
        runtime_camera.aspect_ratio,
        runtime_camera.camera.near_plane,
        runtime_camera.camera.far_plane
    );
    if (!valid(visibility_frustum)) {
        set_diagnostics(diagnostics, "VICE Runtime could not build the camera visibility frustum.");
        return false;
    }
    std::vector<std::uint8_t> primary_hidden(local_viewer ? instances.size() : 0u,0u);
    const auto hidden=[&](std::size_t index) { return !primary_hidden.empty() && primary_hidden[index]; };
    std::vector<RuntimeVisibilitySphere> visibility_spheres;
    visibility_spheres.reserve(instances.size());
    for (std::size_t instance_index = 0U; instance_index < instances.size(); ++instance_index) {
        const auto& instance = instances[instance_index];
        const auto& mesh = state_->meshes.at(instance.mesh);
        const auto sphere = runtime_transform_bounding_sphere(
            mesh.bounds,
            runtime_model_matrix_relative_to(instance, camera_global_position)
        );
        if (!valid(sphere)) {
            set_diagnostics(diagnostics, "VICE Runtime produced an invalid mesh visibility sphere.");
            return false;
        }
        if (local_viewer) {
            std::optional<world::RigPart> rig;
            if (instance.entity!=*local_viewer) {
                if (const auto mesh_owner=world.find(instance.entity)) rig=world.rig_part(*mesh_owner);
                // Ephemeral rigid-node cosmetics use the exact projected
                // readback for local-camera self-visibility only. Never
                // invent or modify a physical World rig-part binding.
                if(!rig&&resident_scene.presentation_proxy_receipt){
                    const auto& receipt=*resident_scene.presentation_proxy_receipt;
                    for(std::size_t i=0;i<receipt.count;++i){
                        const auto& v=receipt.entries[i];
                        if(v.entity==instance.entity&&v.status==ProxyRenderStatus::listed&&!v.visual_attachment_root.is_nil()){
                            rig=world::RigPart{v.visual_attachment_root,v.node};break;
                        }
                    }
                }
            }
            // Only the local viewer or its near rig parts may be omitted.
            primary_hidden[instance_index]=primary_local_view_hides(*local_viewer,instance.entity,rig,
                std::hypot(sphere.center.x,sphere.center.y,sphere.center.z),sphere.radius) ? 1U : 0U;
        }
        visibility_spheres.push_back(RuntimeVisibilitySphere{
            .center = sphere.center,
            .radius = sphere.radius,
            .instance_index = static_cast<std::uint32_t>(instance_index),
        });
    }
    if (!state_->visibility.cull_primary(
            *commands,
            visibility_spheres,
            visibility_frustum,
            primary_hidden,
            diagnostics
        )) {
        return false;
    }

    RuntimeVisibilityGpuResult camera_visibility = state_->visibility.result();
    const bool use_hiz_occlusion = !instances.empty() && hiz_previous_depth != nullptr &&
        state_->hiz_history.usable(
            runtime_camera.entity,
            camera_global_position,
            runtime_camera.forward,
            runtime_camera.up,
            runtime_camera.camera,
            runtime_camera.aspect_ratio,
            instances
        );
    if (use_hiz_occlusion) {
        if (!state_->hiz_pyramid.build(*commands, *hiz_previous_depth, diagnostics)) {
            return false;
        }

        const auto& previous_camera = state_->hiz_history.camera();
        std::vector<RuntimeVisibilitySphere> previous_visibility_spheres;
        previous_visibility_spheres.reserve(instances.size());
        for (std::size_t instance_index = 0U; instance_index < instances.size(); ++instance_index) {
            const auto& instance = instances[instance_index];
            const auto& mesh = state_->meshes.at(instance.mesh);
            const auto sphere = runtime_transform_bounding_sphere(
                mesh.bounds,
                runtime_model_matrix_relative_to(instance, previous_camera.global_position)
            );
            if (!valid(sphere)) {
                set_diagnostics(
                    diagnostics,
                    "VICE Runtime produced an invalid previous-camera Hi-Z visibility sphere."
                );
                return false;
            }
            previous_visibility_spheres.push_back(RuntimeVisibilitySphere{
                .center = sphere.center,
                .radius = sphere.radius,
                .instance_index = static_cast<std::uint32_t>(instance_index),
            });
        }

        if (!state_->hiz_occlusion.cull(
                *commands,
                camera_visibility,
                previous_visibility_spheres,
                previous_camera.camera_relative_view_projection,
                previous_camera.near_plane,
                previous_camera.far_plane,
                state_->hiz_pyramid,
                0.001F,
                diagnostics
            )) {
            return false;
        }
        camera_visibility = state_->hiz_occlusion.result();
    }

    std::vector<std::uint8_t> gpu_cluster_default_eligible(instances.size(), 0U);
    std::vector<std::uint8_t> gpu_cluster_pbr_eligible(instances.size(), 0U);
    std::vector<std::uint8_t> gpu_cluster_eligible(instances.size(), 0U);
    // Metal encodes each meshlet batch as a separate indirect draw, including
    // empty batches. Keep large meshes on the existing whole-mesh GPU path.
    constexpr std::uint32_t metal_meshlet_batch_limit = 64U;
    const bool metal = state_->device->backend() == render::Backend::metal;
    for (std::size_t instance_index = 0U; instance_index < instances.size(); ++instance_index) {
        const auto& instance = instances[instance_index];
        if (hidden(instance_index)) continue;
        // Meshlet bounds are authored in the bind pose. Whole-mesh bounds are
        // refreshed by CPU skinning above; static per-cluster spheres are not.
        // Use current whole-mesh visibility until deformed cluster bounds exist.
        if (state_->skinning.find(instance.mesh)) continue;
        const auto mesh_index = state_->gpu_meshlet_plan.mesh_index(instance.mesh);
        if (!mesh_index.has_value() || *mesh_index >= state_->gpu_meshlet_plan.meshes.size()) {
            set_diagnostics(diagnostics, "Runtime cluster submission could not resolve a mesh table index.");
            return false;
        }
        const auto meshlet_count = state_->gpu_meshlet_plan.meshes[*mesh_index].meshlet_count;
        if (meshlet_count == 0U || (metal && meshlet_count > metal_meshlet_batch_limit)) continue;
        if (!instance.material.has_value()) {
            gpu_cluster_default_eligible[instance_index] = 1U;
            gpu_cluster_eligible[instance_index] = 1U;
            continue;
        }
        const auto* const material = state_->materials.catalog().find(*instance.material);
        if (material != nullptr && render::render_material_uses_gpu_scene_pbr(material->asset.version)) {
            gpu_cluster_pbr_eligible[instance_index] = 1U;
            gpu_cluster_eligible[instance_index] = 1U;
        }
    }
    const auto gpu_cluster_candidate_build = build_runtime_gpu_cluster_candidate_plan(
        instances,
        state_->gpu_meshlet_plan,
        gpu_cluster_eligible
    );
    if (!gpu_cluster_candidate_build) {
        set_diagnostics(diagnostics, gpu_cluster_candidate_build.diagnostics);
        return false;
    }
    const auto& gpu_cluster_candidates = gpu_cluster_candidate_build.plan;
    frame_profile_.resident_instances = instances.size();
    frame_profile_.cluster_candidates = gpu_cluster_candidates.candidates.size();
    if (profile_visibility_) {
        frame_profile_.virtual_instances_sampled = true;
        frame_profile_.virtual_instances = static_cast<std::size_t>(std::ranges::count_if(
            instances, [&](const RenderMeshInstance& instance) {
                const auto* record = state_->catalog.find(instance.mesh);
                return record && record->runtime_generated && !state_->skinning.find(instance.mesh);
            }));
    }
    frame_profile_.hiz_used = use_hiz_occlusion;

    const auto gpu_cluster_default_build = build_runtime_gpu_cluster_batch_plan(
        gpu_cluster_candidates,
        state_->gpu_meshlet_plan,
        gpu_cluster_default_eligible
    );
    const auto gpu_cluster_pbr_build = build_runtime_gpu_cluster_batch_plan(
        gpu_cluster_candidates,
        state_->gpu_meshlet_plan,
        gpu_cluster_pbr_eligible
    );
    if (!gpu_cluster_default_build || !gpu_cluster_pbr_build) {
        set_diagnostics(
            diagnostics,
            !gpu_cluster_default_build
                ? gpu_cluster_default_build.diagnostics
                : gpu_cluster_pbr_build.diagnostics
        );
        return false;
    }
    const auto& gpu_cluster_default_plan = gpu_cluster_default_build.plan;
    const auto& gpu_cluster_pbr_plan = gpu_cluster_pbr_build.plan;

    std::vector<math::Mat4> gpu_instance_models;
    gpu_instance_models.reserve(instances.size());
    std::vector<math::Mat4> gpu_cluster_models;
    gpu_cluster_models.reserve(instances.size());
    std::vector<std::uint32_t> gpu_batch_assignments(
        instances.size(), runtime_gpu_draw_batch_unassigned
    );
    std::vector<RuntimeGpuDrawBatch> gpu_default_batches;
    std::vector<world::ResourceId> gpu_default_batch_meshes;
    std::unordered_map<world::ResourceId, std::uint32_t, world::ResourceIdHash> gpu_default_batch_lookup;
    for (std::size_t instance_index = 0U; instance_index < instances.size(); ++instance_index) {
        const auto& instance = instances[instance_index];
        gpu_instance_models.push_back(runtime_model_matrix(instance));
        gpu_cluster_models.push_back(runtime_model_matrix_relative_to(instance, camera_global_position));
        if (instance.material.has_value() || gpu_cluster_default_eligible[instance_index] != 0U) continue;

        auto found = gpu_default_batch_lookup.find(instance.mesh);
        if (found == gpu_default_batch_lookup.end()) {
            const std::uint32_t batch_index = static_cast<std::uint32_t>(gpu_default_batches.size());
            const auto& mesh = state_->meshes.at(instance.mesh);
            gpu_default_batches.push_back(RuntimeGpuDrawBatch{
                .index_count = mesh.index_count,
                .first_index = 0U,
                .vertex_offset = 0,
            });
            gpu_default_batch_meshes.push_back(instance.mesh);
            found = gpu_default_batch_lookup.emplace(instance.mesh, batch_index).first;
        }
        gpu_batch_assignments[instance_index] = found->second;
    }

    const auto gpu_pbr_build = detail::build_runtime_gpu_pbr_batch_plan(
        instances,
        state_->catalog.records(),
        state_->materials.catalog().records()
    );
    if (!gpu_pbr_build) {
        set_diagnostics(diagnostics, gpu_pbr_build.diagnostics);
        return false;
    }
    const bool has_other_shadow_receivers = std::ranges::any_of(
        gpu_pbr_build.plan.instance_batches,
        [](const std::uint32_t batch) { return batch == runtime_gpu_draw_batch_unassigned; }
    );
    auto gpu_pbr_plan = std::move(gpu_pbr_build.plan);
    for (std::size_t instance_index = 0U; instance_index < instances.size(); ++instance_index) {
        if (gpu_cluster_pbr_eligible[instance_index] != 0U) {
            gpu_pbr_plan.instance_batches[instance_index] = runtime_gpu_draw_batch_unassigned;
        }
    }
    const bool has_gpu_pbr_receivers =
        !gpu_pbr_plan.batches.empty() || !gpu_cluster_pbr_plan.batches.empty();
    auto gpu_shadow_build = detail::build_runtime_gpu_shadow_batch_plan(
        opaque_instances,
        state_->catalog.records()
    );
    if (!gpu_shadow_build) {
        set_diagnostics(diagnostics, gpu_shadow_build.diagnostics);
        return false;
    }
    gpu_shadow_build.plan.instance_batches.resize(instances.size(), runtime_gpu_draw_batch_unassigned);
    const auto& gpu_shadow_plan = gpu_shadow_build.plan;

    const auto encode_start = Clock::now();
    frame_profile_.prepare_seconds = elapsed(prepare_start, encode_start);

    RuntimeGpuDrawBatchResult gpu_default_batch_result{};
    RuntimeGpuDrawBatchResult gpu_pbr_batch_result{};
    RuntimeGpuDrawBatchResult gpu_cluster_default_batch_result{};
    RuntimeGpuDrawBatchResult gpu_cluster_pbr_batch_result{};
    RuntimeGpuDrawBatchResult gpu_motion_batch_result{}, gpu_camera_depth_batch_result{};
    RuntimeGpuClusterVisibilityResult gpu_cluster_visibility_result{};
    if (!instances.empty()) {
        if (!state_->gpu_instances.upload(*commands, gpu_instance_models, diagnostics) ||
            !state_->gpu_cluster_instances.upload(*commands, gpu_cluster_models, diagnostics)) {
            return false;
        }
    }
    if (!gpu_cluster_candidates.candidates.empty() &&
        (!gpu_cluster_default_plan.batches.empty() || !gpu_cluster_pbr_plan.batches.empty())) {
        if (!state_->gpu_cluster_visibility.cull(
                *commands,
                gpu_cluster_candidates.candidates,
                camera_visibility,
                state_->gpu_meshlet_table.result(),
                state_->gpu_cluster_instances.result(),
                visibility_frustum,
                diagnostics
            )) {
            return false;
        }
        gpu_cluster_visibility_result = state_->gpu_cluster_visibility.result();
    }
    if (!gpu_shadow_plan.batches.empty()) {
        const auto gpu_previous_build = detail::build_runtime_gpu_previous_models(
            instances,
            gpu_instance_models,
            state_->previous_models,
            temporal_frame.history_valid
        );
        if (!gpu_previous_build) {
            set_diagnostics(diagnostics, gpu_previous_build.diagnostics);
            return false;
        }
        if (!state_->gpu_previous_instances.upload(
                *commands, gpu_previous_build.models, diagnostics
            ) || !state_->gpu_motion_draw_batches.build(
                *commands,
                camera_visibility,
                gpu_shadow_plan.instance_batches,
                gpu_shadow_plan.batches,
                diagnostics
            )) {
            return false;
        }
        const MotionConstants motion_frame{
            .current_view_projection = temporal_frame.current_view_projection,
            .previous_view_projection = temporal_frame.previous_view_projection,
        };
        if (!state_->gpu_motion_frame->write(
                0U, std::as_bytes(std::span{&motion_frame, 1})
            )) {
            set_diagnostics(diagnostics, "VICE Runtime could not update GPU motion-vector frame constants.");
            return false;
        }
        gpu_motion_batch_result = state_->gpu_motion_draw_batches.result();
    }
    if(use_camera_depth_prepass && !gpu_shadow_plan.batches.empty()) {
        auto assignments=gpu_shadow_plan.instance_batches;
        // Material surfaces provide their own matching vertex program below.
        for (std::size_t i = 0U; i < instances.size(); ++i) {
            if (instances[i].material) assignments[i] = runtime_gpu_draw_batch_unassigned;
        }
        if(!state_->gpu_camera_depth_draw_batches.build(*commands,camera_visibility,assignments,gpu_shadow_plan.batches,diagnostics)) return false;
        gpu_camera_depth_batch_result=state_->gpu_camera_depth_draw_batches.result();
    }
    if (!gpu_default_batches.empty()) {
        if (!state_->gpu_draw_batches.build(
                *commands,
                camera_visibility,
                gpu_batch_assignments,
                gpu_default_batches,
                diagnostics
            )) {
            return false;
        }
        const GpuDefaultFrame gpu_frame{.view_projection = view_projection};
        if (!state_->gpu_default_frame->write(
                0U, std::as_bytes(std::span{&gpu_frame, 1})
            )) {
            set_diagnostics(diagnostics, "VICE Runtime could not update GPU default frame constants.");
            return false;
        }
        gpu_default_batch_result = state_->gpu_draw_batches.result();
    }
    if (!gpu_cluster_default_plan.batches.empty()) {
        if (!state_->gpu_cluster_default_draw_batches.build(
                *commands,
                gpu_cluster_visibility_result.visibility,
                gpu_cluster_default_plan.candidate_batches,
                gpu_cluster_default_plan.batches,
                diagnostics
            ) || !state_->gpu_cluster_default_instances.remap(
                *commands,
                state_->gpu_cluster_default_draw_batches.result(),
                gpu_cluster_visibility_result,
                diagnostics
            )) {
            return false;
        }
        const GpuDefaultFrame gpu_frame{.view_projection = view_projection};
        if (!state_->gpu_default_frame->write(
                0U, std::as_bytes(std::span{&gpu_frame, 1})
            )) {
            set_diagnostics(diagnostics, "VICE Runtime could not update GPU default cluster frame constants.");
            return false;
        }
        gpu_cluster_default_batch_result = state_->gpu_cluster_default_draw_batches.result();
    }
    if (state_->gpu_pbr_frame != nullptr) {
        GpuPbrSceneConstants gpu_pbr_constants = make_gpu_pbr_scene_constants(
            view_projection,
            runtime_camera,
            runtime_lights,
            shadow_view,
            point_shadow_views,
            atmosphere,
            global_environment
        );
        const std::array local_metadata{
            gpu_pbr_constants.environment_secondary_metadata,
            gpu_pbr_constants.environment_tertiary_metadata,
        };
        for (std::size_t index = 0; index < indexed_probes.size(); ++index) {
            const auto* probe = indexed_probes[index];
            if (!probe) continue;
            const auto& binding = indexed_environments[index];
            float* metadata = local_metadata[index];
            metadata[0] = binding.intensity;
            metadata[1] = binding.rotation_radians;
            metadata[2] = binding.max_specular_lod;
            metadata[3] = probe->probe.blend_distance;
            auto& space = gpu_pbr_constants.environment_projections[index + 1U];
            const auto& rotation = probe->authored.rotation;
            const auto inverse = math::rotation({-rotation.x, -rotation.y, -rotation.z, rotation.w});
            const auto offset = math::translation({
                static_cast<float>(camera_global_position.x - probe->position.x),
                static_cast<float>(camera_global_position.y - probe->position.y),
                static_cast<float>(camera_global_position.z - probe->position.z),
            });
            space.probe_from_model = math::multiply(inverse, offset);
            space.half_extents_enabled[0] = probe->probe.half_extents.x * probe->authored.scale.x;
            space.half_extents_enabled[1] = probe->probe.half_extents.y * probe->authored.scale.y;
            space.half_extents_enabled[2] = probe->probe.half_extents.z * probe->authored.scale.z;
            space.half_extents_enabled[3] = 1.0F;
            space.rotation[0] = rotation.x;
            space.rotation[1] = rotation.y;
            space.rotation[2] = rotation.z;
            space.rotation[3] = rotation.w;
        }
        gpu_pbr_constants.ambient_occlusion_metadata[3] = static_cast<float>(lighting_view_);
        gpu_pbr_constants.sun_shadow_parameters[0] = atmosphere.settings.sun_angular_radius;
        gpu_pbr_constants.sun_shadow_parameters[1] = sun_shadow_quality.blocker_search_radius_texels;
        gpu_pbr_constants.sun_shadow_parameters[2] = sun_shadow_quality.maximum_penumbra_radius_texels;
        gpu_pbr_constants.sun_shadow_parameters[3] =
            static_cast<float>(sun_shadow_quality.blocker_search_samples);
        gpu_pbr_constants.sun_shadow_quality_parameters[0] =
            static_cast<float>(sun_shadow_quality.filter_samples);
        gpu_pbr_constants.sun_shadow_quality_parameters[1] =
            sun_shadow_quality.blocker_search_samples > 0U ? 1.0F : 0.0F;
        gpu_pbr_constants.cloud_shadow_parameters[0] = cloud_shadow_frame.coverage;
        gpu_pbr_constants.cloud_shadow_parameters[1] = cloud_shadow_frame.fade;
        gpu_pbr_constants.cloud_shadow_parameters[2] = cloud_shadow_frame.cloud_height_m;
        gpu_pbr_constants.cloud_shadow_parameters[3] = cloud_shadow_frame.noise_scale_per_metre;
        gpu_pbr_constants.cloud_shadow_animation[0] = cloud_shadow_frame.wind_offset_x_m;
        gpu_pbr_constants.cloud_shadow_animation[1] = cloud_shadow_frame.wind_offset_z_m;
        // Receivers are shaded in camera-relative space. Pass the camera global
        // position so ground shadows sample the same global cloud field as the sky.
        gpu_pbr_constants.cloud_shadow_animation[2] = static_cast<float>(camera_global_position.x);
        gpu_pbr_constants.cloud_shadow_animation[3] = static_cast<float>(camera_global_position.z);
        gpu_pbr_constants.cloud_shadow_camera[0] = static_cast<float>(camera_global_position.y);
        gpu_pbr_constants.cloud_shadow_camera[1] =
            cloud_shadow_frame.visible ? 1.0F : 0.0F;
        // Patched after volumetric_clouds.dispatch once published() is known.
        gpu_pbr_constants.cloud_shadow_camera[2] = 0.0F;
        gpu_pbr_constants.cloud_shadow_camera[3] = atmosphere_gpu.lut_enabled ? 1.0F : 0.0F;
        for (std::size_t layer_index = 0U; layer_index < runtime_weather_layer_count; ++layer_index) {
            const auto& layer = weather_frame.state.layers[layer_index];
            const auto& animation = weather_frame.layers[layer_index];
            const double period = static_cast<double>(std::max(layer.feature_size_m, 50.0F)) * 32.0;
            const auto positive_mod = [period](const double value) {
                double result = std::fmod(value, period);
                return result < 0.0 ? result + period : result;
            };
            gpu_pbr_constants.weather_layer_parameters[layer_index][0] = layer.coverage;
            gpu_pbr_constants.weather_layer_parameters[layer_index][1] = layer.density;
            gpu_pbr_constants.weather_layer_parameters[layer_index][2] = layer.base_altitude_m;
            gpu_pbr_constants.weather_layer_parameters[layer_index][3] = layer.top_altitude_m;
            gpu_pbr_constants.weather_layer_shape[layer_index][0] = layer.feature_size_m;
            gpu_pbr_constants.weather_layer_shape[layer_index][1] = static_cast<float>(layer.type);
            gpu_pbr_constants.weather_layer_shape[layer_index][2] = animation.wind_offset_x_m;
            gpu_pbr_constants.weather_layer_shape[layer_index][3] = animation.wind_offset_z_m;
            gpu_pbr_constants.weather_layer_origin[layer_index][0] = static_cast<float>(
                positive_mod(camera_global_position.x) +
                runtime_cloud_sample_offset_m(animation.wind_offset_x_m, period)
            );
            gpu_pbr_constants.weather_layer_origin[layer_index][1] = static_cast<float>(
                positive_mod(camera_global_position.y) +
                runtime_cloud_sample_offset_m(animation.wind_offset_y_m, period)
            );
            gpu_pbr_constants.weather_layer_origin[layer_index][2] = static_cast<float>(
                positive_mod(camera_global_position.z) +
                runtime_cloud_sample_offset_m(animation.wind_offset_z_m, period)
            );
        }
        gpu_pbr_constants.weather_environment_parameters[0] = weather_frame.state.precipitation_mm_h;
        gpu_pbr_constants.weather_environment_parameters[1] = weather_frame.state.turbidity;
        gpu_pbr_constants.weather_environment_parameters[2] = weather_frame.sky_ambient_factor;
        gpu_pbr_constants.weather_environment_parameters[3] = state_->weather_planet.spherical
            ? state_->weather_planet.radius_m
            : static_cast<float>(state_->astronomy_settings.planetary_radius_m);
        gpu_pbr_constants.weather_planet_center[0] =
            static_cast<float>(state_->weather_planet.center_from_camera_x);
        gpu_pbr_constants.weather_planet_center[1] =
            static_cast<float>(state_->weather_planet.center_from_camera_y);
        gpu_pbr_constants.weather_planet_center[2] =
            static_cast<float>(state_->weather_planet.center_from_camera_z);
        gpu_pbr_constants.weather_planet_center[3] = state_->weather_planet.spherical ? 1.0F : 0.0F;
        if (!state_->gpu_pbr_frame->write(
                0U, std::as_bytes(std::span{&gpu_pbr_constants, 1})
            )) {
            set_diagnostics(diagnostics, "VICE Runtime could not update GPU PBR scene constants.");
            return false;
        }
    }
    if (!gpu_pbr_plan.batches.empty()) {
        if (!state_->gpu_pbr_draw_batches.build(
                *commands,
                camera_visibility,
                gpu_pbr_plan.instance_batches,
                gpu_pbr_plan.batches,
                diagnostics
            ) || !state_->gpu_material_scene.upload(*commands, instances, diagnostics)) {
            return false;
        }
        gpu_pbr_batch_result = state_->gpu_pbr_draw_batches.result();
    }
    if (!gpu_cluster_pbr_plan.batches.empty()) {
        if (!state_->gpu_cluster_pbr_draw_batches.build(
                *commands,
                gpu_cluster_visibility_result.visibility,
                gpu_cluster_pbr_plan.candidate_batches,
                gpu_cluster_pbr_plan.batches,
                diagnostics
            ) || !state_->gpu_cluster_pbr_instances.remap(
                *commands,
                state_->gpu_cluster_pbr_draw_batches.result(),
                gpu_cluster_visibility_result,
                diagnostics
            )) {
            return false;
        }
        gpu_cluster_pbr_batch_result = state_->gpu_cluster_pbr_draw_batches.result();
    }
    std::array<
        std::array<std::vector<PointShadowDrawRange>, runtime_point_shadow_face_count>,
        runtime_point_shadow_light_count
    > point_shadow_ranges;
    for (auto& light : state_->point_pending) {
        for (auto& face : light) face.casters.clear();
    }
    std::vector<std::uint32_t> point_shadow_indices;
    if (!gpu_shadow_plan.batches.empty()) {
        for (std::size_t light_slot = 0U; light_slot < point_shadow_views.size(); ++light_slot) {
            if (!point_shadow_views[light_slot].has_value()) continue;
            const auto& point_view = *point_shadow_views[light_slot];
            std::vector<math::Mat4> point_models;
            std::vector<RuntimeVisibilitySphere> point_spheres;
            point_models.reserve(instances.size());
            point_spheres.reserve(opaque_instances.size());
            for (std::size_t index = 0; index < instances.size(); ++index) {
                const auto& instance = instances[index];
                point_models.push_back(runtime_model_matrix_relative_to(instance, point_view.global_position));
                if (gpu_shadow_plan.instance_batches[index] == runtime_gpu_draw_batch_unassigned) {
                    continue;
                }
                const auto sphere = runtime_transform_bounding_sphere(
                    state_->meshes.at(instance.mesh).bounds, point_models.back()
                );
                point_spheres.push_back({
                    .center = sphere.center,
                    .radius = sphere.radius,
                    .instance_index = static_cast<std::uint32_t>(index),
                });
            }
            if (!state_->gpu_point_shadow_instances[light_slot].upload(
                    *commands, point_models, diagnostics
                )) {
                return false;
            }
            std::vector<std::uint32_t> visible_casters;
            visible_casters.reserve(point_spheres.size());
            for (std::size_t face_index = 0U; face_index < runtime_point_shadow_face_count; ++face_index) {
                const auto frustum = runtime_point_shadow_face_frustum(
                    static_cast<RuntimePointShadowFace>(face_index), point_view.range
                );
                auto& ranges = point_shadow_ranges[light_slot][face_index];
                ranges.resize(gpu_shadow_plan.batches.size());
                visible_casters.clear();
                for (auto sphere : point_spheres) {
                    // Keep seam and clip-plane contacts when the projection rounds differently.
                    sphere.radius += 0.00001F * (point_view.range + sphere.radius);
                    if (runtime_visibility_intersects(frustum, sphere)) {
                        visible_casters.push_back(sphere.instance_index);
                        ++ranges[gpu_shadow_plan.instance_batches[sphere.instance_index]].count;
                    }
                }
                auto& pending = state_->point_pending[light_slot][face_index];
                for (const auto index : visible_casters) {
                    const auto& batch = gpu_shadow_plan.batches[gpu_shadow_plan.instance_batches[index]];
                    const auto& id = instances[index].mesh;
                    pending.casters.push_back({
                        id, point_models[index].values, state_->meshes.at(id).source_fingerprint,
                        batch.index_count, batch.first_index, batch.vertex_offset
                    });
                }
                if (visible_casters.empty()) {
                    ranges.clear();
                    continue;
                }

                std::uint64_t offset = point_shadow_indices.size();
                for (auto& range : ranges) {
                    range.offset = offset;
                    offset += range.count;
                    range.count = 0;
                }
                point_shadow_indices.resize(offset);
                for (const auto index : visible_casters) {
                    auto& range = ranges[gpu_shadow_plan.instance_batches[index]];
                    point_shadow_indices[range.offset + range.count++] = index;
                }

                const GpuDefaultFrame point_frame{
                    .view_projection = point_view.face_view_projections[face_index],
                };
                if (!state_->gpu_point_shadow_frames[light_slot][face_index]->write(
                        0U, std::as_bytes(std::span{&point_frame, 1})
                    )) {
                    set_diagnostics(diagnostics, "VICE Runtime could not update GPU point-shadow frame constants.");
                    return false;
                }
            }
        }
    }
    if (!point_shadow_indices.empty()) {
        const auto bytes = std::as_bytes(std::span{point_shadow_indices});
        auto& upload = state_->point_shadow_caster_upload;
        auto& buffer = state_->point_shadow_caster_indices;
        if (!buffer || buffer->size() < bytes.size()) {
            auto next_upload = state_->device->create_buffer(render::BufferDesc{
                .size = bytes.size(),
                .usage = render::BufferUsage::copy_source,
                .memory = render::MemoryLocation::cpu_to_gpu,
                .debug_name = "VICE Runtime point shadow caster upload",
            });
            auto next_buffer = state_->device->create_buffer(render::BufferDesc{
                .size = bytes.size(),
                .usage = render::BufferUsage::storage | render::BufferUsage::copy_destination,
                .memory = render::MemoryLocation::gpu_only,
                .debug_name = "VICE Runtime point shadow caster indices",
            });
            if (!next_upload || !next_buffer) {
                set_diagnostics(diagnostics, "VICE Runtime could not allocate point shadow caster buffers.");
                return false;
            }
            upload = std::move(next_upload);
            buffer = std::move(next_buffer);
        }
        if (!upload->write(0U, bytes) ||
            !commands->copy_buffer(*upload, 0U, *buffer, 0U, bytes.size())) {
            set_diagnostics(diagnostics, "VICE Runtime could not upload point shadow caster indices.");
            return false;
        }
    }

    for (std::size_t light_slot = 0U; light_slot < point_shadow_views.size(); ++light_slot) {
        if (!point_shadow_views[light_slot].has_value()) continue;
        const auto& point_view = *point_shadow_views[light_slot];
        const auto point_instance_table = state_->gpu_point_shadow_instances[light_slot].result();
        const render::BufferViewDesc point_model_view{
            .offset = 0U,
            .size = static_cast<std::uint64_t>(instances.size()) * sizeof(math::Mat4),
            .structure_stride = sizeof(math::Mat4),
        };
        for (std::size_t face_index = 0U; face_index < runtime_point_shadow_face_count; ++face_index) {
            auto& previous = state_->point_history[light_slot][face_index];
            auto& pending = state_->point_pending[light_slot][face_index];
            pending.projection = point_shadow_views[light_slot]->face_view_projections[face_index].values;
            const bool foliage_point_shadow_refresh =
                state_->foliage_submission.has_value() || state_->foliage_shadow_cache_active;
            if (render_diagnostics_.point_shadow_cache && previous.reusable(pending) &&
                !foliage_point_shadow_refresh) {
                ++frame_profile_.point_shadow_faces_reused;
                continue;
            }
            // A failed encode or submit may have partially overwritten the map.
            previous.valid = false;
            ++frame_profile_.point_shadow_faces_rendered;
            if (!commands->begin_depth_render_pass(
                    *state_->point_shadow_maps[light_slot][face_index], 1.0F, true
                ) || !commands->set_viewport(render::Viewport{
                    .width = static_cast<float>(runtime_point_shadow_map_size),
                    .height = static_cast<float>(runtime_point_shadow_map_size),
                }) || !commands->set_scissor_rect(render::ScissorRect{
                    .width = runtime_point_shadow_map_size,
                    .height = runtime_point_shadow_map_size,
                })) {
                set_diagnostics(diagnostics, "VICE Runtime could not begin a point-light shadow face.");
                return false;
            }
            const auto& ranges = point_shadow_ranges[light_slot][face_index];
            if (!ranges.empty()) {
                if (!commands->set_graphics_pipeline(*state_->gpu_shadow_pipeline) ||
                    !commands->set_graphics_constant_buffer(
                        frame_binding,
                        *state_->gpu_point_shadow_frames[light_slot][face_index],
                        0U,
                        sizeof(GpuDefaultFrame)
                    ) || !commands->set_graphics_buffer(
                        gpu_model_table_binding,
                        *point_instance_table.models,
                        point_model_view
                    )) {
                    set_diagnostics(diagnostics, "VICE Runtime could not bind GPU point-shadow resources.");
                    return false;
                }
                for (std::size_t batch_index = 0U; batch_index < gpu_shadow_plan.batches.size(); ++batch_index) {
                    auto& mesh = state_->meshes.at(gpu_shadow_plan.batch_meshes[batch_index]);
                    const auto& batch = gpu_shadow_plan.batches[batch_index];
                    const auto& range = ranges[batch_index];
                    if (range.count == 0U) continue;
                    const render::BufferViewDesc batch_view{
                        .offset = range.offset * sizeof(std::uint32_t),
                        .size = static_cast<std::uint64_t>(range.count) * sizeof(std::uint32_t),
                        .structure_stride = sizeof(std::uint32_t),
                    };
                    if (!commands->set_graphics_buffer(
                            gpu_compacted_instance_binding, *state_->point_shadow_caster_indices, batch_view
                        ) || !commands->set_vertex_buffer(0U, *mesh.vertices) ||
                        !commands->set_index_buffer(*mesh.indices, render::IndexFormat::uint32) ||
                        !commands->draw_indexed(
                            batch.index_count, range.count, batch.first_index, batch.vertex_offset
                        )) {
                        set_diagnostics(diagnostics, "VICE Runtime could not encode a point-shadow caster batch.");
                        return false;
                    }
                }
            }
            if (state_->foliage_submission.has_value()) {
                if (state_->foliage_renderer == nullptr) {
                    auto foliage_renderer = std::make_unique<RuntimeFoliageRenderer>();
                    if (!foliage_renderer->initialize(
                            *state_->device, scene_color->format(), diagnostics
                        )) {
                        return false;
                    }
                    state_->foliage_renderer = std::move(foliage_renderer);
                }
                const auto& foliage = *state_->foliage_submission;
                const RuntimeFoliageRenderDesc foliage_desc{
                    .vertices = foliage.vertices,
                    .indices = foliage.indices,
                    .medium_detail_vertices = foliage.medium_detail_vertices,
                    .medium_detail_indices = foliage.medium_detail_indices,
                    .low_detail_vertices = foliage.low_detail_vertices,
                    .low_detail_indices = foliage.low_detail_indices,
                    .plants = foliage.plants,
                    .lod_settings = foliage.lod_settings,
                    .clip_from_world = point_view.face_view_projections[face_index],
                    .previous_clip_from_world = foliage.previous_clip_from_world,
                    .camera_position_world = foliage.camera_position_world,
                    .material = foliage.material,
                };
                const auto foliage_shadow = state_->foliage_renderer->draw_shadow(
                    *commands,
                    state_->last_reality_matrix,
                    foliage_desc,
                    point_view.face_view_projections[face_index],
                    static_cast<std::uint32_t>(
                        runtime_shadow_cascade_count +
                        light_slot * runtime_point_shadow_face_count + face_index
                    )
                );
                if (!foliage_shadow) {
                    set_diagnostics(
                        diagnostics,
                        "VICE Runtime could not draw foliage into a point-shadow face: " +
                            foliage_shadow.diagnostics
                    );
                    return false;
                }
            }
            if (!commands->end_render_pass()) {
                set_diagnostics(diagnostics, "VICE Runtime could not finish a point-light shadow face.");
                return false;
            }
            if (state_->foliage_submission.has_value()) {
                state_->foliage_shadow_cache_active = true;
            }
        }
    }

    // If directional shadows are inactive, invalidate their cached snapshot
    // before releasing the foliage latch. Point faces that were present have
    // already been redrawn above; invalidate absent slots for a future light.
    if (!shadow_view.has_value() && !state_->foliage_submission.has_value() &&
        state_->foliage_shadow_cache_active) {
        state_->directional_shadow_snapshot.valid.fill(false);
        for (std::size_t light_slot = 0U; light_slot < point_shadow_views.size(); ++light_slot) {
            if (point_shadow_views[light_slot].has_value()) continue;
            for (auto& face : state_->point_history[light_slot]) face.valid = false;
        }
        state_->foliage_shadow_cache_active = false;
    }

    struct SkinReceiverDraw {
        detail::RuntimeMaterialBinding material{};
        render::Buffer* constants = nullptr;
        std::uint64_t constants_offset = 0U;
        render::Buffer* vertices = nullptr;
        render::Buffer* indices = nullptr;
        std::uint32_t count = 0U;
    };
    std::vector<SkinReceiverDraw> skin_receiver_draws;
    const auto encode_skin_receiver_guide = [&]() -> bool {
        const bool has_foliage = state_->foliage_submission.has_value();
        const bool diffuse_gi_active = ray_diffuse_gi_settings().enabled ||
            detail::runtime_screen_space_diffuse_gi_needed_for(*this);
        if (!diffuse_gi_active || (skin_receiver_draws.empty() && !has_foliage)) return true;
        auto* guide = detail::runtime_reflection_surface_guide_texture(this);
        if (!guide) return true;
        render::RenderPassDesc pass;
        pass.depth_attachment = current_depth;
        pass.clear_color_attachment = false;
        pass.clear_depth_attachment = false;
        if (!commands->begin_render_pass(*guide, pass) ||
            !commands->set_viewport(render::Viewport{
                .width = static_cast<float>(metrics.drawable_width),
                .height = static_cast<float>(metrics.drawable_height),
            }) ||
            !commands->set_scissor_rect(render::ScissorRect{
                .width = metrics.drawable_width, .height = metrics.drawable_height,
            })) {
            set_diagnostics(diagnostics, "Could not begin V3 skin receiver normal guide."); return false;
        }
        bool encoded = true;
        for (const auto& draw : skin_receiver_draws) {
            const auto& m = draw.material;
            if (!m.skin_guide_pipeline || !m.constants || !m.normal_texture || !m.orm_texture || !m.sampler ||
                !commands->set_graphics_pipeline(*m.skin_guide_pipeline) ||
                !commands->set_graphics_constant_buffer(frame_binding, *draw.constants,
                    draw.constants_offset, sizeof(SceneConstants)) ||
                !commands->set_graphics_constant_buffer(material_binding, *m.constants, 0U, m.constants_size) ||
                !(commands->set_graphics_texture(normal_texture_binding, *m.normal_texture)) ||
                !(commands->set_graphics_texture(orm_texture_binding, *m.orm_texture)) ||
                !commands->set_graphics_sampler(material_sampler_binding, *m.sampler) ||
                !commands->set_vertex_buffer(0U, *draw.vertices) ||
                !commands->set_index_buffer(*draw.indices, render::IndexFormat::uint32) ||
                !commands->draw_indexed(draw.count)) {
                encoded = false;
                break;
            }
        }
        if (encoded && has_foliage) {
            if (state_->foliage_renderer == nullptr) {
                auto foliage_renderer = std::make_unique<RuntimeFoliageRenderer>();
                if (!foliage_renderer->initialize(
                        *state_->device, scene_color->format(), diagnostics
                    )) {
                    encoded = false;
                } else {
                    state_->foliage_renderer = std::move(foliage_renderer);
                }
            }
            if (encoded) {
                const auto& foliage = *state_->foliage_submission;
                const RuntimeFoliageRenderDesc foliage_desc{
                    .vertices = foliage.vertices,
                    .indices = foliage.indices,
                    .medium_detail_vertices = foliage.medium_detail_vertices,
                    .medium_detail_indices = foliage.medium_detail_indices,
                    .low_detail_vertices = foliage.low_detail_vertices,
                    .low_detail_indices = foliage.low_detail_indices,
                    .plants = foliage.plants,
                    .lod_settings = foliage.lod_settings,
                    .clip_from_world = view_projection,
                    .previous_clip_from_world = foliage.previous_clip_from_world,
                    .camera_position_world = foliage.camera_position_world,
                    .material = foliage.material,
                };
                const auto foliage_guide = state_->foliage_renderer->draw_surface_guide(
                    *commands,
                    state_->last_reality_matrix,
                    foliage_desc,
                    view_projection
                );
                if (!foliage_guide) {
                    set_diagnostics(
                        diagnostics,
                        "VICE Runtime could not encode foliage diffuse-GI normals: " +
                            foliage_guide.diagnostics
                    );
                    encoded = false;
                }
            }
        }
        const bool ended = commands->end_render_pass();
        if (!encoded || !ended) set_diagnostics(diagnostics, "Could not draw the V3 skin/foliage normal guide.");
        return encoded && ended;
    };

    const auto make_foliage_render_desc = [&]() {
        const auto& submission = *state_->foliage_submission;
        return RuntimeFoliageRenderDesc{
            .vertices = submission.vertices,
            .indices = submission.indices,
            .medium_detail_vertices = submission.medium_detail_vertices,
            .medium_detail_indices = submission.medium_detail_indices,
            .low_detail_vertices = submission.low_detail_vertices,
            .low_detail_indices = submission.low_detail_indices,
            .plants = submission.plants,
            .lod_settings = submission.lod_settings,
            .clip_from_world = submission.clip_from_world,
            .previous_clip_from_world = submission.previous_clip_from_world,
            .camera_position_world = submission.camera_position_world,
            .camera_forward_world = runtime_camera.forward,
            .camera_up_world = runtime_camera.up,
            .camera_vertical_fov_radians = runtime_camera.camera.vertical_fov_radians,
            .camera_aspect_ratio = runtime_camera.aspect_ratio,
            .camera_near_plane_m = runtime_camera.camera.near_plane,
            .camera_far_plane_m = runtime_camera.camera.far_plane,
            .material = submission.material,
        };
    };

    bool motion_vectors_encoded = false;
    const auto encode_motion_vectors = [&]() -> bool {
        render::RenderPassDesc motion_pass;
        motion_pass.clear_color = render::Color{0.0F, 0.0F, 0.0F, 0.0F};
        motion_pass.depth_attachment = current_depth;
        motion_pass.clear_depth = 1.0F;
        motion_pass.clear_depth_attachment = false;
        if (!commands->begin_render_pass(*state_->motion_vectors, motion_pass) ||
            !commands->set_viewport(render::Viewport{
                .width = static_cast<float>(metrics.drawable_width),
                .height = static_cast<float>(metrics.drawable_height),
            }) ||
            !commands->set_scissor_rect(render::ScissorRect{
                .width = metrics.drawable_width,
                .height = metrics.drawable_height,
            }) ||
            !commands->set_graphics_pipeline(*state_->motion_pipeline)) {
            set_diagnostics(diagnostics, "VICE Runtime could not begin the motion-vector render pass.");
            return false;
        }

        if (!gpu_shadow_plan.batches.empty()) {
            const auto current_instance_table = state_->gpu_instances.result();
            const auto previous_instance_table = state_->gpu_previous_instances.result();
            if (current_instance_table.models == nullptr ||
                previous_instance_table.models == nullptr ||
                gpu_motion_batch_result.compacted_instance_indices == nullptr ||
                gpu_motion_batch_result.indirect_arguments == nullptr) {
                set_diagnostics(diagnostics, "VICE Runtime GPU motion-vector batch resources are unavailable.");
                return false;
            }
            const render::BufferViewDesc motion_model_view{
                .offset = 0U,
                .size = static_cast<std::uint64_t>(instances.size()) * sizeof(math::Mat4),
                .structure_stride = sizeof(math::Mat4),
            };
            const render::BufferViewDesc motion_compacted_view{
                .offset = 0U,
                .size = static_cast<std::uint64_t>(instances.size()) * sizeof(std::uint32_t),
                .structure_stride = sizeof(std::uint32_t),
            };
            if (!commands->set_graphics_constant_buffer(
                    frame_binding,
                    *state_->gpu_motion_frame,
                    0U,
                    sizeof(MotionConstants)
                ) || !commands->set_graphics_buffer(
                    gpu_model_table_binding,
                    *current_instance_table.models,
                    motion_model_view
                ) || !commands->set_graphics_buffer(
                    gpu_motion_previous_model_binding,
                    *previous_instance_table.models,
                    motion_model_view
                ) || !commands->set_graphics_buffer(
                    gpu_motion_compacted_instance_binding,
                    *gpu_motion_batch_result.compacted_instance_indices,
                    motion_compacted_view
                )) {
                set_diagnostics(diagnostics, "VICE Runtime could not bind GPU motion-vector resources.");
                return false;
            }
            for (std::size_t batch_index = 0U; batch_index < gpu_shadow_plan.batches.size(); ++batch_index) {
                auto& mesh = state_->meshes.at(gpu_shadow_plan.batch_meshes[batch_index]);
                const std::uint64_t argument_offset = static_cast<std::uint64_t>(batch_index) *
                    sizeof(render::IndexedIndirectDrawArguments);
                const auto range = gpu_motion_batch_result.ranges[batch_index];
                if (range.capacity == 0U) continue;
                const render::BufferViewDesc batch_view{
                    .offset = static_cast<std::uint64_t>(range.offset) * sizeof(std::uint32_t),
                    .size = static_cast<std::uint64_t>(range.capacity) * sizeof(std::uint32_t),
                    .structure_stride = sizeof(std::uint32_t),
                };
                if (!commands->set_graphics_buffer(gpu_motion_compacted_instance_binding, *gpu_motion_batch_result.compacted_instance_indices, batch_view) ||
                    !commands->set_vertex_buffer(0U, *mesh.vertices) ||
                    !commands->set_vertex_buffer(1U, mesh.previous_vertices ? *mesh.previous_vertices : *mesh.vertices) ||
                    !commands->set_index_buffer(*mesh.indices, render::IndexFormat::uint32) ||
                    !commands->draw_indexed_indirect(
                        *gpu_motion_batch_result.indirect_arguments,
                        argument_offset
                    )) {
                    set_diagnostics(diagnostics, "VICE Runtime could not encode a GPU-driven motion-vector batch.");
                    return false;
                }
            }
        }
        if (planetary_camera_frame.has_value() &&
            state_->planetary_terrain_renderer != nullptr &&
            state_->planetary_terrain_cache != nullptr &&
            state_->planetary_body.has_value() &&
            state_->planetary_body_pose.has_value() &&
            !state_->planetary_draw_tiles.empty()) {
            const bool use_previous_terrain_frame = temporal_frame.history_valid &&
                state_->previous_planetary_body.has_value() &&
                state_->previous_planetary_body_pose.has_value() &&
                state_->previous_planetary_camera.has_value();
            const auto& previous_body = use_previous_terrain_frame
                ? *state_->previous_planetary_body : *state_->planetary_body;
            const auto& previous_pose = use_previous_terrain_frame
                ? *state_->previous_planetary_body_pose : *state_->planetary_body_pose;
            const auto& previous_camera = use_previous_terrain_frame
                ? *state_->previous_planetary_camera : *planetary_camera_frame;
            const auto terrain_motion = state_->planetary_terrain_renderer->draw_motion_vectors(
                *commands,
                *state_->planetary_terrain_cache,
                state_->planetary_draw_tiles,
                *state_->planetary_body,
                *state_->planetary_body_pose,
                *planetary_camera_frame,
                previous_body,
                previous_pose,
                previous_camera
            );
            if (!terrain_motion) {
                set_diagnostics(
                    diagnostics,
                    "VICE Runtime could not encode planetary terrain motion vectors: " +
                        terrain_motion.diagnostics
                );
                return false;
            }
        }
        if (state_->foliage_submission.has_value()) {
            if (state_->foliage_renderer == nullptr) {
                auto foliage_renderer = std::make_unique<RuntimeFoliageRenderer>();
                if (!foliage_renderer->initialize(
                        *state_->device, scene_color->format(), diagnostics
                    )) {
                    return false;
                }
                state_->foliage_renderer = std::move(foliage_renderer);
            }
            const auto foliage_motion = state_->foliage_renderer->draw_motion_vectors(
                *commands,
                state_->last_reality_matrix,
                state_->previous_reality_matrix,
                make_foliage_render_desc(),
                temporal_frame.history_valid && state_->previous_reality_matrix.valid
            );
            if (!foliage_motion) {
                set_diagnostics(
                    diagnostics,
                    "VICE Runtime could not encode foliage motion vectors: " +
                        foliage_motion.diagnostics
                );
                return false;
            }
        }
        if (state_->water_surface_desc.has_value()) {
            if (state_->water_surface_renderer == nullptr) {
                auto water_renderer = std::make_unique<RuntimeWaterSurfaceRenderer>();
                if (!water_renderer->initialize(
                        *state_->device, scene_color->format(), diagnostics
                    )) {
                    return false;
                }
                state_->water_surface_renderer = std::move(water_renderer);
            }
            const RuntimeWaterSurfaceRenderDesc& previous_water_desc =
                state_->previous_water_surface_desc.has_value()
                    ? *state_->previous_water_surface_desc : *state_->water_surface_desc;
            const bool water_history_valid = temporal_frame.history_valid &&
                state_->previous_reality_matrix.valid &&
                state_->previous_water_surface_desc.has_value();
            const auto water_motion = state_->water_surface_renderer->draw_motion_vectors(
                *commands,
                state_->last_reality_matrix,
                state_->previous_reality_matrix,
                *state_->water_surface_desc,
                previous_water_desc,
                water_history_valid
            );
            if (!water_motion) {
                set_diagnostics(
                    diagnostics,
                    "VICE Runtime could not encode water motion vectors: " +
                        water_motion.diagnostics
                );
                return false;
            }
        }
        if (!commands->end_render_pass()) {
            set_diagnostics(diagnostics, "VICE Runtime could not finish the motion-vector render pass.");
            return false;
        }

        motion_vectors_encoded = true;
        return true;
    };

    detail::runtime_screen_space_reflections_begin_frame(*this);
    if (use_camera_depth_prepass) {
        const GpuDefaultFrame depth_frame{.view_projection = view_projection};
        if (!state_->gpu_default_frame->write(
                0U, std::as_bytes(std::span{&depth_frame, 1})
            ) || !commands->begin_depth_render_pass(*current_depth, 1.0F, true) ||
            !commands->set_viewport(render::Viewport{
                .width = static_cast<float>(metrics.drawable_width),
                .height = static_cast<float>(metrics.drawable_height),
            }) || !commands->set_scissor_rect(render::ScissorRect{
                .width = metrics.drawable_width,
                .height = metrics.drawable_height,
            })) {
            set_diagnostics(diagnostics, "VICE Runtime could not begin the camera depth prepass.");
            return false;
        }

        if (!gpu_shadow_plan.batches.empty()) {
            const auto instance_table = state_->gpu_instances.result();
            if (state_->gpu_shadow_pipeline == nullptr || instance_table.models == nullptr ||
                gpu_camera_depth_batch_result.compacted_instance_indices == nullptr ||
                gpu_camera_depth_batch_result.indirect_arguments == nullptr) {
                set_diagnostics(diagnostics, "VICE Runtime camera depth-prepass resources are unavailable.");
                return false;
            }
            const render::BufferViewDesc model_view{
                .offset = 0U,
                .size = static_cast<std::uint64_t>(instances.size()) * sizeof(math::Mat4),
                .structure_stride = sizeof(math::Mat4),
            };
            const render::BufferViewDesc compacted_view{
                .offset = 0U,
                .size = static_cast<std::uint64_t>(instances.size()) * sizeof(std::uint32_t),
                .structure_stride = sizeof(std::uint32_t),
            };
            if (!commands->set_graphics_pipeline(*state_->gpu_shadow_pipeline) ||
                !commands->set_graphics_constant_buffer(
                    frame_binding, *state_->gpu_default_frame, 0U, sizeof(GpuDefaultFrame)
                ) || !commands->set_graphics_buffer(
                    gpu_model_table_binding, *instance_table.models, model_view
                ) || !commands->set_graphics_buffer(
                    gpu_compacted_instance_binding,
                    *gpu_camera_depth_batch_result.compacted_instance_indices,
                    compacted_view
                )) {
                set_diagnostics(diagnostics, "VICE Runtime could not bind camera depth-prepass resources.");
                return false;
            }
            for (std::size_t batch_index = 0U; batch_index < gpu_shadow_plan.batches.size(); ++batch_index) {
                auto& mesh = state_->meshes.at(gpu_shadow_plan.batch_meshes[batch_index]);
                const std::uint64_t argument_offset = static_cast<std::uint64_t>(batch_index) *
                    sizeof(render::IndexedIndirectDrawArguments);
                const auto range = gpu_camera_depth_batch_result.ranges[batch_index];
                if (range.capacity == 0U) continue;
                const render::BufferViewDesc batch_view{
                    .offset = static_cast<std::uint64_t>(range.offset) * sizeof(std::uint32_t),
                    .size = static_cast<std::uint64_t>(range.capacity) * sizeof(std::uint32_t),
                    .structure_stride = sizeof(std::uint32_t),
                };
                if (!commands->set_graphics_buffer(gpu_compacted_instance_binding, *gpu_camera_depth_batch_result.compacted_instance_indices, batch_view) ||
                    !commands->set_vertex_buffer(0U, *mesh.vertices) ||
                    !commands->set_index_buffer(*mesh.indices, render::IndexFormat::uint32) ||
                    !commands->draw_indexed_indirect(
                        *gpu_camera_depth_batch_result.indirect_arguments, argument_offset
                    )) {
                    set_diagnostics(diagnostics, "VICE Runtime could not encode a camera depth-prepass batch.");
                    return false;
                }
            }
        }
        // PBR camera depth uses the same vertex module and selected meshlet
        // batches as color. A generic shadow VS/full-mesh prepass can disagree
        // at depth-test precision or preserve geometry omitted by the LOD plan.
        if (has_gpu_pbr_receivers) {
            const auto instance_table = state_->gpu_instances.result();
            const render::BufferViewDesc model_view{
                .size = static_cast<std::uint64_t>(instances.size()) * sizeof(math::Mat4),
                .structure_stride = sizeof(math::Mat4),
            };
            if (!state_->gpu_pbr_depth_pipeline || !instance_table.models ||
                !commands->set_graphics_pipeline(*state_->gpu_pbr_depth_pipeline) ||
                !commands->set_graphics_constant_buffer(
                    frame_binding, *state_->gpu_pbr_frame, 0U, sizeof(GpuPbrSceneConstants)
                ) || !commands->set_graphics_buffer(
                    gpu_pbr_model_table_binding, *instance_table.models, model_view
                )) {
                set_diagnostics(diagnostics, "VICE Runtime could not bind GPU PBR camera depth.");
                return false;
            }
            const auto draw_depth_batches = [&](const auto& plan, const auto& result,
                                                render::Buffer* instance_indices) {
                if (plan.batches.empty()) return true;
                if (!instance_indices || !result.indirect_arguments ||
                    result.ranges.size() != plan.batches.size()) return false;
                for (std::size_t batch = 0U; batch < plan.batches.size(); ++batch) {
                    const auto range = result.ranges[batch];
                    if (range.capacity == 0U) continue;
                    auto& mesh = state_->meshes.at(plan.batch_meshes[batch]);
                    const render::BufferViewDesc batch_view{
                        .offset = static_cast<std::uint64_t>(range.offset) * sizeof(std::uint32_t),
                        .size = static_cast<std::uint64_t>(range.capacity) * sizeof(std::uint32_t),
                        .structure_stride = sizeof(std::uint32_t),
                    };
                    if (!commands->set_graphics_buffer(
                            gpu_pbr_compacted_instance_binding, *instance_indices, batch_view
                        ) || !commands->set_vertex_buffer(0U, *mesh.vertices) ||
                        !commands->set_index_buffer(*mesh.indices, render::IndexFormat::uint32) ||
                        !commands->draw_indexed_indirect(
                            *result.indirect_arguments,
                            static_cast<std::uint64_t>(batch) * sizeof(render::IndexedIndirectDrawArguments)
                        )) return false;
                }
                return true;
            };
            if (!draw_depth_batches(gpu_pbr_plan, gpu_pbr_batch_result,
                                    gpu_pbr_batch_result.compacted_instance_indices) ||
                !draw_depth_batches(gpu_cluster_pbr_plan, gpu_cluster_pbr_batch_result,
                                    state_->gpu_cluster_pbr_instances.result().scene_instance_indices)) {
                set_diagnostics(diagnostics, "VICE Runtime could not encode GPU PBR camera depth batches.");
                return false;
            }
        }
        // Direct project materials use their own vertex program for both depth and color.
        for (std::size_t index=0; index<opaque_instances.size(); ++index) {
            if (hidden(index)) continue;
            const auto& instance=opaque_instances[index];
            if(!instance.material) continue;
            const auto *record=state_->materials.catalog().find(*instance.material);
            if(!record || render::render_material_uses_gpu_scene_pbr(record->asset.version)) continue;
            const auto binding=state_->materials.find(*instance.material);
            if(!binding.depth_pipeline) {set_diagnostics(diagnostics,"Material camera depth pipeline is unavailable.");return false;}
            const SceneConstants constants{.view_projection=view_projection,.model=runtime_model_matrix(instance)};
            const auto slice = state_->direct_scene_constants.upload(*state_->device, constants);
            auto &mesh=state_->meshes.at(instance.mesh);
            if(slice.buffer == nullptr ||
               !commands->set_graphics_pipeline(*binding.depth_pipeline) ||
               !commands->set_graphics_constant_buffer(frame_binding,*slice.buffer,slice.offset,sizeof(SceneConstants)) ||
               !commands->set_vertex_buffer(0,*mesh.vertices) ||
               (binding.authored_tangent_stream && (!mesh.authored_tangent_vertices ||
                 !commands->set_vertex_buffer(1U,*mesh.authored_tangent_vertices))) ||
               !commands->set_index_buffer(*mesh.indices,render::IndexFormat::uint32) ||
               !commands->draw_indexed(mesh.index_count)) {
                set_diagnostics(diagnostics,"Could not encode project material camera depth.");return false;
            }
            if (binding.skin_guide_pipeline && ray_diffuse_gi_settings().enabled) {
                skin_receiver_draws.push_back({binding, slice.buffer, slice.offset, mesh.vertices.get(),
                    mesh.indices.get(), mesh.index_count});
            }
        }
        if (planetary_camera_frame.has_value() &&
            state_->planetary_terrain_renderer != nullptr &&
            state_->planetary_terrain_cache != nullptr &&
            state_->planetary_body.has_value() &&
            state_->planetary_body_pose.has_value() &&
            !state_->planetary_draw_tiles.empty()) {
            const auto terrain_depth = state_->planetary_terrain_renderer->draw_depth(
                *commands,
                *state_->planetary_terrain_cache,
                state_->planetary_draw_tiles,
                *state_->planetary_body,
                *state_->planetary_body_pose,
                *planetary_camera_frame
            );
            if (!terrain_depth) {
                set_diagnostics(
                    diagnostics,
                    "VICE Runtime could not encode planetary terrain depth: " +
                        terrain_depth.diagnostics
                );
                return false;
            }
        }
        if (state_->foliage_submission.has_value()) {
            if (state_->foliage_renderer == nullptr) {
                auto foliage_renderer = std::make_unique<RuntimeFoliageRenderer>();
                if (!foliage_renderer->initialize(
                        *state_->device, scene_color->format(), diagnostics
                    )) {
                    return false;
                }
                state_->foliage_renderer = std::move(foliage_renderer);
            }
            const auto foliage_depth = state_->foliage_renderer->draw_shadow(
                *commands,
                state_->last_reality_matrix,
                make_foliage_render_desc(),
                view_projection,
                runtime_foliage_camera_depth_view_index
            );
            if (!foliage_depth) {
                set_diagnostics(
                    diagnostics,
                    "VICE Runtime could not draw foliage into camera depth for GI: " +
                        foliage_depth.diagnostics
                );
                return false;
            }
        }
        if (!commands->end_render_pass()) {
            set_diagnostics(diagnostics, "VICE Runtime could not finish the camera depth prepass.");
            return false;
        }
        // Ray visibility consumes this depth before motion filtering or forward shading.
        if (!detail::runtime_directional_ray_shadow_after_end_render_pass(*commands) ||
            !detail::runtime_ray_ambient_occlusion_after_end_render_pass(*commands)) {
            return false;
        }
        // The shared scene hook encodes surface guides after motion vectors and
        // dispatches ray/screen-space diffuse GI with the same camera history.
        // Current depth is authoritative here, so Stage E temporal consumers can use the
        // same motion texture before forward PBR without a second motion representation.
        if (!encode_motion_vectors()) return false;
        if (detail::runtime_screen_space_reflections_needed_for(*this)) {
            render::Texture* guide = detail::runtime_reflection_surface_guide_texture(this);
            if (!detail::runtime_screen_space_reflections_after_motion(
                    *this, *state_->device, *commands, current_depth, previous_scene_color, guide,
                    state_->motion_vectors.get(), previous_depth, runtime_camera,
                    jitter.x_ndc, jitter.y_ndc, metrics, temporal_frame.history_valid,
                    static_cast<std::uint32_t>(state_->scene_frame_index),
                    runtime_apply_projection_jitter(
                        ray_temporal_frame.previous_unjittered_view_projection,
                        temporal_frame.history_valid ? temporal_frame.previous_jitter : jitter
                    ), diagnostics
                )) {
                return false;
            }
            if (state_->gpu_pbr_frame != nullptr &&
                detail::runtime_screen_space_reflection_radiance(this) != nullptr) {
                const float enabled = 2.0F;
                if (!state_->gpu_pbr_frame->write(
                        offsetof(GpuPbrSceneConstants, ambient_occlusion_metadata) + sizeof(float),
                        std::as_bytes(std::span{&enabled, 1})
                    )) {
                    set_diagnostics(diagnostics, "VICE Runtime could not enable screen-space reflections for GPU PBR.");
                    return false;
                }
            }
        }
    }

    // GPU PBR reads ray visibility when it was produced successfully. Other
    // material paths and frames without valid ray visibility still need cascades.
    const bool foliage_shadow_refresh = state_->foliage_submission.has_value() ||
        state_->foliage_shadow_cache_active;
    const bool uses_shadow_cascades = shadow_view.has_value() &&
        (foliage_shadow_refresh || has_masked_shadow_casters ||
         has_other_shadow_receivers || !detail::runtime_gpu_pbr_has_directional_ray_visibility());
    auto& next_shadows = state_->next_directional_shadow_snapshot;
    auto& shadow_caster_indices = state_->directional_shadow_caster_indices;
    std::array<bool, runtime_shadow_cascade_count> redraw_cascades{};
    std::array<detail::ShadowTiles,runtime_shadow_cascade_count> repair_masks{};
    if (uses_shadow_cascades) {
        auto& previous = state_->directional_shadow_snapshot;
        for (std::size_t i = 0U; i < redraw_cascades.size(); ++i) {
            next_shadows.projections[i] = shadow_view->cascades[i].view_projection.values;
            next_shadows.valid[i] = true;
        }
        const bool same_projections = previous.projections == next_shadows.projections;
        next_shadows.casters.clear();
        shadow_caster_indices.clear();
        next_shadows.texture_generation = has_masked_shadow_casters ? texture_generation : 0U;
        next_shadows.casters.reserve(instances.size());
        shadow_caster_indices.reserve(instances.size());
        for (std::uint32_t index = 0U; index < instances.size(); ++index) {
            const auto& instance = instances[index];
            const bool opaque = index < opaque_instances.size();
            if (!opaque && (!has_masked_shadow_casters || !instance.material ||
                            !state_->materials.casts_masked_directional_shadows(*instance.material))) {
                continue;
            }
            const auto& mesh = state_->meshes.at(instance.mesh);
            const auto& transform = gpu_instance_models[index];
            const std::array local_sphere{mesh.bounds.center.x, mesh.bounds.center.y, mesh.bounds.center.z,
                                          mesh.bounds.radius};
            const auto row = next_shadows.casters.size();
            std::uint8_t membership = 0U;
            std::array<detail::ShadowTiles,runtime_shadow_cascade_count> coverage{};
            // Stable matrices and sphere have exactly the same admission result.
            if (same_projections && row < previous.casters.size() &&
                previous.casters[row].model == transform.values && previous.casters[row].local_sphere == local_sphere) {
                membership = previous.casters[row].cascades;
                coverage = previous.casters[row].coverage;
            } else {
                const auto sphere = runtime_transform_bounding_sphere(mesh.bounds, transform);
                for (std::size_t cascade = 0U; cascade < runtime_shadow_cascade_count; ++cascade) {
                    if (directional_shadow_intersects(shadow_view->cascades[cascade].view_projection,
                                                      sphere.center, sphere.radius)) {
                        coverage[cascade]=detail::directional_shadow_tiles(
                            shadow_view->cascades[cascade].view_projection,transform,local_sphere,runtime_shadow_map_size);
                        membership = static_cast<std::uint8_t>(membership | (1U << cascade));
                    }
                }
            }
            shadow_caster_indices.push_back(index);
            next_shadows.casters.push_back({
                .mesh = instance.mesh,
                .mask = opaque ? std::nullopt : instance.material,
                .model = gpu_instance_models[index].values,
                .geometry_fingerprint = mesh.source_fingerprint,
                .index_count = mesh.index_count,
                .cascades = membership,
                .local_sphere = local_sphere,
                .coverage = coverage,
            });
        }
        repair_masks=previous.dirty_shadow_tiles(next_shadows);
        // Plant positions and Reality Matrix deformation are not represented in
        // the static mesh caster cache. Conservatively redraw every cascade while
        // foliage is submitted, so a moved/growing/wind-bent plant cannot leave
        // stale depth in a cached shadow map.
        if (foliage_shadow_refresh) {
            for (std::size_t i = 0U; i < repair_masks.size(); ++i) {
                repair_masks[i] = detail::all_shadow_tiles;
                redraw_cascades[i] = true;
            }
        }
        for(std::size_t i=0;i<repair_masks.size();++i) {
            redraw_cascades[i]=repair_masks[i]!=0U;
            if (!state_->shadow_tile_clear_pipeline && redraw_cascades[i]) repair_masks[i]=detail::all_shadow_tiles;
        }
        for (std::size_t i = 0U; i < redraw_cascades.size(); ++i) {
            // A failed submission may have partially cleared dirty maps.
            if (redraw_cascades[i]) previous.valid[i] = false;
            else ++frame_profile_.directional_shadow_cascades_reused;
        }
    }
    if (std::ranges::any_of(redraw_cascades, [](bool redraw) { return redraw; })) {
        struct MaskedShadowBatch {
            world::ResourceId mesh;
            world::ResourceId material;
            std::vector<std::uint32_t> instances;
            std::uint64_t offset = 0U;
        };
        using MaskedShadowKey = std::pair<world::PersistentId::Bytes, world::PersistentId::Bytes>;
        std::array<std::map<MaskedShadowKey, MaskedShadowBatch>, runtime_shadow_cascade_count> masked_batches;
        // The camera frustum cannot cull shadow casters. Use the same conservative
        // light-space test for opaque and masked instances and pack both into one upload.
        struct CascadeRange {
            std::uint64_t offset = 0U;
            std::vector<std::uint32_t> instances;
        };
        std::array<std::vector<CascadeRange>, runtime_shadow_cascade_count> opaque_batches;
        for (auto& batches : opaque_batches) batches.resize(gpu_shadow_plan.batches.size());
        for (std::size_t row = 0U; row < shadow_caster_indices.size(); ++row) {
            const auto index = shadow_caster_indices[row];
            const auto& instance = instances[index];
            const bool opaque = index < opaque_instances.size();
            for (std::size_t cascade = 0U; cascade < opaque_batches.size(); ++cascade) {
                if (!redraw_cascades[cascade] || !(next_shadows.casters[row].tiles(cascade) & repair_masks[cascade])) continue;
                if (opaque) {
                    opaque_batches[cascade][gpu_shadow_plan.instance_batches[index]].instances.push_back(index);
                } else {
                    const MaskedShadowKey key{instance.mesh.value.bytes(), instance.material->value.bytes()};
                    auto& batch = masked_batches[cascade][key];
                    batch.mesh = instance.mesh;
                    batch.material = *instance.material;
                    batch.instances.push_back(index);
                }
            }
        }
        std::vector<std::uint32_t> caster_indices;
        const auto append_batch = [&](auto& batch) {
            batch.offset = static_cast<std::uint64_t>(caster_indices.size()) * sizeof(std::uint32_t);
            caster_indices.insert(caster_indices.end(), batch.instances.begin(), batch.instances.end());
        };
        for (std::size_t cascade = 0U; cascade < opaque_batches.size(); ++cascade) {
            for (auto& batch : opaque_batches[cascade]) append_batch(batch);
            for (auto& item : masked_batches[cascade]) append_batch(item.second);
        }
        if (!caster_indices.empty()) {
            const auto bytes = std::as_bytes(std::span{caster_indices});
            auto& buffer = state_->cascade_caster_indices;
            auto& upload = state_->cascade_caster_upload;
            if (!buffer || buffer->size() < bytes.size()) {
                upload = state_->device->create_buffer(render::BufferDesc{
                    .size = bytes.size(),
                    .usage = render::BufferUsage::copy_source,
                    .memory = render::MemoryLocation::cpu_to_gpu,
                    .debug_name = "VICE Runtime directional shadow caster upload",
                });
                buffer = state_->device->create_buffer(render::BufferDesc{
                    .size = bytes.size(),
                    .usage = render::BufferUsage::storage | render::BufferUsage::copy_destination,
                    .memory = render::MemoryLocation::gpu_only,
                    .debug_name = "VICE Runtime directional shadow caster indices",
                });
            }
            if (!buffer || !upload || !upload->write(0U, bytes) ||
                !commands->copy_buffer(*upload, 0U, *buffer, 0U, bytes.size())) {
                set_diagnostics(diagnostics, "VICE Runtime could not upload directional shadow caster indices.");
                return false;
            }
        }
        if (!caster_indices.empty()) {
            for (std::size_t cascade_index = 0U; cascade_index < runtime_shadow_cascade_count; ++cascade_index) {
                if (!redraw_cascades[cascade_index]) continue;
                const GpuDefaultFrame shadow_frame{
                    .view_projection = shadow_view->cascades[cascade_index].view_projection,
                };
                if (!state_->gpu_shadow_frames[cascade_index]->write(
                        0U, std::as_bytes(std::span{&shadow_frame, 1})
                    )) {
                    set_diagnostics(diagnostics, "VICE Runtime could not update GPU directional shadow frame constants.");
                    return false;
                }
            }
        }
        const auto instance_table = state_->gpu_instances.result();
        if (!caster_indices.empty() &&
            (instance_table.models == nullptr || state_->cascade_caster_indices == nullptr)) {
            set_diagnostics(diagnostics, "VICE Runtime GPU directional shadow batch resources are unavailable.");
            return false;
        }
        const render::BufferViewDesc model_view{
            .offset = 0U,
            .size = static_cast<std::uint64_t>(instances.size()) * sizeof(math::Mat4),
            .structure_stride = sizeof(math::Mat4),
        };
        for (std::size_t cascade_index = 0; cascade_index < runtime_shadow_cascade_count; ++cascade_index) {
            if (!redraw_cascades[cascade_index]) continue;
            const bool clear_full=repair_masks[cascade_index]==detail::all_shadow_tiles;
            if (!commands->begin_depth_render_pass(*state_->shadow_maps[cascade_index], 1.0F, clear_full) ||
                !commands->set_viewport(render::Viewport{
                    .width = static_cast<float>(runtime_shadow_map_size),
                    .height = static_cast<float>(runtime_shadow_map_size),
                }) ||
                !commands->set_scissor_rect(render::ScissorRect{
                    .width = runtime_shadow_map_size,
                    .height = runtime_shadow_map_size,
                })) {
                set_diagnostics(diagnostics, "VICE Runtime could not begin a directional shadow cascade.");
                return false;
            }

            if (!clear_full && !detail::clear_directional_shadow_tiles(*commands, *state_->shadow_tile_clear_pipeline,
                    repair_masks[cascade_index], runtime_shadow_map_size)) {
                set_diagnostics(diagnostics, "Could not clear directional shadow repair tiles.");
                return false;
            }

            const auto& opaque_ranges = opaque_batches[cascade_index];
            if (std::ranges::any_of(opaque_ranges, [](const CascadeRange& range) {
                    return !range.instances.empty();
                })) {
                if (!commands->set_graphics_pipeline(*state_->gpu_shadow_pipeline) ||
                    !commands->set_graphics_constant_buffer(
                        frame_binding, *state_->gpu_shadow_frames[cascade_index], 0U, sizeof(GpuDefaultFrame)
                    ) || !commands->set_graphics_buffer(
                        gpu_model_table_binding, *instance_table.models, model_view
                    )) {
                    set_diagnostics(diagnostics, "VICE Runtime could not bind GPU directional shadow resources.");
                    return false;
                }
                for (std::size_t batch_index = 0U; batch_index < opaque_ranges.size(); ++batch_index) {
                    const auto& range = opaque_ranges[batch_index];
                    if (range.instances.empty()) continue;
                    auto& mesh = state_->meshes.at(gpu_shadow_plan.batch_meshes[batch_index]);
                    const auto& batch = gpu_shadow_plan.batches[batch_index];
                    const render::BufferViewDesc index_view{
                        .offset = range.offset,
                        .size = static_cast<std::uint64_t>(range.instances.size()) * sizeof(std::uint32_t),
                        .structure_stride = sizeof(std::uint32_t),
                    };
                    if (!commands->set_graphics_buffer(
                            gpu_compacted_instance_binding, *state_->cascade_caster_indices, index_view
                        ) || !commands->set_vertex_buffer(0U, *mesh.vertices) ||
                        !commands->set_index_buffer(*mesh.indices, render::IndexFormat::uint32) ||
                        !commands->draw_indexed(batch.index_count, static_cast<std::uint32_t>(range.instances.size()),
                                                batch.first_index, batch.vertex_offset)) {
                        set_diagnostics(diagnostics, "VICE Runtime could not encode a directional shadow caster batch.");
                        return false;
                    }
                }
            }
            if (!masked_batches[cascade_index].empty()) {
                if (instance_table.models == nullptr || state_->cascade_caster_indices == nullptr ||
                    !commands->set_graphics_pipeline(*state_->masked_shadow_pipeline) ||
                    !commands->set_graphics_constant_buffer(
                        frame_binding, *state_->gpu_shadow_frames[cascade_index], 0U, sizeof(GpuDefaultFrame)) ||
                    !commands->set_graphics_buffer(gpu_model_table_binding, *instance_table.models, model_view)) {
                    set_diagnostics(diagnostics, "VICE Runtime could not bind masked directional shadow resources.");
                    return false;
                }
                for (const auto& [key, batch] : masked_batches[cascade_index]) {
                    const auto material = state_->materials.find(batch.material);
                    auto& mesh = state_->meshes.at(batch.mesh);
                    const render::BufferViewDesc index_view{
                        .offset = batch.offset,
                        .size = static_cast<std::uint64_t>(batch.instances.size()) * sizeof(std::uint32_t),
                        .structure_stride = sizeof(std::uint32_t),
                    };
                    if (material.base_color_texture == nullptr || material.sampler == nullptr ||
                        material.constants == nullptr ||
                        !commands->set_graphics_buffer(gpu_compacted_instance_binding,
                            *state_->cascade_caster_indices, index_view) ||
                        !commands->set_graphics_constant_buffer(material_binding, *material.constants,
                            0U, material.constants_size) ||
                        !commands->set_graphics_texture(base_color_texture_binding, *material.base_color_texture) ||
                        !commands->set_graphics_sampler(material_sampler_binding, *material.sampler) ||
                        !commands->set_vertex_buffer(0U, *mesh.vertices) ||
                        !commands->set_index_buffer(*mesh.indices, render::IndexFormat::uint32) ||
                        !commands->draw_indexed(mesh.index_count, static_cast<std::uint32_t>(batch.instances.size()))) {
                        set_diagnostics(diagnostics, "VICE Runtime could not draw masked directional shadow casters.");
                        return false;
                    }
                }
            }
            if (state_->foliage_submission.has_value()) {
                if (state_->foliage_renderer == nullptr) {
                    auto foliage_renderer = std::make_unique<RuntimeFoliageRenderer>();
                    if (!foliage_renderer->initialize(
                            *state_->device, scene_color->format(), diagnostics
                        )) {
                        return false;
                    }
                    state_->foliage_renderer = std::move(foliage_renderer);
                }
                const auto foliage_shadow = state_->foliage_renderer->draw_shadow(
                    *commands,
                    state_->last_reality_matrix,
                    make_foliage_render_desc(),
                    shadow_view->cascades[cascade_index].view_projection,
                    static_cast<std::uint32_t>(cascade_index)
                );
                if (!foliage_shadow) {
                    set_diagnostics(
                        diagnostics,
                        "VICE Runtime could not draw foliage into directional shadow cascade: " +
                            foliage_shadow.diagnostics
                    );
                    return false;
                }
            }
            if (!commands->end_render_pass()) {
                set_diagnostics(diagnostics, "VICE Runtime could not finish a directional shadow cascade.");
                return false;
            }
            ++frame_profile_.directional_shadow_cascades_rendered;
        }
        state_->foliage_shadow_cache_active = state_->foliage_submission.has_value();
    }

    const math::Vec3 camera_right = math::normalize(math::cross(runtime_camera.forward, runtime_camera.up));
    const RuntimeVolumetricCloudView cloud_view{
        .camera_x = camera_global_position.x,
        .camera_y = camera_global_position.y,
        .camera_z = camera_global_position.z,
        .forward = runtime_camera.forward,
        .right = camera_right,
        .up = runtime_camera.up,
        .sun_direction = atmosphere.sun_direction,
        .sun_color = atmosphere.sun_color,
        .sun_intensity = atmosphere.sun_intensity,
        .moon_direction = atmosphere.moon_direction,
        .moon_color = atmosphere.moon_color,
        .moon_direct_intensity = atmosphere.moon_direct_intensity,
        .moon_ambient_intensity = atmosphere.moon_ambient_intensity,
        .tan_half_fov = std::tan(runtime_camera.camera.vertical_fov_radians * 0.5F),
        .aspect_ratio = runtime_camera.aspect_ratio,
        .near_plane = runtime_camera.camera.near_plane,
        .far_plane = runtime_camera.camera.far_plane,
        .planet_radius_m = state_->weather_planet.spherical
            ? state_->weather_planet.radius_m
            : static_cast<float>(state_->astronomy_settings.planetary_radius_m),
        .planet_center_from_camera_x = state_->weather_planet.center_from_camera_x,
        .planet_center_from_camera_y = state_->weather_planet.center_from_camera_y,
        .planet_center_from_camera_z = state_->weather_planet.center_from_camera_z,
        .planet_spherical = state_->weather_planet.spherical,
        .weather_jumped = weather_jumped,
        .jitter_x_ndc = jitter.x_ndc,
        .jitter_y_ndc = jitter.y_ndc,
        // Ground moonlight is already attenuated by the global weather
        // transmittance. Clouds receive the incident moonlight and compute
        // local self-shadowing in their own light march.
        .moon_incident_intensity = evaluate_runtime_moonlight(
            celestial,
            runtime_atmosphere_horizon_dip(camera_world_height_m, atmosphere.settings)
        ).direct_intensity,
    };
    if (volumetric_clouds_active) {
        if (!state_->volumetric_clouds.resize(
                current_depth->width(), current_depth->height(), cloud_quality, diagnostics
            )) {
            return false;
        }
        if (!state_->volumetric_clouds.dispatch(
                *commands, *current_depth, state_->motion_vectors.get(),
                atmosphere_gpu.transmittance, atmosphere_gpu.multiscatter, cloud_view,
                weather_frame, cloud_quality, state_->scene_frame_index,
                temporal_frame.history_valid, diagnostics
            )) {
            return false;
        }
    } else if (!cloud_quality.raymarch) {
        if (!state_->volumetric_clouds.resize(
                current_depth->width(), current_depth->height(), cloud_quality, diagnostics
            )) {
            return false;
        }
    } else {
        state_->volumetric_clouds.unpublish();
    }
    const bool scene_cloud_composite_active =
        volumetric_clouds_active &&
        state_->volumetric_clouds.published() &&
        state_->volumetric_clouds.output() != nullptr;
    state_->volumetric_clouds_composited_last_frame = scene_cloud_composite_active;
    if (state_->gpu_pbr_frame != nullptr) {
        const float cloud_composite_flag = scene_cloud_composite_active ? 1.0F : 0.0F;
        if (!state_->gpu_pbr_frame->write(
                offsetof(GpuPbrSceneConstants, cloud_shadow_camera) + 2U * sizeof(float),
                std::as_bytes(std::span{&cloud_composite_flag, 1})
            )) {
            set_diagnostics(diagnostics, "VICE Runtime could not update GPU PBR cloud composite flag.");
            return false;
        }
    }
    const auto lit_constants = make_gpu_pbr_scene_constants(
        view_projection, runtime_camera, runtime_lights, shadow_view,
        point_shadow_views, atmosphere, global_environment
    );
    GpuFallbackFrame fallback_frame{.view_projection = view_projection};
    std::copy_n(lit_constants.camera_position, 4, fallback_frame.camera_position);
    std::copy_n(lit_constants.light_metadata, 4, fallback_frame.light_metadata);
    // x remains light count. Use existing spare lanes to keep the frame ABI stable.
    fallback_frame.light_metadata[3] = static_cast<float>(lighting_view_);
    fallback_frame.environment_metadata[0] =
        global_environment.intensity * weather_frame.sky_ambient_factor;
    fallback_frame.environment_metadata[1] = global_environment.rotation_radians;
    fallback_frame.environment_metadata[2] = global_environment.max_specular_lod;
    fallback_frame.environment_metadata[3] = global_environment.available ? 1.0F : 0.0F;
    fallback_frame.light_metadata[1] = atmosphere.settings.aerial_density;
    fallback_frame.light_metadata[2] = atmosphere.settings.height_falloff;
    fallback_frame.lights = lit_constants.lights;
    for (auto& light : fallback_frame.lights) {
        if (light.position_or_direction[3] < 0.5F) {
            light.color_intensity[3] *= weather_frame.direct_sun_transmittance;
        }
    }
    if (shadow_view) {
        for (std::size_t i = 0; i < runtime_shadow_cascade_count; ++i) {
            fallback_frame.shadow_matrices[i] = shadow_view->cascades[i].view_projection;
            fallback_frame.shadow_splits[i] = shadow_view->cascades[i].split_far;
        }
        std::copy_n(lit_constants.shadow_metadata, 4, fallback_frame.shadow_metadata);
        std::copy_n(lit_constants.shadow_camera_forward, 4, fallback_frame.camera_forward);
    }
    fallback_frame.cloud_shadow_parameters[0] = cloud_shadow_frame.coverage;
    fallback_frame.cloud_shadow_parameters[1] = cloud_shadow_frame.fade;
    fallback_frame.cloud_shadow_parameters[2] = cloud_shadow_frame.cloud_height_m;
    fallback_frame.cloud_shadow_parameters[3] = cloud_shadow_frame.noise_scale_per_metre;
    fallback_frame.cloud_shadow_animation[0] = cloud_shadow_frame.wind_offset_x_m;
    fallback_frame.cloud_shadow_animation[1] = cloud_shadow_frame.wind_offset_z_m;
    fallback_frame.cloud_shadow_animation[2] = static_cast<float>(camera_global_position.x);
    fallback_frame.cloud_shadow_animation[3] = static_cast<float>(camera_global_position.z);
    fallback_frame.cloud_shadow_camera[0] = static_cast<float>(camera_global_position.y);
    fallback_frame.cloud_shadow_camera[1] = cloud_shadow_frame.visible ? 1.0F : 0.0F;
    fallback_frame.cloud_shadow_camera[2] = scene_cloud_composite_active ? 1.0F : 0.0F;
    fallback_frame.cloud_shadow_camera[3] = atmosphere_gpu.lut_enabled ? 1.0F : 0.0F;
    for (std::size_t layer_index = 0U; layer_index < runtime_weather_layer_count; ++layer_index) {
        const auto& layer = weather_frame.state.layers[layer_index];
        const auto& animation = weather_frame.layers[layer_index];
        const double period = static_cast<double>(std::max(layer.feature_size_m, 50.0F)) * 32.0;
        const auto positive_mod = [period](const double value) {
            double result = std::fmod(value, period);
            return result < 0.0 ? result + period : result;
        };
        fallback_frame.weather_layer_parameters[layer_index][0] = layer.coverage;
        fallback_frame.weather_layer_parameters[layer_index][1] = layer.density;
        fallback_frame.weather_layer_parameters[layer_index][2] = layer.base_altitude_m;
        fallback_frame.weather_layer_parameters[layer_index][3] = layer.top_altitude_m;
        fallback_frame.weather_layer_shape[layer_index][0] = layer.feature_size_m;
        fallback_frame.weather_layer_shape[layer_index][1] = static_cast<float>(layer.type);
        fallback_frame.weather_layer_shape[layer_index][2] = animation.wind_offset_x_m;
        fallback_frame.weather_layer_shape[layer_index][3] = animation.wind_offset_z_m;
        fallback_frame.weather_layer_origin[layer_index][0] = static_cast<float>(
            positive_mod(camera_global_position.x) +
            runtime_cloud_sample_offset_m(animation.wind_offset_x_m, period)
        );
        fallback_frame.weather_layer_origin[layer_index][1] = static_cast<float>(
            positive_mod(camera_global_position.y) +
            runtime_cloud_sample_offset_m(animation.wind_offset_y_m, period)
        );
        fallback_frame.weather_layer_origin[layer_index][2] = static_cast<float>(
            positive_mod(camera_global_position.z) +
            runtime_cloud_sample_offset_m(animation.wind_offset_z_m, period)
        );
    }
    fallback_frame.weather_environment_parameters[0] = weather_frame.state.precipitation_mm_h;
    fallback_frame.weather_environment_parameters[1] = weather_frame.state.turbidity;
    fallback_frame.weather_environment_parameters[2] = weather_frame.sky_ambient_factor;
    fallback_frame.weather_environment_parameters[3] = state_->weather_planet.spherical
        ? state_->weather_planet.radius_m
        : static_cast<float>(state_->astronomy_settings.planetary_radius_m);
    fallback_frame.weather_planet_center[0] =
        static_cast<float>(state_->weather_planet.center_from_camera_x);
    fallback_frame.weather_planet_center[1] =
        static_cast<float>(state_->weather_planet.center_from_camera_y);
    fallback_frame.weather_planet_center[2] =
        static_cast<float>(state_->weather_planet.center_from_camera_z);
    fallback_frame.weather_planet_center[3] = state_->weather_planet.spherical ? 1.0F : 0.0F;
    fallback_frame.weather_camera_global[0] = static_cast<float>(camera_global_position.x);
    fallback_frame.weather_camera_global[1] = static_cast<float>(camera_global_position.y);
    fallback_frame.weather_camera_global[2] = static_cast<float>(camera_global_position.z);
    if (!state_->gpu_default_frame->write(0U, std::as_bytes(std::span{&fallback_frame, 1}))) {
        set_diagnostics(diagnostics, "VICE Runtime could not update fallback lighting constants.");
        return false;
    }

    detail::SkyConstants sky_constants{};
    sky_constants.camera_forward_tan_half_fov[0] = runtime_camera.forward.x;
    sky_constants.camera_forward_tan_half_fov[1] = runtime_camera.forward.y;
    sky_constants.camera_forward_tan_half_fov[2] = runtime_camera.forward.z;
    sky_constants.camera_forward_tan_half_fov[3] = std::tan(runtime_camera.camera.vertical_fov_radians * 0.5F);
    sky_constants.camera_right_aspect[0] = camera_right.x;
    sky_constants.camera_right_aspect[1] = camera_right.y;
    sky_constants.camera_right_aspect[2] = camera_right.z;
    sky_constants.camera_right_aspect[3] = runtime_camera.aspect_ratio;
    sky_constants.camera_up_rayleigh[0] = runtime_camera.up.x;
    sky_constants.camera_up_rayleigh[1] = runtime_camera.up.y;
    sky_constants.camera_up_rayleigh[2] = runtime_camera.up.z;
    sky_constants.camera_up_rayleigh[3] = atmosphere.settings.rayleigh_strength;
    sky_constants.sun_direction_mie[0] = atmosphere.sun_direction.x;
    sky_constants.sun_direction_mie[1] = atmosphere.sun_direction.y;
    sky_constants.sun_direction_mie[2] = atmosphere.sun_direction.z;
    sky_constants.sun_direction_mie[3] = atmosphere.settings.mie_strength;
    sky_constants.sun_color_intensity[0] = atmosphere.sun_color.x;
    sky_constants.sun_color_intensity[1] = atmosphere.sun_color.y;
    sky_constants.sun_color_intensity[2] = atmosphere.sun_color.z;
    // The sky background is diffuse scattered light. Direct transmittance would
    // darken it globally (and double-count composited clouds), crushing dark
    // ground pixels to black. Surfaces still use direct sun transmittance.
    sky_constants.sun_color_intensity[3] =
        atmosphere.sun_intensity * weather_frame.sky_ambient_factor;
    sky_constants.atmosphere_parameters[0] = atmosphere.settings.mie_anisotropy;
    sky_constants.atmosphere_parameters[1] = celestial.sun_angular_radius_radians;
    sky_constants.atmosphere_parameters[2] = atmosphere.settings.aerial_density;
    sky_constants.atmosphere_parameters[3] = atmosphere.settings.horizon_falloff;
    sky_constants.ground_albedo[0] = atmosphere.settings.ground_albedo.x;
    sky_constants.ground_albedo[1] = atmosphere.settings.ground_albedo.y;
    sky_constants.ground_albedo[2] = atmosphere.settings.ground_albedo.z;
    sky_constants.ground_albedo[3] = 1.0F;
    sky_constants.background_parameters[0] = 0.0F;
    sky_constants.background_parameters[1] = 0.0F;
    // Compute these once per frame. The sky shader only receives two scalar
    // terms, avoiding per-pixel exponentials or any additional GPU passes.
    sky_constants.background_parameters[2] =
        runtime_atmosphere_density_scale(camera_altitude_m, atmosphere.settings);
    sky_constants.background_parameters[3] = std::sin(
        runtime_atmosphere_horizon_dip(camera_altitude_m, atmosphere.settings)
    );
    {
        // Physical lunar disc basis and earthshine (ADR 0064).
        const RuntimeMoonDiscFrame moon_disc = evaluate_runtime_moon_disc(celestial);
        sky_constants.moon_selenographic_x[0] = moon_disc.selenographic_x.x;
        sky_constants.moon_selenographic_x[1] = moon_disc.selenographic_x.y;
        sky_constants.moon_selenographic_x[2] = moon_disc.selenographic_x.z;
        sky_constants.moon_selenographic_x[3] = moon_disc.earthshine_factor;
        sky_constants.moon_selenographic_y[0] = moon_disc.selenographic_y.x;
        sky_constants.moon_selenographic_y[1] = moon_disc.selenographic_y.y;
        sky_constants.moon_selenographic_y[2] = moon_disc.selenographic_y.z;
        sky_constants.moon_selenographic_z[0] = moon_disc.selenographic_z.x;
        sky_constants.moon_selenographic_z[1] = moon_disc.selenographic_z.y;
        sky_constants.moon_selenographic_z[2] = moon_disc.selenographic_z.z;
    }
    // Physical body ranges/radii are uploaded in 1000 km to keep float
    // intersection arithmetic well-conditioned while preserving real ratios.
    sky_constants.celestial_body_geometry[0] =
        static_cast<float>(celestial.moon_distance_km / 1'000.0);
    sky_constants.celestial_body_geometry[1] = 1.7374F;
    sky_constants.celestial_body_geometry[2] =
        static_cast<float>(celestial.sun_distance_km / 1'000.0);
    sky_constants.celestial_body_geometry[3] = 695.7F;
    // Optical phenomena consume the exact weather frame already used by the
    // cloud, lighting and atmosphere systems. No independent effect toggles.
    const RuntimeAtmosphericOpticsFrame optical_frame =
        evaluate_runtime_atmospheric_optics(weather_frame);
    sky_constants.optical_phenomena[0] = optical_frame.liquid_precipitation;
    sky_constants.optical_phenomena[1] = optical_frame.ice_crystal_coverage;
    sky_constants.optical_phenomena[2] = optical_frame.aerosol_turbidity;
    sky_constants.optical_phenomena[3] = optical_frame.solar_visibility;


    sky_constants.night_environment[0] = atmosphere.artificial_skyglow_zenith_nits;
    sky_constants.night_environment[1] = atmosphere.artificial_skyglow_color.x;
    sky_constants.night_environment[2] = atmosphere.artificial_skyglow_color.y;
    sky_constants.night_environment[3] = atmosphere.artificial_skyglow_color.z;
    sky_constants.storm_flash[0] = atmosphere.lightning_flash_direction.x;
    sky_constants.storm_flash[1] = atmosphere.lightning_flash_direction.y;
    sky_constants.storm_flash[2] = atmosphere.lightning_flash_direction.z;
    sky_constants.storm_flash[3] = atmosphere.lightning_flash_intensity;
    sky_constants.polarization_parameters[0] = atmosphere.polarizer_angle_radians;
    sky_constants.polarization_parameters[1] = atmosphere.polarizer_strength;
    sky_constants.celestial_moon_direction_illumination[0] = celestial.moon_direction.x;
    sky_constants.celestial_moon_direction_illumination[1] = celestial.moon_direction.y;
    sky_constants.celestial_moon_direction_illumination[2] = celestial.moon_direction.z;
    sky_constants.celestial_moon_direction_illumination[3] = celestial.moon_illumination;
    sky_constants.celestial_star_transform[0] = celestial.sin_latitude;
    sky_constants.celestial_star_transform[1] = celestial.cos_latitude;
    sky_constants.celestial_star_transform[2] = celestial.sin_local_sidereal;
    sky_constants.celestial_star_transform[3] = celestial.cos_local_sidereal;
    sky_constants.celestial_parameters[0] =
        state_->far_field_moon_visible ? celestial.moon_angular_radius_radians : 0.0F;
    sky_constants.celestial_parameters[1] = celestial.star_visibility;
    sky_constants.celestial_parameters[2] = std::max(moonlight.ambient_intensity, 0.0F);
    sky_constants.cloud_layer_parameters[0] = cloud_shadow_frame.coverage;
    sky_constants.cloud_layer_parameters[1] = cloud_shadow_frame.fade;
    sky_constants.cloud_layer_parameters[2] = cloud_shadow_frame.cloud_height_m;
    sky_constants.cloud_layer_parameters[3] = cloud_shadow_frame.noise_scale_per_metre;
    sky_constants.cloud_animation[0] = cloud_shadow_frame.wind_offset_x_m;
    sky_constants.cloud_animation[1] = cloud_shadow_frame.wind_offset_z_m;
    sky_constants.cloud_animation[2] = static_cast<float>(camera_global_position.x);
    sky_constants.cloud_animation[3] = static_cast<float>(camera_global_position.z);
    sky_constants.cloud_camera_height[0] = static_cast<float>(camera_global_position.y);
    sky_constants.cloud_volume_parameters[0] =
        scene_cloud_composite_active ? 1.0F : 0.0F;
    sky_constants.cloud_volume_parameters[1] = static_cast<float>(metrics.drawable_width);
    sky_constants.cloud_volume_parameters[2] = static_cast<float>(metrics.drawable_height);
    sky_constants.cloud_planet_center[0] =
        static_cast<float>(state_->weather_planet.center_from_camera_x);
    sky_constants.cloud_planet_center[1] =
        static_cast<float>(state_->weather_planet.center_from_camera_y);
    sky_constants.cloud_planet_center[2] =
        static_cast<float>(state_->weather_planet.center_from_camera_z);
    sky_constants.cloud_planet_center[3] = state_->weather_planet.radius_m;
    sky_constants.cloud_planet_parameters[0] = state_->weather_planet.spherical ? 1.0F : 0.0F;
    sky_constants.cloud_planet_parameters[1] = weather_frame.state.turbidity;
    sky_constants.cloud_planet_parameters[2] = atmosphere_gpu.lut_enabled ? 1.0F : 0.0F;
    if (!state_->sky_constants->write(0U, std::as_bytes(std::span{&sky_constants, 1}))) {
        set_diagnostics(diagnostics, "VICE Runtime could not update sky/atmosphere constants.");
        return false;
    }

    // The engine's physical sky simulation always owns the visible sky.
    const auto& sky_pipeline = state_->sky_pipeline;
    render::RenderPassDesc sky_pass;
    // Alpha starts at zero and accumulates only blended scene coverage.
    sky_pass.clear_color = render::Color{clear_color.red, clear_color.green, clear_color.blue, 0.0F};
    sky_pass.debug_name = "VICE Runtime sky";
    if (!commands->begin_render_pass(*scene_color, sky_pass) ||
        !commands->set_viewport(render::Viewport{
            .width = static_cast<float>(metrics.drawable_width),
            .height = static_cast<float>(metrics.drawable_height),
        }) ||
        !commands->set_scissor_rect(render::ScissorRect{
            .width = metrics.drawable_width,
            .height = metrics.drawable_height,
        }) ||
        !sky_pipeline || !commands->set_graphics_pipeline(*sky_pipeline) ||
        !commands->set_graphics_constant_buffer(
            detail::sky_constants_binding,
            *state_->sky_constants,
            0U,
            sizeof(detail::SkyConstants)
        ) ||
        (state_->volumetric_clouds.output() == nullptr && state_->motion_vectors == nullptr) ||
        !commands->set_graphics_texture(
            detail::sky_cloud_volume_binding,
            // Low tier owns no cloud textures; bind the existing motion-vector
            // texture at slot 1. The sky shader skips it while
            // cloud_volume_parameters.x is below 0.5.
            state_->volumetric_clouds.output() != nullptr
                ? *state_->volumetric_clouds.output()
                : *state_->motion_vectors
        ) ||
        !commands->set_graphics_texture(
            detail::sky_atmosphere_transmittance_binding,
            atmosphere_gpu.transmittance != nullptr ? *atmosphere_gpu.transmittance : *global_environment.irradiance
        ) ||
        !commands->set_graphics_texture(
            detail::sky_atmosphere_multiscatter_binding,
            atmosphere_gpu.multiscatter != nullptr ? *atmosphere_gpu.multiscatter : *global_environment.irradiance
        ) ||

        (lighting_view_ == RuntimeLightingView::beauty && !commands->draw(3U))) {
        set_diagnostics(diagnostics, "VICE Runtime could not execute the HDR sky/atmosphere pass.");
        return false;
    }

    if (lighting_view_ == RuntimeLightingView::beauty &&
        celestial.star_visibility > 0.001F &&
        state_->star_pipeline && state_->star_constants && state_->star_instance_buffer &&
        state_->star_catalog_count > 0U) {
        const bool low_tier = state_->visual_quality.tier == RenderQualityTier::low;
        const float limiting_mag = star_limiting_magnitude(
            celestial.star_visibility,
            moonlight.ambient_intensity,
            state_->last_reality_matrix.night_environment.estimated_bortle_class,
            low_tier
        );
        const std::uint32_t visible_stars = static_cast<std::uint32_t>(
            std::min<std::size_t>(
                star_count_for_limiting_magnitude(limiting_mag),
                state_->star_catalog_count
            )
        );
        if (visible_stars > 0U) {
            const float sim_seconds = static_cast<float>(
                std::fmod(
                    static_cast<double>(world.world_clock().ticks) /
                        static_cast<double>(world::world_ticks_per_second),
                    86'400.0
                )
            );
            const float lunar_dim = 1.0F / (1.0F + std::max(moonlight.ambient_intensity, 0.0F) * 280.0F);
            const float lightning_star_wash = storm_flash.flash_active
                ? std::clamp(1.0F - 0.90F * storm_flash.flash_intensity, 0.05F, 1.0F)
                : 1.0F;
            detail::StarFieldConstants star_constants{};
            star_constants.camera_forward_tan_half_fov[0] = runtime_camera.forward.x;
            star_constants.camera_forward_tan_half_fov[1] = runtime_camera.forward.y;
            star_constants.camera_forward_tan_half_fov[2] = runtime_camera.forward.z;
            star_constants.camera_forward_tan_half_fov[3] =
                std::tan(runtime_camera.camera.vertical_fov_radians * 0.5F);
            star_constants.camera_right_aspect[0] = camera_right.x;
            star_constants.camera_right_aspect[1] = camera_right.y;
            star_constants.camera_right_aspect[2] = camera_right.z;
            star_constants.camera_right_aspect[3] = runtime_camera.aspect_ratio;
            star_constants.camera_up_horizon_sin[0] = runtime_camera.up.x;
            star_constants.camera_up_horizon_sin[1] = runtime_camera.up.y;
            star_constants.camera_up_horizon_sin[2] = runtime_camera.up.z;
            star_constants.camera_up_horizon_sin[3] = sky_constants.background_parameters[3];
            star_constants.celestial_star_transform[0] = celestial.sin_latitude;
            star_constants.celestial_star_transform[1] = celestial.cos_latitude;
            star_constants.celestial_star_transform[2] = celestial.sin_local_sidereal;
            star_constants.celestial_star_transform[3] = celestial.cos_local_sidereal;
            star_constants.viewport_and_limits[0] = static_cast<float>(metrics.drawable_width);
            star_constants.viewport_and_limits[1] = static_cast<float>(metrics.drawable_height);
            star_constants.viewport_and_limits[2] = limiting_mag;
            star_constants.viewport_and_limits[3] = celestial.star_visibility;
            star_constants.scintillation_and_scale[0] = sim_seconds;
            star_constants.scintillation_and_scale[1] = low_tier ? 0.0F : 1.0F;
            star_constants.scintillation_and_scale[2] = lunar_dim * lightning_star_wash;
            star_constants.scintillation_and_scale[3] = 0.045F;
            star_constants.cloud_layer_parameters[0] = sky_constants.cloud_layer_parameters[0];
            star_constants.cloud_layer_parameters[1] = sky_constants.cloud_layer_parameters[1];
            star_constants.cloud_layer_parameters[2] = sky_constants.cloud_layer_parameters[2];
            star_constants.cloud_layer_parameters[3] = sky_constants.cloud_layer_parameters[3];
            star_constants.cloud_animation[0] = sky_constants.cloud_animation[0];
            star_constants.cloud_animation[1] = sky_constants.cloud_animation[1];
            star_constants.cloud_animation[2] = sky_constants.cloud_animation[2];
            star_constants.cloud_animation[3] = sky_constants.cloud_animation[3];
            star_constants.cloud_volume_parameters[0] = sky_constants.cloud_volume_parameters[0];
            star_constants.cloud_volume_parameters[1] = sky_constants.cloud_volume_parameters[1];
            star_constants.cloud_volume_parameters[2] = sky_constants.cloud_volume_parameters[2];
            star_constants.cloud_volume_parameters[3] = sky_constants.cloud_camera_height[0];

            const render::BufferViewDesc star_buffer_view{
                .offset = 0U,
                .size = static_cast<std::uint64_t>(state_->star_catalog_count) * sizeof(GpuStarInstance),
                .structure_stride = sizeof(GpuStarInstance),
            };
            if (!state_->star_constants->write(0U, std::as_bytes(std::span{&star_constants, 1})) ||
                !commands->set_graphics_pipeline(*state_->star_pipeline) ||
                !commands->set_graphics_constant_buffer(
                    detail::star_field_constants_binding,
                    *state_->star_constants,
                    0U,
                    sizeof(detail::StarFieldConstants)
                ) ||
                !commands->set_graphics_buffer(
                    detail::star_field_instances_binding,
                    *state_->star_instance_buffer,
                    star_buffer_view
                ) ||
                !commands->set_graphics_texture(
                    detail::star_field_cloud_volume_binding,
                    state_->volumetric_clouds.output() != nullptr
                        ? *state_->volumetric_clouds.output()
                        : *state_->motion_vectors
                ) ||
                !commands->draw(6U, visible_stars)) {
                set_diagnostics(diagnostics, "VICE Runtime could not execute the HDR star field pass.");
                return false;
            }
        }
    }

    if (lighting_view_ == RuntimeLightingView::beauty &&
        state_->planet_pipeline && state_->planet_constants) {
        // Same daytime/twilight visibility rule as the star field (ADR 0059).
        const float planet_visibility = celestial.star_visibility;
        if (planet_visibility > 0.001F) {
            const bool low_tier = state_->visual_quality.tier == RenderQualityTier::low;
            const RuntimePlanetsFrame planets_frame = evaluate_runtime_planets(celestial);
            const float limiting_mag = star_limiting_magnitude(
                planet_visibility,
                moonlight.ambient_intensity,
                1.0F,
                low_tier
            );
            const float lunar_dim = 1.0F / (1.0F + std::max(moonlight.ambient_intensity, 0.0F) * 280.0F);
            detail::PlanetFieldConstants planet_constants{};
            planet_constants.camera_forward_tan_half_fov[0] = runtime_camera.forward.x;
            planet_constants.camera_forward_tan_half_fov[1] = runtime_camera.forward.y;
            planet_constants.camera_forward_tan_half_fov[2] = runtime_camera.forward.z;
            planet_constants.camera_forward_tan_half_fov[3] =
                std::tan(runtime_camera.camera.vertical_fov_radians * 0.5F);
            planet_constants.camera_right_aspect[0] = camera_right.x;
            planet_constants.camera_right_aspect[1] = camera_right.y;
            planet_constants.camera_right_aspect[2] = camera_right.z;
            planet_constants.camera_right_aspect[3] = runtime_camera.aspect_ratio;
            planet_constants.camera_up_horizon_sin[0] = runtime_camera.up.x;
            planet_constants.camera_up_horizon_sin[1] = runtime_camera.up.y;
            planet_constants.camera_up_horizon_sin[2] = runtime_camera.up.z;
            planet_constants.camera_up_horizon_sin[3] = sky_constants.background_parameters[3];
            planet_constants.viewport_and_limits[0] = static_cast<float>(metrics.drawable_width);
            planet_constants.viewport_and_limits[1] = static_cast<float>(metrics.drawable_height);
            planet_constants.viewport_and_limits[2] = limiting_mag;
            planet_constants.viewport_and_limits[3] = planet_visibility * lunar_dim;
            planet_constants.scale_and_count[0] = 0.045F;
            planet_constants.scale_and_count[1] = static_cast<float>(solar_system_planet_count);
            planet_constants.cloud_layer_parameters[0] = sky_constants.cloud_layer_parameters[0];
            planet_constants.cloud_layer_parameters[1] = sky_constants.cloud_layer_parameters[1];
            planet_constants.cloud_layer_parameters[2] = sky_constants.cloud_layer_parameters[2];
            planet_constants.cloud_layer_parameters[3] = sky_constants.cloud_layer_parameters[3];
            planet_constants.cloud_animation[0] = sky_constants.cloud_animation[0];
            planet_constants.cloud_animation[1] = sky_constants.cloud_animation[1];
            planet_constants.cloud_animation[2] = sky_constants.cloud_animation[2];
            planet_constants.cloud_animation[3] = sky_constants.cloud_animation[3];
            planet_constants.cloud_volume_parameters[0] = sky_constants.cloud_volume_parameters[0];
            planet_constants.cloud_volume_parameters[1] = sky_constants.cloud_volume_parameters[1];
            planet_constants.cloud_volume_parameters[2] = sky_constants.cloud_volume_parameters[2];
            planet_constants.cloud_volume_parameters[3] = sky_constants.cloud_camera_height[0];

            for (std::size_t i = 0; i < solar_system_planet_count; ++i) {
                const auto& p = planets_frame.planets[i];
                planet_constants.planet_dir_vmag[i][0] = p.local_direction.x;
                planet_constants.planet_dir_vmag[i][1] = p.local_direction.y;
                planet_constants.planet_dir_vmag[i][2] = p.local_direction.z;
                planet_constants.planet_dir_vmag[i][3] = p.apparent_magnitude;
                planet_constants.planet_color_radius[i][0] = p.linear_rgb.x;
                planet_constants.planet_color_radius[i][1] = p.linear_rgb.y;
                planet_constants.planet_color_radius[i][2] = p.linear_rgb.z;
                const float bright_boost = std::clamp((1.0F - p.apparent_magnitude) * 0.35F, 0.0F, 1.5F);
                planet_constants.planet_color_radius[i][3] = 2.6F + bright_boost;
            }

            if (!state_->planet_constants->write(0U, std::as_bytes(std::span{&planet_constants, 1})) ||
                !commands->set_graphics_pipeline(*state_->planet_pipeline) ||
                !commands->set_graphics_constant_buffer(
                    detail::planet_field_constants_binding,
                    *state_->planet_constants,
                    0U,
                    sizeof(detail::PlanetFieldConstants)
                ) ||
                !commands->set_graphics_texture(
                    detail::planet_field_cloud_volume_binding,
                    state_->volumetric_clouds.output() != nullptr
                        ? *state_->volumetric_clouds.output()
                        : *state_->motion_vectors
                ) ||
                !commands->draw(6U, static_cast<std::uint32_t>(solar_system_planet_count))) {
                set_diagnostics(diagnostics, "VICE Runtime could not execute the HDR planet field pass.");
                return false;
            }
        }
    }

    if (!commands->end_render_pass()) {
        set_diagnostics(diagnostics, "VICE Runtime could not end the HDR sky/atmosphere pass.");
        return false;
    }

    // Compute compaction must run outside a graphics render pass. It assigns
    // each plant to a real geometry LOD, removes plants beyond the low-detail
    // range and writes the three indexed-indirect draw records consumed below.
    if (state_->foliage_submission.has_value()) {
        if (state_->foliage_renderer == nullptr) {
            auto foliage_renderer = std::make_unique<RuntimeFoliageRenderer>();
            if (!foliage_renderer->initialize(
                    *state_->device, scene_color->format(), diagnostics
                )) {
                return false;
            }
            state_->foliage_renderer = std::move(foliage_renderer);
        }
        const auto foliage_prepare = state_->foliage_renderer->prepare_draw(
            *commands, state_->last_reality_matrix, make_foliage_render_desc()
        );
        if (!foliage_prepare) {
            set_diagnostics(
                diagnostics,
                "VICE Runtime could not prepare GPU-driven foliage visibility/LOD: " +
                    foliage_prepare.diagnostics
            );
            return false;
        }
    }

    render::RenderPassDesc pass;
    pass.debug_name = "VICE Runtime forward lighting";
    pass.clear_color = clear_color;
    pass.depth_attachment = current_depth;
    pass.clear_depth = 1.0F;
    pass.clear_color_attachment = false;
    // The early depth is an input to ray-lighting passes, not a contract that
    // independently compiled forward pipelines reproduce bit-identical depth.
    // Those consumers have already encoded their work. Build authoritative color
    // visibility afresh; retain depth testing/writes between forward draws.
    pass.clear_depth_attachment = true;
    if (!commands->begin_render_pass(*scene_color, pass) ||
        !commands->set_viewport(render::Viewport{
            .width = static_cast<float>(metrics.drawable_width),
            .height = static_cast<float>(metrics.drawable_height),
        }) ||
        !commands->set_scissor_rect(render::ScissorRect{
            .width = metrics.drawable_width,
            .height = metrics.drawable_height,
        })) {
        set_diagnostics(diagnostics, "VICE Runtime could not begin the HDR scene render pass.");
        return false;
    }

    PlanetaryTerrainWeather terrain_weather;
    {
        const auto copy4 = [](std::array<float, 4>& destination, const float (&source)[4]) {
            std::copy_n(source, 4, destination.begin());
        };
        copy4(terrain_weather.cloud_shadow_parameters, fallback_frame.cloud_shadow_parameters);
        copy4(terrain_weather.cloud_shadow_animation, fallback_frame.cloud_shadow_animation);
        copy4(terrain_weather.cloud_shadow_camera, fallback_frame.cloud_shadow_camera);
        for (std::size_t layer_index = 0U; layer_index < runtime_weather_layer_count; ++layer_index) {
            copy4(terrain_weather.weather_layer_parameters[layer_index], fallback_frame.weather_layer_parameters[layer_index]);
            copy4(terrain_weather.weather_layer_shape[layer_index], fallback_frame.weather_layer_shape[layer_index]);
            copy4(terrain_weather.weather_layer_origin[layer_index], fallback_frame.weather_layer_origin[layer_index]);
        }
        copy4(terrain_weather.weather_environment_parameters, fallback_frame.weather_environment_parameters);
        copy4(terrain_weather.weather_planet_center, fallback_frame.weather_planet_center);
        terrain_weather.cloud_volume =
            (cloud_quality.raymarch && state_->volumetric_clouds.published())
                ? state_->volumetric_clouds.output()
                : nullptr;
        terrain_weather.atmosphere_transmittance = atmosphere_gpu.transmittance;
        terrain_weather.atmosphere_multiscatter = atmosphere_gpu.multiscatter;
        terrain_weather.atmosphere_tier = state_->visual_quality.tier;
        const PlanetaryAtmosphereTierPlan atmosphere_tier_plan =
            planetary_atmosphere_tier_plan(terrain_weather.atmosphere_tier);
        terrain_weather.sky_irradiance = {
            atmosphere.sun_color.x * weather_frame.sky_ambient_factor,
            atmosphere.sun_color.y * weather_frame.sky_ambient_factor,
            atmosphere.sun_color.z * weather_frame.sky_ambient_factor,
            atmosphere_tier_plan.analytic_only ? 1.0F : 0.0F,
        };
        if (state_->last_reality_matrix.valid) {
            const auto& surface = state_->last_reality_matrix.surface;
            const auto unit_interval = [](const float value) {
                return std::isfinite(value) ? std::clamp(value, 0.0F, 1.0F) : 0.0F;
            };
            terrain_weather.surface_state_parameters = {
                unit_interval(surface.soil_moisture),
                unit_interval(surface.canopy_wetness),
                unit_interval(surface.snow_cover_potential),
                unit_interval(surface.surface_ice_potential),
            };
        }
        terrain_weather.sun_shadow_metadata = {
            shadow_view.has_value() ? 1.0F : 0.0F,
            atmosphere.settings.sun_angular_radius,
            sun_shadow_quality.blocker_search_radius_texels,
            sun_shadow_quality.maximum_penumbra_radius_texels,
        };
        terrain_weather.sun_shadow_quality_parameters = {
            1.0F / static_cast<float>(runtime_shadow_map_size),
            0.0015F,
            static_cast<float>(sun_shadow_quality.blocker_search_samples),
            static_cast<float>(sun_shadow_quality.filter_samples),
        };
        const math::Mat4 camera_global_translation = math::translation(math::Vec3{
            fallback_frame.weather_camera_global[0],
            fallback_frame.weather_camera_global[1],
            fallback_frame.weather_camera_global[2],
        });
        for (std::size_t cascade = 0U; cascade < runtime_shadow_cascade_count; ++cascade) {
            terrain_weather.sun_shadow_maps[cascade] = state_->shadow_maps[cascade].get();
            if (shadow_view.has_value()) {
                terrain_weather.sun_shadow_view_projection[cascade] = math::multiply(
                    shadow_view->cascades[cascade].view_projection,
                    camera_global_translation
                );
                terrain_weather.sun_shadow_cascade_splits[cascade] =
                    shadow_view->cascades[cascade].split_far;
            }
        }
    }

    if (planetary_camera_frame.has_value() &&
        state_->planetary_terrain_renderer != nullptr &&
        state_->planetary_terrain_cache != nullptr &&
        state_->planetary_body.has_value() &&
        state_->planetary_body_pose.has_value() &&
        !state_->planetary_draw_tiles.empty()) {
        const auto planetary_draw = state_->planetary_terrain_renderer->draw(
            *commands,
            *state_->planetary_terrain_cache,
            state_->planetary_draw_tiles,
            *state_->planetary_body,
            *state_->planetary_body_pose,
            *planetary_camera_frame,
            state_->planetary_material,
            &terrain_weather
        );
        if (!planetary_draw) {
            set_diagnostics(
                diagnostics,
                "VICE Runtime could not draw planetary terrain: " + planetary_draw.diagnostics
            );
            return false;
        }
    }

    if (!gpu_default_batches.empty()) {
        const auto instance_table = state_->gpu_instances.result();
        if (instance_table.models == nullptr || gpu_default_batch_result.compacted_instance_indices == nullptr ||
            gpu_default_batch_result.indirect_arguments == nullptr) {
            set_diagnostics(diagnostics, "VICE Runtime GPU default batch resources are unavailable.");
            return false;
        }
        const render::BufferViewDesc model_view{
            .offset = 0U,
            .size = static_cast<std::uint64_t>(instances.size()) * sizeof(math::Mat4),
            .structure_stride = sizeof(math::Mat4),
        };
        const render::BufferViewDesc compacted_view{
            .offset = 0U,
            .size = static_cast<std::uint64_t>(instances.size()) * sizeof(std::uint32_t),
            .structure_stride = sizeof(std::uint32_t),
        };
        if (!commands->set_graphics_pipeline(*state_->pipeline) ||
            !commands->set_graphics_constant_buffer(
                frame_binding, *state_->gpu_default_frame, 0U, sizeof(GpuFallbackFrame)
            ) ||
            !commands->set_graphics_buffer(
                gpu_model_table_binding, *instance_table.models, model_view
            ) ||
            !commands->set_graphics_buffer(
                gpu_compacted_instance_binding,
                *gpu_default_batch_result.compacted_instance_indices,
                compacted_view
            )) {
            set_diagnostics(diagnostics, "VICE Runtime could not bind GPU default scene resources.");
            return false;
        }
        for (std::size_t cascade = 0; cascade < runtime_shadow_cascade_count; ++cascade) {
            if (!commands->set_graphics_texture(shadow_texture_binding(3U, cascade), *state_->shadow_maps[cascade])) {
                set_diagnostics(diagnostics, "VICE Runtime could not bind fallback shadow cascades.");
                return false;
            }
        }
        constexpr render::ShaderBindingKey fallback_sky_irradiance{.register_class=render::ShaderRegisterClass::shader_resource,.binding=7};
        constexpr render::ShaderBindingKey fallback_sky_specular{.register_class=render::ShaderRegisterClass::shader_resource,.binding=8};
        constexpr render::ShaderBindingKey fallback_sky_brdf{.register_class=render::ShaderRegisterClass::shader_resource,.binding=9};
        constexpr render::ShaderBindingKey fallback_ssr{.register_class=render::ShaderRegisterClass::shader_resource,.binding=10};
        constexpr render::ShaderBindingKey fallback_atmosphere_transmittance{.register_class=render::ShaderRegisterClass::shader_resource,.binding=11};
        constexpr render::ShaderBindingKey fallback_atmosphere_multiscatter{.register_class=render::ShaderRegisterClass::shader_resource,.binding=12};
        constexpr render::ShaderBindingKey fallback_cloud_volume{.register_class=render::ShaderRegisterClass::shader_resource,.binding=13};
        constexpr render::ShaderBindingKey fallback_sky_sampler{.register_class=render::ShaderRegisterClass::sampler,.binding=2};
        auto* fallback_ssr_texture = detail::runtime_screen_space_reflection_radiance(this);
        if (fallback_ssr_texture == nullptr) {
            fallback_ssr_texture = detail::runtime_screen_space_reflection_bindable_fallback(
                *this, *state_->device
            );
        }
        if (!global_environment.available ||
            !global_environment.irradiance || !global_environment.specular ||
            !global_environment.brdf_lut || !global_environment.sampler ||
            fallback_ssr_texture == nullptr ||
            !commands->set_graphics_texture(fallback_sky_irradiance, *global_environment.irradiance) ||
            !commands->set_graphics_texture(fallback_sky_specular, *global_environment.specular) ||
            !commands->set_graphics_texture(fallback_sky_brdf, *global_environment.brdf_lut) ||
            !commands->set_graphics_texture(fallback_ssr, *fallback_ssr_texture) ||
            !commands->set_graphics_texture(fallback_atmosphere_transmittance,
                atmosphere_gpu.transmittance != nullptr ? *atmosphere_gpu.transmittance : *global_environment.irradiance) ||
            !commands->set_graphics_texture(fallback_atmosphere_multiscatter,
                atmosphere_gpu.multiscatter != nullptr ? *atmosphere_gpu.multiscatter : *global_environment.irradiance) ||
            !commands->set_graphics_texture(fallback_cloud_volume,
                state_->volumetric_clouds.output() != nullptr ? *state_->volumetric_clouds.output() : *global_environment.irradiance) ||
            !commands->set_graphics_sampler(fallback_sky_sampler, *global_environment.sampler)) {
            set_diagnostics(diagnostics, "VICE Runtime could not bind fallback environment lighting.");
            return false;
        }
        if (!commands->set_graphics_sampler(shadow_sampler_binding, *state_->shadow_sampler)) {
            set_diagnostics(diagnostics, "VICE Runtime could not bind fallback shadow sampler.");
            return false;
        }
        for (std::size_t batch_index = 0U; batch_index < gpu_default_batches.size(); ++batch_index) {
            auto& mesh = state_->meshes.at(gpu_default_batch_meshes[batch_index]);
            const std::uint64_t argument_offset = static_cast<std::uint64_t>(batch_index) *
                sizeof(render::IndexedIndirectDrawArguments);
            const auto range = gpu_default_batch_result.ranges[batch_index];
            if (range.capacity == 0U) continue;
            const render::BufferViewDesc batch_view{
                .offset = static_cast<std::uint64_t>(range.offset) * sizeof(std::uint32_t),
                .size = static_cast<std::uint64_t>(range.capacity) * sizeof(std::uint32_t),
                .structure_stride = sizeof(std::uint32_t),
            };
            if (!commands->set_graphics_buffer(gpu_compacted_instance_binding, *gpu_default_batch_result.compacted_instance_indices, batch_view) ||
                !commands->set_vertex_buffer(0U, *mesh.vertices) ||
                !commands->set_index_buffer(*mesh.indices, render::IndexFormat::uint32) ||
                !commands->draw_indexed_indirect(
                    *gpu_default_batch_result.indirect_arguments,
                    argument_offset
                )) {
                set_diagnostics(
                    diagnostics,
                    "VICE Runtime could not encode a GPU-driven default mesh batch."
                );
                return false;
            }
        }
    }

    if (!gpu_cluster_default_plan.batches.empty()) {
        const auto instance_table = state_->gpu_instances.result();
        const auto remapped_instances = state_->gpu_cluster_default_instances.result();
        if (instance_table.models == nullptr || remapped_instances.scene_instance_indices == nullptr ||
            gpu_cluster_default_batch_result.indirect_arguments == nullptr) {
            set_diagnostics(diagnostics, "VICE Runtime GPU default cluster resources are unavailable.");
            return false;
        }
        const render::BufferViewDesc model_view{
            .offset = 0U,
            .size = static_cast<std::uint64_t>(instances.size()) * sizeof(math::Mat4),
            .structure_stride = sizeof(math::Mat4),
        };
        const render::BufferViewDesc compacted_view{
            .offset = 0U,
            .size = static_cast<std::uint64_t>(gpu_cluster_candidates.candidates.size()) * sizeof(std::uint32_t),
            .structure_stride = sizeof(std::uint32_t),
        };
        if (!commands->set_graphics_pipeline(*state_->pipeline) ||
            !commands->set_graphics_constant_buffer(
                frame_binding, *state_->gpu_default_frame, 0U, sizeof(GpuFallbackFrame)
            ) || !commands->set_graphics_buffer(
                gpu_model_table_binding, *instance_table.models, model_view
            ) || !commands->set_graphics_buffer(
                gpu_compacted_instance_binding,
                *remapped_instances.scene_instance_indices,
                compacted_view
            )) {
            set_diagnostics(diagnostics, "VICE Runtime could not bind GPU default cluster resources.");
            return false;
        }
        for (std::size_t cascade = 0; cascade < runtime_shadow_cascade_count; ++cascade) {
            if (!commands->set_graphics_texture(shadow_texture_binding(3U, cascade), *state_->shadow_maps[cascade])) {
                set_diagnostics(diagnostics, "VICE Runtime could not bind fallback shadow cascades.");
                return false;
            }
        }
        constexpr render::ShaderBindingKey fallback_sky_irradiance{.register_class=render::ShaderRegisterClass::shader_resource,.binding=7};
        constexpr render::ShaderBindingKey fallback_sky_specular{.register_class=render::ShaderRegisterClass::shader_resource,.binding=8};
        constexpr render::ShaderBindingKey fallback_sky_brdf{.register_class=render::ShaderRegisterClass::shader_resource,.binding=9};
        constexpr render::ShaderBindingKey fallback_ssr{.register_class=render::ShaderRegisterClass::shader_resource,.binding=10};
        constexpr render::ShaderBindingKey fallback_atmosphere_transmittance{.register_class=render::ShaderRegisterClass::shader_resource,.binding=11};
        constexpr render::ShaderBindingKey fallback_atmosphere_multiscatter{.register_class=render::ShaderRegisterClass::shader_resource,.binding=12};
        constexpr render::ShaderBindingKey fallback_cloud_volume{.register_class=render::ShaderRegisterClass::shader_resource,.binding=13};
        constexpr render::ShaderBindingKey fallback_sky_sampler{.register_class=render::ShaderRegisterClass::sampler,.binding=2};
        auto* fallback_ssr_texture = detail::runtime_screen_space_reflection_radiance(this);
        if (fallback_ssr_texture == nullptr) {
            fallback_ssr_texture = detail::runtime_screen_space_reflection_bindable_fallback(
                *this, *state_->device
            );
        }
        if (!global_environment.available ||
            !global_environment.irradiance || !global_environment.specular ||
            !global_environment.brdf_lut || !global_environment.sampler ||
            fallback_ssr_texture == nullptr ||
            !commands->set_graphics_texture(fallback_sky_irradiance, *global_environment.irradiance) ||
            !commands->set_graphics_texture(fallback_sky_specular, *global_environment.specular) ||
            !commands->set_graphics_texture(fallback_sky_brdf, *global_environment.brdf_lut) ||
            !commands->set_graphics_texture(fallback_ssr, *fallback_ssr_texture) ||
            !commands->set_graphics_texture(fallback_atmosphere_transmittance,
                atmosphere_gpu.transmittance != nullptr ? *atmosphere_gpu.transmittance : *global_environment.irradiance) ||
            !commands->set_graphics_texture(fallback_atmosphere_multiscatter,
                atmosphere_gpu.multiscatter != nullptr ? *atmosphere_gpu.multiscatter : *global_environment.irradiance) ||
            !commands->set_graphics_texture(fallback_cloud_volume,
                state_->volumetric_clouds.output() != nullptr ? *state_->volumetric_clouds.output() : *global_environment.irradiance) ||
            !commands->set_graphics_sampler(fallback_sky_sampler, *global_environment.sampler)) {
            set_diagnostics(diagnostics, "VICE Runtime could not bind fallback environment lighting.");
            return false;
        }
        if (!commands->set_graphics_sampler(shadow_sampler_binding, *state_->shadow_sampler)) {
            set_diagnostics(diagnostics, "VICE Runtime could not bind fallback shadow sampler.");
            return false;
        }
        for (std::size_t batch_index = 0U; batch_index < gpu_cluster_default_plan.batches.size(); ++batch_index) {
            auto& mesh = state_->meshes.at(gpu_cluster_default_plan.batch_meshes[batch_index]);
            const std::uint64_t argument_offset = static_cast<std::uint64_t>(batch_index) *
                sizeof(render::IndexedIndirectDrawArguments);
            const auto range = gpu_cluster_default_batch_result.ranges[batch_index];
            if (range.capacity == 0U) continue;
            const render::BufferViewDesc batch_view{
                .offset = static_cast<std::uint64_t>(range.offset) * sizeof(std::uint32_t),
                .size = static_cast<std::uint64_t>(range.capacity) * sizeof(std::uint32_t),
                .structure_stride = sizeof(std::uint32_t),
            };
            if (!commands->set_graphics_buffer(gpu_compacted_instance_binding, *remapped_instances.scene_instance_indices, batch_view) ||
                !commands->set_vertex_buffer(0U, *mesh.vertices) ||
                !commands->set_index_buffer(*mesh.indices, render::IndexFormat::uint32) ||
                !commands->draw_indexed_indirect(
                    *gpu_cluster_default_batch_result.indirect_arguments,
                    argument_offset
                )) {
                set_diagnostics(diagnostics, "VICE Runtime could not encode a GPU-driven default cluster batch.");
                return false;
            }
        }
    }

    if (!gpu_pbr_plan.batches.empty()) {
        const auto instance_table = state_->gpu_instances.result();
        const auto material_scene = state_->gpu_material_scene.view();
        if (state_->gpu_pbr_pipeline == nullptr || state_->gpu_pbr_frame == nullptr ||
            instance_table.models == nullptr ||
            gpu_pbr_batch_result.compacted_instance_indices == nullptr ||
            gpu_pbr_batch_result.indirect_arguments == nullptr ||
            material_scene.materials.records == nullptr ||
            material_scene.instance_materials.records == nullptr ||
            material_scene.resources.textures.empty() ||
            material_scene.resources.samplers.empty()) {
            set_diagnostics(diagnostics, "VICE Runtime GPU PBR resources are unavailable.");
            return false;
        }

        const render::BufferViewDesc model_view{
            .offset = 0U,
            .size = static_cast<std::uint64_t>(instances.size()) * sizeof(math::Mat4),
            .structure_stride = sizeof(math::Mat4),
        };
        const render::BufferViewDesc compacted_view{
            .offset = 0U,
            .size = static_cast<std::uint64_t>(instances.size()) * sizeof(std::uint32_t),
            .structure_stride = sizeof(std::uint32_t),
        };
        const render::BufferViewDesc instance_material_view{
            .offset = 0U,
            .size = static_cast<std::uint64_t>(instances.size()) *
                sizeof(RuntimeGpuInstanceMaterialRecord),
            .structure_stride = sizeof(RuntimeGpuInstanceMaterialRecord),
        };
        const render::BufferViewDesc material_view{
            .offset = 0U,
            .size = static_cast<std::uint64_t>(material_scene.materials.material_count) *
                sizeof(RuntimeGpuMaterialRecord),
            .structure_stride = sizeof(RuntimeGpuMaterialRecord),
        };

        bool gpu_pbr_bound =
            commands->set_graphics_pipeline(*state_->gpu_pbr_pipeline) &&
            commands->set_graphics_constant_buffer(
                frame_binding, *state_->gpu_pbr_frame, 0U, sizeof(GpuPbrSceneConstants)
            ) &&
            commands->set_graphics_buffer(
                gpu_pbr_model_table_binding, *instance_table.models, model_view
            ) &&
            commands->set_graphics_buffer(
                gpu_pbr_compacted_instance_binding,
                *gpu_pbr_batch_result.compacted_instance_indices,
                compacted_view
            ) &&
            commands->set_graphics_buffer(
                gpu_pbr_instance_material_binding,
                *material_scene.instance_materials.records,
                instance_material_view
            ) &&
            commands->set_graphics_buffer(
                gpu_pbr_material_record_binding,
                *material_scene.materials.records,
                material_view
            );

        for (std::size_t texture_index = 0U;
            texture_index < material_scene.resources.textures.size() && gpu_pbr_bound;
            ++texture_index) {
            gpu_pbr_bound = material_scene.resources.textures[texture_index] != nullptr &&
                commands->set_graphics_texture(
                    gpu_pbr_material_texture_binding(static_cast<std::uint32_t>(texture_index)),
                    *material_scene.resources.textures[texture_index]
                );
        }
        for (std::size_t sampler_index = 0U;
            sampler_index < material_scene.resources.samplers.size() && gpu_pbr_bound;
            ++sampler_index) {
            gpu_pbr_bound = material_scene.resources.samplers[sampler_index] != nullptr &&
                commands->set_graphics_sampler(
                    gpu_pbr_material_sampler_binding(static_cast<std::uint32_t>(sampler_index)),
                    *material_scene.resources.samplers[sampler_index]
                );
        }

        for (std::size_t cascade_index = 0U;
            cascade_index < runtime_shadow_cascade_count && gpu_pbr_bound;
            ++cascade_index) {
            gpu_pbr_bound = state_->shadow_maps[cascade_index] != nullptr &&
                commands->set_graphics_texture(
                    gpu_pbr_lighting_texture_binding(static_cast<std::uint32_t>(cascade_index)),
                    *state_->shadow_maps[cascade_index]
                );
        }
        for (std::size_t light_slot = 0U;
            light_slot < runtime_point_shadow_light_count && gpu_pbr_bound;
            ++light_slot) {
            for (std::size_t face_index = 0U;
                face_index < runtime_point_shadow_face_count && gpu_pbr_bound;
                ++face_index) {
                const std::uint32_t binding = 4U + static_cast<std::uint32_t>(
                    light_slot * runtime_point_shadow_face_count + face_index
                );
                gpu_pbr_bound = state_->point_shadow_maps[light_slot][face_index] != nullptr &&
                    commands->set_graphics_texture(
                        gpu_pbr_lighting_texture_binding(binding),
                        *state_->point_shadow_maps[light_slot][face_index]
                    );
            }
        }
        gpu_pbr_bound = gpu_pbr_bound && state_->shadow_sampler != nullptr &&
            commands->set_graphics_sampler(
                gpu_pbr_lighting_sampler_binding(0U), *state_->shadow_sampler
            );

        render::Texture* environment_irradiance = material_scene.resources.textures.front();
        render::Texture* environment_specular = environment_irradiance;
        render::Texture* environment_brdf = environment_irradiance;
        render::Sampler* environment_sampler = material_scene.resources.samplers.front();
        if (global_environment.available) {
            environment_irradiance = global_environment.irradiance;
            environment_specular = global_environment.specular;
            environment_brdf = global_environment.brdf_lut;
            environment_sampler = global_environment.sampler;
        }
        gpu_pbr_bound = gpu_pbr_bound &&
            environment_irradiance != nullptr &&
            environment_specular != nullptr &&
            environment_brdf != nullptr &&
            environment_sampler != nullptr;
        for (std::size_t source_index = 0U; source_index < 3U && gpu_pbr_bound; ++source_index) {
            const std::uint32_t base = 16U + static_cast<std::uint32_t>(source_index) * 3U;
            const auto* local = source_index != 0U && indexed_environments[source_index - 1U].available
                ? &indexed_environments[source_index - 1U] : nullptr;
            gpu_pbr_bound =
                commands->set_graphics_texture(
                    gpu_pbr_lighting_texture_binding(base), *(local ? local->irradiance : environment_irradiance)
                ) &&
                commands->set_graphics_texture(
                    gpu_pbr_lighting_texture_binding(base + 1U), *(local ? local->specular : environment_specular)
                ) &&
                commands->set_graphics_texture(
                    gpu_pbr_lighting_texture_binding(base + 2U), *(local ? local->brdf_lut : environment_brdf)
                );
        }
        gpu_pbr_bound = gpu_pbr_bound && commands->set_graphics_sampler(
            gpu_pbr_lighting_sampler_binding(1U), *environment_sampler
        );
        gpu_pbr_bound = gpu_pbr_bound &&
            commands->set_graphics_texture(gpu_pbr_lighting_texture_binding(34U),
                atmosphere_gpu.transmittance != nullptr ? *atmosphere_gpu.transmittance : *environment_irradiance) &&
            commands->set_graphics_texture(gpu_pbr_lighting_texture_binding(35U),
                atmosphere_gpu.multiscatter != nullptr ? *atmosphere_gpu.multiscatter : *environment_irradiance) &&
            commands->set_graphics_texture(gpu_pbr_lighting_texture_binding(33U),
                state_->volumetric_clouds.output() != nullptr ? *state_->volumetric_clouds.output() : *environment_irradiance);
        if (!gpu_pbr_bound) {
            set_diagnostics(diagnostics, "VICE Runtime could not bind indexed GPU PBR resources.");
            return false;
        }

        for (std::size_t batch_index = 0U; batch_index < gpu_pbr_plan.batches.size(); ++batch_index) {
            auto& mesh = state_->meshes.at(gpu_pbr_plan.batch_meshes[batch_index]);
            const std::uint64_t argument_offset = static_cast<std::uint64_t>(batch_index) *
                sizeof(render::IndexedIndirectDrawArguments);
            const auto range = gpu_pbr_batch_result.ranges[batch_index];
            if (range.capacity == 0U) continue;
            const render::BufferViewDesc batch_view{
                .offset = static_cast<std::uint64_t>(range.offset) * sizeof(std::uint32_t),
                .size = static_cast<std::uint64_t>(range.capacity) * sizeof(std::uint32_t),
                .structure_stride = sizeof(std::uint32_t),
            };
            if (!commands->set_graphics_buffer(gpu_pbr_compacted_instance_binding, *gpu_pbr_batch_result.compacted_instance_indices, batch_view) ||
                !commands->set_vertex_buffer(0U, *mesh.vertices) ||
                !commands->set_index_buffer(*mesh.indices, render::IndexFormat::uint32) ||
                !commands->draw_indexed_indirect(
                    *gpu_pbr_batch_result.indirect_arguments,
                    argument_offset
                )) {
                set_diagnostics(diagnostics, "VICE Runtime could not encode an indexed GPU PBR batch.");
                return false;
            }
        }

        if (!gpu_cluster_pbr_plan.batches.empty()) {
            const auto remapped_instances = state_->gpu_cluster_pbr_instances.result();
            if (remapped_instances.scene_instance_indices == nullptr ||
                gpu_cluster_pbr_batch_result.indirect_arguments == nullptr) {
                set_diagnostics(diagnostics, "VICE Runtime GPU PBR cluster resources are unavailable.");
                return false;
            }
            const render::BufferViewDesc cluster_compacted_view{
                .offset = 0U,
                .size = static_cast<std::uint64_t>(gpu_cluster_candidates.candidates.size()) *
                    sizeof(std::uint32_t),
                .structure_stride = sizeof(std::uint32_t),
            };
            if (!commands->set_graphics_buffer(
                    gpu_pbr_compacted_instance_binding,
                    *remapped_instances.scene_instance_indices,
                    cluster_compacted_view
                )) {
                set_diagnostics(diagnostics, "VICE Runtime could not bind GPU PBR cluster instance indices.");
                return false;
            }
            for (std::size_t batch_index = 0U;
                 batch_index < gpu_cluster_pbr_plan.batches.size();
                 ++batch_index) {
                auto& mesh = state_->meshes.at(gpu_cluster_pbr_plan.batch_meshes[batch_index]);
                const std::uint64_t argument_offset = static_cast<std::uint64_t>(batch_index) *
                    sizeof(render::IndexedIndirectDrawArguments);
                const auto range = gpu_cluster_pbr_batch_result.ranges[batch_index];
                if (range.capacity == 0U) continue;
                const render::BufferViewDesc batch_view{
                    .offset = static_cast<std::uint64_t>(range.offset) * sizeof(std::uint32_t),
                    .size = static_cast<std::uint64_t>(range.capacity) * sizeof(std::uint32_t),
                    .structure_stride = sizeof(std::uint32_t),
                };
                if (!commands->set_graphics_buffer(gpu_pbr_compacted_instance_binding, *remapped_instances.scene_instance_indices, batch_view) ||
                    !commands->set_vertex_buffer(0U, *mesh.vertices) ||
                    !commands->set_index_buffer(*mesh.indices, render::IndexFormat::uint32) ||
                    !commands->draw_indexed_indirect(
                        *gpu_cluster_pbr_batch_result.indirect_arguments,
                        argument_offset
                    )) {
                    set_diagnostics(diagnostics, "VICE Runtime could not encode an indexed GPU PBR cluster batch.");
                    return false;
                }
            }
        }
    }

    // Camera, lighting and shadow projection data are shared by every direct
    // draw. Only object transforms and reflection probe bindings vary.
    SceneConstants legacy_frame{
        .view_projection = view_projection,
        .camera_position = {camera_position.x, camera_position.y, camera_position.z, 1.0F},
    };
    const std::size_t packed_light_count = std::min(runtime_lights.size(), max_runtime_lights);
    legacy_frame.light_metadata[0] = static_cast<float>(packed_light_count);
    for (std::size_t light_index = 0; light_index < packed_light_count; ++light_index) {
        legacy_frame.lights[light_index] = pack_scene_light(runtime_lights[light_index]);
    }
    if (shadow_view.has_value()) {
        legacy_frame.shadow_view_projection = shadow_view->cascades[0].view_projection;
        for (std::size_t cascade_index = 1; cascade_index < runtime_shadow_cascade_count; ++cascade_index) {
            legacy_frame.shadow_cascade_view_projections[cascade_index - 1U] =
                shadow_view->cascades[cascade_index].view_projection;
        }
        for (std::size_t cascade_index = 0; cascade_index < runtime_shadow_cascade_count; ++cascade_index) {
            legacy_frame.shadow_cascade_splits[cascade_index] =
                shadow_view->cascades[cascade_index].split_far;
        }
        legacy_frame.shadow_camera_forward[0] = runtime_camera.forward.x;
        legacy_frame.shadow_camera_forward[1] = runtime_camera.forward.y;
        legacy_frame.shadow_camera_forward[2] = runtime_camera.forward.z;
        legacy_frame.shadow_metadata[0] = 1.0F;
        legacy_frame.shadow_metadata[1] = static_cast<float>(shadow_view->light_index);
        legacy_frame.shadow_metadata[2] = 1.0F / static_cast<float>(runtime_shadow_map_size);
        legacy_frame.shadow_metadata[3] = 0.0015F;
    }
    legacy_frame.atmosphere_sun_direction_intensity[0] = atmosphere.sun_direction.x;
    legacy_frame.atmosphere_sun_direction_intensity[1] = atmosphere.sun_direction.y;
    legacy_frame.atmosphere_sun_direction_intensity[2] = atmosphere.sun_direction.z;
    legacy_frame.atmosphere_sun_direction_intensity[3] = atmosphere.sun_intensity;
    legacy_frame.atmosphere_sun_color[0] = atmosphere.sun_color.x;
    legacy_frame.atmosphere_sun_color[1] = atmosphere.sun_color.y;
    legacy_frame.atmosphere_sun_color[2] = atmosphere.sun_color.z;
    legacy_frame.atmosphere_sun_color[3] = atmosphere.settings.fog_base_height;
    legacy_frame.atmosphere_parameters[0] = atmosphere.settings.rayleigh_strength;
    legacy_frame.atmosphere_parameters[1] = atmosphere.settings.mie_strength;
    legacy_frame.atmosphere_parameters[2] = atmosphere.settings.mie_anisotropy;
    legacy_frame.atmosphere_parameters[3] = atmosphere.settings.aerial_density;
    legacy_frame.atmosphere_secondary[0] = atmosphere.settings.sun_angular_radius;
    legacy_frame.atmosphere_secondary[1] = atmosphere.settings.horizon_falloff;
    legacy_frame.atmosphere_secondary[2] = 1.0F;
    constexpr std::uint64_t surface_animation_period = 64U * world::world_ticks_per_second;
    legacy_frame.atmosphere_secondary[3] = static_cast<float>(
        static_cast<double>(world.world_clock().ticks % surface_animation_period) /
        static_cast<double>(surface_animation_period));
    legacy_frame.atmosphere_ground_albedo[0] = atmosphere.settings.ground_albedo.x;
    legacy_frame.atmosphere_ground_albedo[1] = atmosphere.settings.ground_albedo.y;
    legacy_frame.atmosphere_ground_albedo[2] = atmosphere.settings.ground_albedo.z;
    legacy_frame.atmosphere_ground_albedo[3] = atmosphere.settings.height_falloff;
    for (std::size_t light_slot = 0U; light_slot < point_shadow_views.size(); ++light_slot) {
        if (!point_shadow_views[light_slot].has_value()) continue;
        const auto& point_view = *point_shadow_views[light_slot];
        auto& point_constants = legacy_frame.point_shadows[light_slot];
        point_constants.metadata[0] = 1.0F;
        point_constants.metadata[1] = static_cast<float>(point_view.light_index);
        point_constants.metadata[2] = point_view.range;
        point_constants.metadata[3] = 1.0F / static_cast<float>(runtime_point_shadow_map_size);
        point_constants.face_view_projections = point_view.face_view_projections;
    }
    legacy_frame.ambient_occlusion_metadata[1] =
        detail::runtime_screen_space_reflection_radiance(this) != nullptr ? 2.0F : 0.0F;
    legacy_frame.ambient_occlusion_metadata[3] = static_cast<float>(lighting_view_);
    render::GraphicsPipeline* legacy_pipeline = nullptr;
    std::array<world::ResourceId, 3U> last_profile_environments{};

    const float viewport_margin = 4.0F * std::tan(runtime_camera.camera.vertical_fov_radians * 0.5F) /
        static_cast<float>(metrics.drawable_height);
    for (std::size_t index = 0; index < instances.size(); ++index) {
        if (hidden(index)) continue;
        const auto& instance = instances[index];
        if (!instance.material.has_value()) continue;
        const auto* const direct_material = state_->materials.catalog().find(*instance.material);
        if (direct_material != nullptr &&
            render::render_material_uses_gpu_scene_pbr(direct_material->asset.version)) {
            continue;
        }
        auto sphere = visibility_spheres[index];
        // This path uses jittered raster coordinates. Pad the world-space
        // bounds for subpixel projection movement before excluding the draw.
        sphere.radius += viewport_margin *
            (std::sqrt(math::dot(sphere.center, sphere.center)) + sphere.radius);
        if (!runtime_visibility_intersects(visibility_frustum, sphere)) continue;
        render::GraphicsPipeline* pipeline = state_->pipeline.get();
        detail::RuntimeMaterialBinding material_state{};
        if (instance.material.has_value()) {
            material_state = state_->materials.find(*instance.material);
            pipeline = material_state.pipeline;
        }

        std::array<detail::RuntimeEnvironmentBinding, 3U> environment_sources{};
        std::array<std::optional<std::size_t>, 3U> environment_probe_indices{};
        std::array<float, 3U> environment_weights{};
        if (material_state.environment_source_count > 0U) {
            struct WeightedEnvironment {
                detail::RuntimeEnvironmentBinding binding{};
                std::optional<std::size_t> probe_index;
                float weight = 0.0F;
            };
            std::array<WeightedEnvironment, runtime_local_reflection_probe_count + 1U> storage{};
            std::size_t environment_count = 0U;
            // Blender assemblies often keep their origin at the district
            // datum, far from a storefront's actual glass. Select at the
            // transformed surface bounds in the camera-relative frame.
            const world::GlobalPosition surface_center{
                camera_global_position.x + sphere.center.x,
                camera_global_position.y + sphere.center.y,
                camera_global_position.z + sphere.center.z,
            };
            const auto blend = select_runtime_reflection_probes(surface_center, reflection_probes);
            for (std::size_t probe_index = 0U; probe_index < blend.local_environments.size(); ++probe_index) {
                if (!blend.local_environments[probe_index].has_value() || blend.local_weights[probe_index] <= 0.0F) continue;
                const auto local = state_->environment.binding(*blend.local_environments[probe_index]);
                const auto selected_probe = blend.local_probe_indices[probe_index];
                if (local.available && selected_probe.has_value() && *selected_probe < reflection_probes.size()) {
                    storage[environment_count++] = {local, selected_probe, blend.local_weights[probe_index]};
                }
            }
            if (global_environment.available && blend.global_weight > 0.0F) {
                storage[environment_count++] = {global_environment, std::nullopt, blend.global_weight};
            }
            const auto weighted = std::span{storage}.first(environment_count);
            if (weighted.empty()) {
                set_diagnostics(diagnostics,
                    "Environment-aware material has no global or local environment for mesh `" +
                    instance.mesh.value.to_string() + "`.");
                return false;
            }
            float total_weight = 0.0F;
            for (const auto& source : weighted) total_weight += source.weight;
            if (total_weight <= 0.0F) total_weight = 1.0F;
            for (auto& source : weighted) source.weight /= total_weight;
            std::sort(weighted.begin(), weighted.end(), [](const auto& left, const auto& right) {
                return left.weight > right.weight;
            });
            if (material_state.environment_source_count == 1U) {
                environment_sources[0] = weighted.front().binding;
                environment_probe_indices[0] = weighted.front().probe_index;
                environment_weights[0] = 1.0F;
            } else {
                const std::size_t count = std::min<std::size_t>(3U, weighted.size());
                for (std::size_t source_index = 0U; source_index < count; ++source_index) {
                    environment_sources[source_index] = weighted[source_index].binding;
                    environment_probe_indices[source_index] = weighted[source_index].probe_index;
                    environment_weights[source_index] = weighted[source_index].weight;
                }
                for (std::size_t source_index = count; source_index < 3U; ++source_index) {
                    environment_sources[source_index] = environment_sources[0];
                    environment_probe_indices[source_index].reset();
                    environment_weights[source_index] = 0.0F;
                }
            }
        }

        auto constants = legacy_frame;
        auto* skin_radiance = material_state.skin_guide_pipeline
            ? detail::runtime_ray_diffuse_gi_gpu_pbr_radiance(this) : nullptr;
        auto* skin_guide = skin_radiance
            ? detail::runtime_reflection_surface_guide_texture(this) : nullptr;
        constants.ambient_occlusion_metadata[2] = skin_radiance && skin_guide ? 1.0F : 0.0F;
        constants.model = gpu_instance_models[index];
        const auto write_environment_metadata = [](float (&metadata)[4],
            const detail::RuntimeEnvironmentBinding& environment, const float weight) {
            if (!environment.available) return;
            metadata[0] = environment.intensity;
            metadata[1] = environment.rotation_radians;
            metadata[2] = environment.max_specular_lod;
            metadata[3] = weight;
        };
        write_environment_metadata(constants.environment_metadata, environment_sources[0], environment_weights[0]);
        write_environment_metadata(constants.environment_secondary_metadata, environment_sources[1], environment_weights[1]);
        write_environment_metadata(constants.environment_tertiary_metadata, environment_sources[2], environment_weights[2]);
        for (std::size_t source_index = 0U; source_index < environment_probe_indices.size(); ++source_index) {
            const auto probe_index = environment_probe_indices[source_index];
            if (!probe_index.has_value() || *probe_index >= reflection_probes.size()) continue;
            const auto& probe = reflection_probes[*probe_index];
            auto& projection = constants.environment_projections[source_index];
            projection.probe_from_model = reflection_probe_from_model(instance, probe);
            projection.half_extents_enabled[0] = probe.probe.half_extents.x * probe.authored.scale.x;
            projection.half_extents_enabled[1] = probe.probe.half_extents.y * probe.authored.scale.y;
            projection.half_extents_enabled[2] = probe.probe.half_extents.z * probe.authored.scale.z;
            projection.half_extents_enabled[3] = 1.0F;
            projection.rotation[0] = probe.authored.rotation.x;
            projection.rotation[1] = probe.authored.rotation.y;
            projection.rotation[2] = probe.authored.rotation.z;
            projection.rotation[3] = probe.authored.rotation.w;
        }
        constants.atmosphere_camera_from_model = gpu_cluster_models[index];
        for (std::size_t light_slot = 0U; light_slot < point_shadow_views.size(); ++light_slot) {
            if (!point_shadow_views[light_slot]) continue;
            constants.point_shadows[light_slot].model_to_light = runtime_model_matrix_relative_to(
                instance, point_shadow_views[light_slot]->global_position
            );
        }
        const auto slice = state_->direct_scene_constants.upload(*state_->device, constants);
        if (slice.buffer == nullptr) {
            set_diagnostics(diagnostics, "VICE Runtime could not update scene constants.");
            return false;
        }

        if (pipeline == nullptr || (legacy_pipeline != pipeline && !commands->set_graphics_pipeline(*pipeline))) {
            set_diagnostics(diagnostics, "VICE Runtime could not bind a scene material pipeline.");
            return false;
        }
        legacy_pipeline = pipeline;

        auto& mesh = state_->meshes.at(instance.mesh);
        if (!commands->set_vertex_buffer(0U, *mesh.vertices) ||
            (material_state.authored_tangent_stream && (!mesh.authored_tangent_vertices ||
                !commands->set_vertex_buffer(1U, *mesh.authored_tangent_vertices))) ||
            !commands->set_index_buffer(*mesh.indices, render::IndexFormat::uint32) ||
            !commands->set_graphics_constant_buffer(
                frame_binding,
                *slice.buffer,
                slice.offset,
                sizeof(SceneConstants)
            )) {
            set_diagnostics(
                diagnostics,
                "VICE Runtime could not bind mesh `" + instance.mesh.value.to_string() + "`."
            );
            return false;
        }
        if (material_state.constants != nullptr &&
            !commands->set_graphics_constant_buffer(
                material_binding,
                *material_state.constants,
                0,
                material_state.constants_size
            )) {
            set_diagnostics(
                diagnostics,
                "VICE Runtime could not bind render material constants for mesh `" +
                    instance.mesh.value.to_string() + "`."
            );
            return false;
        }
        if (material_state.base_color_texture != nullptr &&
            (!commands->set_graphics_texture(
                base_color_texture_binding,
                *material_state.base_color_texture
            ) || material_state.sampler == nullptr ||
            !commands->set_graphics_sampler(material_sampler_binding, *material_state.sampler))) {
            set_diagnostics(
                diagnostics,
                "VICE Runtime could not bind the PBR texture and sampler for mesh `" +
                    instance.mesh.value.to_string() + "`."
            );
            return false;
        }
        if (material_state.normal_texture != nullptr &&
            (!commands->set_graphics_texture(normal_texture_binding, *material_state.normal_texture) ||
                material_state.orm_texture == nullptr ||
                !commands->set_graphics_texture(orm_texture_binding, *material_state.orm_texture) ||
                material_state.emissive_texture == nullptr ||
                !commands->set_graphics_texture(emissive_texture_binding, *material_state.emissive_texture))) {
            set_diagnostics(
                diagnostics,
                "VICE Runtime could not bind V3 normal/ORM/emissive textures for mesh `" +
                    instance.mesh.value.to_string() + "`."
            );
            return false;
        }
        if (material_state.skin_gi_bindings) {
            constexpr render::ShaderBindingKey skin_gi_binding{
                .register_class = render::ShaderRegisterClass::shader_resource, .binding = 30U,
            };
            constexpr render::ShaderBindingKey skin_guide_binding{
                .register_class = render::ShaderRegisterClass::shader_resource, .binding = 31U,
            };
            auto* radiance = skin_radiance ? skin_radiance : material_state.base_color_texture;
            auto* guide = skin_guide ? skin_guide : material_state.base_color_texture;
            if (!radiance || !guide ||
                !(commands->set_graphics_texture(skin_gi_binding, *radiance)) ||
                !(commands->set_graphics_texture(skin_guide_binding, *guide))) {
                set_diagnostics(diagnostics, "Could not bind V3 skin diffuse lighting."); return false;
            }
        }
        if (material_state.directional_shadow_cascade_count > 0U) {
            const std::size_t cascade_count = std::min<std::size_t>(
                material_state.directional_shadow_cascade_count,
                runtime_shadow_cascade_count
            );
            bool shadows_bound = state_->shadow_sampler != nullptr;
            for (std::size_t cascade_index = 0; cascade_index < cascade_count && shadows_bound; ++cascade_index) {
                shadows_bound = commands->set_graphics_texture(
                    shadow_texture_binding(material_state.shadow_texture_binding_base, cascade_index),
                    *state_->shadow_maps[cascade_index]
                );
            }
            shadows_bound = shadows_bound && commands->set_graphics_sampler(
                shadow_sampler_binding,
                *state_->shadow_sampler
            );
            if (!shadows_bound) {
                set_diagnostics(
                    diagnostics,
                    "VICE Runtime could not bind directional shadow cascades for mesh `" +
                        instance.mesh.value.to_string() + "`."
                );
                return false;
            }
        }
        if (material_state.point_shadow_light_capacity > 0U) {
            const std::size_t point_light_count = std::min<std::size_t>(
                material_state.point_shadow_light_capacity, runtime_point_shadow_light_count
            );
            bool point_shadows_bound = state_->shadow_sampler != nullptr;
            for (std::size_t light_slot = 0U; light_slot < point_light_count && point_shadows_bound; ++light_slot) {
                for (std::size_t face_index = 0U;
                     face_index < runtime_point_shadow_face_count && point_shadows_bound; ++face_index) {
                    point_shadows_bound = commands->set_graphics_texture(
                        point_shadow_texture_binding(
                            material_state.point_shadow_texture_binding_base, light_slot, face_index
                        ),
                        *state_->point_shadow_maps[light_slot][face_index]
                    );
                }
            }
            point_shadows_bound = point_shadows_bound && commands->set_graphics_sampler(
                shadow_sampler_binding, *state_->shadow_sampler
            );
            if (!point_shadows_bound) {
                set_diagnostics(diagnostics,
                    "VICE Runtime could not bind point-light shadow faces for mesh `" +
                    instance.mesh.value.to_string() + "`.");
                return false;
            }
        }
        if (material_state.environment_source_count > 0U) {
            bool environment_bound = true;
            for (std::size_t source_index = 0U;
                 source_index < material_state.environment_source_count && environment_bound;
                 ++source_index) {
                const auto& environment = environment_sources[source_index];
                const bool uses_brdf = (material_state.environment_brdf_mask & (1U << source_index)) != 0U;
                environment_bound = environment.available && environment.irradiance != nullptr &&
                    environment.specular != nullptr &&
                    commands->set_graphics_texture(environment_texture_binding(source_index, 0U), *environment.irradiance) &&
                    commands->set_graphics_texture(environment_texture_binding(source_index, 1U), *environment.specular) &&
                    (!uses_brdf || (environment.brdf_lut != nullptr &&
                     commands->set_graphics_texture(environment_texture_binding(source_index, 2U), *environment.brdf_lut)));
            }
            environment_bound = environment_bound && environment_sources[0].sampler != nullptr &&
                commands->set_graphics_sampler(environment_sampler_binding, *environment_sources[0].sampler);
            if (!environment_bound) {
                set_diagnostics(diagnostics,
                    "VICE Runtime could not bind reflection environments for mesh `" +
                    instance.mesh.value.to_string() + "`.");
                return false;
            }
        }
        {
            constexpr render::ShaderBindingKey ssr_binding{
                .register_class = render::ShaderRegisterClass::shader_resource,
                .binding = 32U,
            };
            auto* ssr = detail::runtime_screen_space_reflection_radiance(this);
            auto* fallback = detail::runtime_screen_space_reflection_bindable_fallback(
                *this, *state_->device
            );
            render::Texture* bound = ssr != nullptr ? ssr : fallback;
            if (bound == nullptr) bound = material_state.base_color_texture;
            if (material_state.screen_space_reflection_binding && bound != nullptr &&
                !commands->set_graphics_texture(ssr_binding, *bound)) {
                set_diagnostics(diagnostics, "VICE Runtime could not bind screen-space reflections.");
                return false;
            }
        }
        if (!commands->draw_indexed(mesh.index_count)) {
            set_diagnostics(
                diagnostics,
                "VICE Runtime could not encode mesh `" + instance.mesh.value.to_string() + "`."
            );
            return false;
        }
        ++frame_profile_.legacy_color_draws;
        if (profile_legacy_forward_) {
            std::array<world::ResourceId, 3U> environments{};
            for (std::size_t source = 0; source < environments.size(); ++source) {
                environments[source] = environment_sources[source].resource_id;
            }
            const bool masked = state_->materials.casts_masked_directional_shadows(*instance.material);
            const bool starts_run = masked && (legacy_forward_profile_.empty() ||
                !legacy_forward_profile_.back().masked ||
                legacy_forward_profile_.back().mesh != instance.mesh ||
                legacy_forward_profile_.back().material != *instance.material ||
                last_profile_environments != environments);
            legacy_forward_profile_.push_back({
                .mesh = instance.mesh,
                .material = *instance.material,
                .material_version = direct_material == nullptr ? 0U : direct_material->asset.version,
                .index_count = mesh.index_count,
                .masked = masked,
                .starts_masked_run = starts_run,
            });
            last_profile_environments = environments;
        }
    }

    // Indexed geometric foliage joins the same opaque HDR/depth path as scene meshes.
    if (state_->foliage_submission.has_value()) {
        if (state_->foliage_renderer == nullptr) {
            auto foliage_renderer = std::make_unique<RuntimeFoliageRenderer>();
            if (!foliage_renderer->initialize(
                    *state_->device, scene_color->format(), diagnostics
                )) {
                return false;
            }
            state_->foliage_renderer = std::move(foliage_renderer);
        }
        const auto foliage_draw = state_->foliage_renderer->draw(
            *commands, state_->last_reality_matrix, make_foliage_render_desc()
        );
        if (!foliage_draw) {
            set_diagnostics(
                diagnostics,
                "VICE Runtime could not draw Reality Matrix foliage: " +
                    foliage_draw.diagnostics
            );
            return false;
        }
    }

    // Water is blended after opaque forward geometry while the authoritative
    // HDR color/depth pass is still open. The water sampler consumes the exact
    // Reality Matrix snapshot already evaluated for this rendered frame.
    if (state_->water_surface_desc.has_value()) {
        if (state_->water_surface_renderer == nullptr) {
            auto water_renderer = std::make_unique<RuntimeWaterSurfaceRenderer>();
            if (!water_renderer->initialize(
                    *state_->device, scene_color->format(), diagnostics
                )) {
                return false;
            }
            state_->water_surface_renderer = std::move(water_renderer);
        }
        const RuntimeWaterSurfaceRenderResult water_draw =
            state_->water_surface_renderer->draw(
                *commands, state_->last_reality_matrix, *state_->water_surface_desc
            );
        if (!water_draw) {
            set_diagnostics(
                diagnostics,
                "VICE Runtime could not draw the Reality Matrix water surface: " +
                    water_draw.diagnostics
            );
            return false;
        }
    }

    if (!commands->end_render_pass() ||
        !detail::runtime_gpu_material_end_render_pass_hook(*commands)) {
        set_diagnostics(diagnostics, "VICE Runtime could not finish the HDR scene render pass.");
        return false;
    }


    // Frames without a camera depth prepass preserve the legacy post-HDR motion timing.
    if (!motion_vectors_encoded && !encode_motion_vectors()) {
        return false;
    }
    if (state_->water_surface_desc.has_value()) {
        state_->previous_water_surface_desc = state_->water_surface_desc;
    }

    const RuntimePostProcessFrame post_process_frame{
        .scene_color = scene_color,
        .previous_scene_color = previous_scene_color,
        .motion_vectors = state_->motion_vectors.get(),
        .depth = current_depth,
        .previous_depth = previous_depth,
        .temporal = temporal_frame,
    };

    render::Texture* working_color = post_process_frame.scene_color;
    bool temporal_resolved = false;
    bool temporal_upscaled = false;
    const bool replace_taa_with_temporal_upscale = temporal_upscale_this_frame;
    bool presented = false;
    for (const auto& pass_desc : state_->post_process_plan) {
        if (!pass_desc.enabled) continue;
        switch (pass_desc.pass) {
        case RuntimePostProcessPass::temporal_resolve: {
            if (replace_taa_with_temporal_upscale) {
                // Temporal upscaling reconstructs and antialiases later. Skip the
                // engine TAA resolve so the frame does not pay for both.
                break;
            }
            if (post_process_frame.scene_color == nullptr ||
                post_process_frame.previous_scene_color == nullptr ||
                post_process_frame.motion_vectors == nullptr || post_process_frame.depth == nullptr ||
                post_process_frame.previous_depth == nullptr || temporal_output == nullptr) {
                set_diagnostics(diagnostics, "VICE Runtime TAA inputs are unavailable.");
                return false;
            }

            const TaaConstants taa_constants{
                .texel_size = {
                    1.0F / static_cast<float>(metrics.drawable_width),
                    1.0F / static_cast<float>(metrics.drawable_height),
                },
                .history_weight = render_diagnostics_.temporal_antialiasing ? 0.84F : 0.0F,
                .depth_relative_tolerance = 0.01F,
                .history_valid = temporal_frame.history_valid ? 1.0F : 0.0F,
                .motion_rejection = 32.0F,
                .jitter_delta_uv = {
                    0.5F * (temporal_frame.jitter.x_ndc - temporal_frame.previous_jitter.x_ndc),
                    -0.5F * (temporal_frame.jitter.y_ndc - temporal_frame.previous_jitter.y_ndc),
                },
                .depth_range = {runtime_camera.camera.near_plane, runtime_camera.camera.far_plane},
                .reactive_transparency = render_diagnostics_.reactive_transparency && instances.size() > opaque_count
                    ? 1.0F : 0.0F,
                .current_jitter = {
                    0.5F * temporal_frame.jitter.x_ndc,
                    -0.5F * temporal_frame.jitter.y_ndc,
                },
            };
            if (!state_->taa_constants->write(
                    0U,
                    std::as_bytes(std::span{&taa_constants, 1})
                )) {
                set_diagnostics(diagnostics, "VICE Runtime could not update TAA constants.");
                return false;
            }

            render::RenderPassDesc taa_pass;
            taa_pass.clear_color = render::Color{0.0F, 0.0F, 0.0F, 1.0F};
            if (!commands->begin_render_pass(*temporal_output, taa_pass) ||
                !commands->set_viewport(render::Viewport{
                    .width = static_cast<float>(metrics.drawable_width),
                    .height = static_cast<float>(metrics.drawable_height),
                }) ||
                !commands->set_scissor_rect(render::ScissorRect{
                    .width = metrics.drawable_width,
                    .height = metrics.drawable_height,
                }) ||
                !commands->set_graphics_pipeline(*state_->taa_pipeline) ||
                !commands->set_graphics_constant_buffer(
                    detail::taa_constants_binding,
                    *state_->taa_constants,
                    0U,
                    sizeof(TaaConstants)
                ) ||
                !commands->set_graphics_texture(
                    detail::taa_current_color_binding,
                    *post_process_frame.scene_color
                ) ||
                !commands->set_graphics_texture(
                    detail::taa_history_color_binding,
                    *post_process_frame.previous_scene_color
                ) ||
                !commands->set_graphics_texture(
                    detail::taa_motion_binding,
                    *post_process_frame.motion_vectors
                ) ||
                !commands->set_graphics_texture(
                    detail::taa_current_depth_binding,
                    *post_process_frame.depth
                ) ||
                !commands->set_graphics_texture(
                    detail::taa_previous_depth_binding,
                    *post_process_frame.previous_depth
                ) ||
                !commands->set_graphics_sampler(
                    detail::taa_linear_sampler_binding,
                    *state_->taa_linear_sampler
                ) ||
                !commands->set_graphics_sampler(
                    detail::taa_point_sampler_binding,
                    *state_->taa_point_sampler
                ) ||
                !commands->draw(3U) || !commands->end_render_pass()) {
                set_diagnostics(diagnostics, "VICE Runtime could not execute the TAA resolve pass.");
                return false;
            }
            working_color = temporal_output;
            temporal_resolved = true;
            break;
        }
        case RuntimePostProcessPass::bloom: {
            if (working_color == nullptr || state_->bloom_width == 0U || state_->bloom_height == 0U) {
                set_diagnostics(diagnostics, "VICE Runtime bloom inputs are unavailable.");
                return false;
            }

            render::RenderPassDesc bloom_pass;
            bloom_pass.clear_color = render::Color{0.0F, 0.0F, 0.0F, 1.0F};
            const render::Viewport bloom_viewport{
                .width = static_cast<float>(state_->bloom_width),
                .height = static_cast<float>(state_->bloom_height),
            };
            const render::ScissorRect bloom_scissor{
                .width = state_->bloom_width,
                .height = state_->bloom_height,
            };

            if (!commands->begin_render_pass(*state_->bloom_extract, bloom_pass) ||
                !commands->set_viewport(bloom_viewport) ||
                !commands->set_scissor_rect(bloom_scissor) ||
                !commands->set_graphics_pipeline(*state_->bloom_extract_pipeline) ||
                !commands->set_graphics_constant_buffer(
                    detail::bloom_constants_binding,
                    *state_->bloom_constants[0],
                    0U,
                    sizeof(BloomConstants)
                ) ||
                !commands->set_graphics_texture(detail::bloom_source_binding, *working_color) ||
                !commands->set_graphics_texture(
                    detail::bloom_exposure_binding,
                    *state_->exposure_history[1U - state_->exposure_write_index]
                ) ||
                !commands->set_graphics_sampler(detail::bloom_sampler_binding, *state_->bloom_sampler) ||
                !commands->draw(3U) || !commands->end_render_pass()) {
                set_diagnostics(diagnostics, "VICE Runtime could not execute bloom highlight extraction.");
                return false;
            }

            if (!commands->begin_render_pass(*state_->bloom_blur, bloom_pass) ||
                !commands->set_viewport(bloom_viewport) ||
                !commands->set_scissor_rect(bloom_scissor) ||
                !commands->set_graphics_pipeline(*state_->bloom_blur_pipeline) ||
                !commands->set_graphics_constant_buffer(
                    detail::bloom_constants_binding,
                    *state_->bloom_constants[1],
                    0U,
                    sizeof(BloomConstants)
                ) ||
                !commands->set_graphics_texture(detail::bloom_source_binding, *state_->bloom_extract) ||
                !commands->set_graphics_texture(
                    detail::bloom_exposure_binding,
                    *state_->exposure_history[1U - state_->exposure_write_index]
                ) ||
                !commands->set_graphics_sampler(detail::bloom_sampler_binding, *state_->bloom_sampler) ||
                !commands->draw(3U) || !commands->end_render_pass()) {
                set_diagnostics(diagnostics, "VICE Runtime could not execute horizontal bloom blur.");
                return false;
            }

            if (!commands->begin_render_pass(*state_->bloom_extract, bloom_pass) ||
                !commands->set_viewport(bloom_viewport) ||
                !commands->set_scissor_rect(bloom_scissor) ||
                !commands->set_graphics_pipeline(*state_->bloom_blur_pipeline) ||
                !commands->set_graphics_constant_buffer(
                    detail::bloom_constants_binding,
                    *state_->bloom_constants[2],
                    0U,
                    sizeof(BloomConstants)
                ) ||
                !commands->set_graphics_texture(detail::bloom_source_binding, *state_->bloom_blur) ||
                !commands->set_graphics_texture(
                    detail::bloom_exposure_binding,
                    *state_->exposure_history[1U - state_->exposure_write_index]
                ) ||
                !commands->set_graphics_sampler(detail::bloom_sampler_binding, *state_->bloom_sampler) ||
                !commands->draw(3U) || !commands->end_render_pass()) {
                set_diagnostics(diagnostics, "VICE Runtime could not execute vertical bloom blur.");
                return false;
            }

            render::RenderPassDesc composite_pass;
            composite_pass.clear_color = render::Color{0.0F, 0.0F, 0.0F, 1.0F};
            if (!commands->begin_render_pass(*state_->bloom_composite, composite_pass) ||
                !commands->set_viewport(render::Viewport{
                    .width = static_cast<float>(metrics.drawable_width),
                    .height = static_cast<float>(metrics.drawable_height),
                }) ||
                !commands->set_scissor_rect(render::ScissorRect{
                    .width = metrics.drawable_width,
                    .height = metrics.drawable_height,
                }) ||
                !commands->set_graphics_pipeline(*state_->bloom_composite_pipeline) ||
                !commands->set_graphics_constant_buffer(
                    detail::bloom_constants_binding,
                    *state_->bloom_constants[3],
                    0U,
                    sizeof(BloomConstants)
                ) ||
                !commands->set_graphics_texture(detail::bloom_source_binding, *working_color) ||
                !commands->set_graphics_texture(detail::bloom_texture_binding, *state_->bloom_extract) ||
                !commands->set_graphics_texture(
                    detail::bloom_exposure_binding,
                    *state_->exposure_history[1U - state_->exposure_write_index]
                ) ||
                !commands->set_graphics_sampler(detail::bloom_sampler_binding, *state_->bloom_sampler) ||
                !commands->draw(3U) || !commands->end_render_pass()) {
                set_diagnostics(diagnostics, "VICE Runtime could not composite HDR bloom.");
                return false;
            }
            working_color = state_->bloom_composite.get();
            break;
        }
        case RuntimePostProcessPass::tone_map: {
            if (presented || working_color == nullptr) {
                set_diagnostics(diagnostics, "VICE Runtime post-process plan has an invalid tone-map pass.");
                return false;
            }
            auto& metered = *state_->exposure_history[state_->exposure_write_index];
            const auto tick = world.world_clock().ticks;
            const bool continuous = state_->exposure_tick && tick >= *state_->exposure_tick;
            const float elapsed = continuous ? std::min(0.25F,static_cast<float>(
                static_cast<double>(tick - *state_->exposure_tick) /
                static_cast<double>(world::world_ticks_per_second))) : 0.0F;
            const float adaptation_speed = [&]() {
                switch (state_->visual_quality.tier) {
                    case RenderQualityTier::low: return 0.75F;
                    case RenderQualityTier::high: return 1.35F;
                    case RenderQualityTier::ultra: return 1.7F;
                    case RenderQualityTier::medium:
                    case RenderQualityTier::automatic:
                    default: return 1.0F;
                }
            }();
            const std::array meter_parameters{elapsed,continuous ? 1.0F : 0.0F,
                                               state_->adapt_exposure ? 1.0F : 0.0F, adaptation_speed};
            render::RenderPassDesc meter_pass;
            meter_pass.clear_color = render::Color{1,0,0,1};
            if (!state_->exposure_meter_constants->write(0U,std::as_bytes(std::span{meter_parameters})) ||
                !commands->begin_render_pass(metered,meter_pass) ||
                !commands->set_viewport(render::Viewport{.width = 1, .height = 1}) ||
                !commands->set_scissor_rect(render::ScissorRect{.width = 1, .height = 1}) ||
                !commands->set_graphics_pipeline(*state_->exposure_meter_pipeline) ||
                !commands->set_graphics_constant_buffer(tone_map_constants_binding,
                    *state_->exposure_meter_constants,0U,sizeof(ToneMapConstants)) ||
                !commands->set_graphics_texture(tone_map_scene_texture_binding,*state_->scene_color) ||
                !commands->set_graphics_texture(exposure_texture_binding,
                    *state_->exposure_history[1U-state_->exposure_write_index]) ||
                !commands->set_graphics_sampler(tone_map_sampler_binding,*state_->tone_map_sampler) ||
                !commands->draw(3U) || !commands->end_render_pass()) {
                set_diagnostics(diagnostics, "VICE Runtime could not meter HDR scene luminance.");
                return false;
            }
            state_->exposure_tick = tick;
            state_->exposure_write_index = 1U-state_->exposure_write_index;
            if (working_color != nullptr &&
                (working_color->width() != output_metrics.drawable_width ||
                    working_color->height() != output_metrics.drawable_height) &&
                state_->upscaler != nullptr) {
                if (!state_->presentation_hdr ||
                    state_->presentation_hdr->width() != output_metrics.drawable_width ||
                    state_->presentation_hdr->height() != output_metrics.drawable_height) {
                    state_->presentation_hdr = state_->device->create_texture(render::TextureDesc{
                        .width = output_metrics.drawable_width,
                        .height = output_metrics.drawable_height,
                        .format = render::TextureFormat::rgba16_float,
                        .usage = render::TextureUsage::color_attachment |
                            render::TextureUsage::sampled | render::TextureUsage::storage,
                        .debug_name = "VICE Runtime presentation HDR",
                    });
                }
                render::UpscalerDesc upscaler_desc{
                    .kind = state_->upscaler->kind(),
                    .color_format = render::TextureFormat::rgba16_float,
                    .input_width = working_color->width(),
                    .input_height = working_color->height(),
                    .output_width = output_metrics.drawable_width,
                    .output_height = output_metrics.drawable_height,
                };
                const auto encode_upscale = [&]() -> bool {
                    return state_->presentation_hdr &&
                        state_->upscaler->configure(upscaler_desc, diagnostics) &&
                        state_->upscaler->encode(
                            *commands,
                            render::UpscaleFrame{
                                .color = working_color,
                                .depth = current_depth,
                                .motion = state_->motion_vectors.get(),
                                .output = state_->presentation_hdr.get(),
                                .content_width = working_color->width(),
                                .content_height = working_color->height(),
                                .jitter_x = temporal_frame.jitter.x_pixels,
                                .jitter_y = temporal_frame.jitter.y_pixels,
                                .reset = !temporal_frame.history_valid,
                            },
                            diagnostics
                        );
                };
                if (!encode_upscale()) {
                    if (state_->upscaler == nullptr || !state_->upscaler->temporal()) {
                        set_diagnostics(diagnostics, "VICE Runtime could not upscale the HDR scene.");
                        return false;
                    }
                    state_->upscaler = render::create_upscaler(
                        *state_->device,
                        render::UpscalerKind::spatial
                    );
                    upscaler_desc.kind = state_->upscaler != nullptr
                        ? state_->upscaler->kind()
                        : render::UpscalerKind::spatial;
                    if (state_->upscaler == nullptr || !encode_upscale()) {
                        set_diagnostics(diagnostics, "VICE Runtime could not upscale the HDR scene.");
                        return false;
                    }
                }
                working_color = state_->presentation_hdr.get();
                temporal_upscaled = state_->upscaler->temporal();
            }
            render::RenderPassDesc presentation_pass;
            presentation_pass.clear_color = render::Color{0.0F, 0.0F, 0.0F, 1.0F};
            const bool began = target != nullptr
                ? commands->begin_render_pass(*target, presentation_pass)
                : commands->begin_render_pass(*swapchain, presentation_pass);
            // Only the terminal presentation raster uses native drawable
            // pixels. The source is already resolved/bloom-composited HDR at
            // scene resolution; the existing linear sampler enlarges it.
            if (!began ||
                !commands->set_viewport(render::Viewport{
                    .width = static_cast<float>(output_metrics.drawable_width),
                    .height = static_cast<float>(output_metrics.drawable_height),
                }) ||
                !commands->set_scissor_rect(render::ScissorRect{
                    .width = output_metrics.drawable_width,
                    .height = output_metrics.drawable_height,
                }) ||
                !commands->set_graphics_pipeline(*state_->tone_map_pipeline) ||
                !commands->set_graphics_constant_buffer(
                    tone_map_constants_binding,
                    *state_->tone_map_constants,
                    0U,
                    sizeof(ToneMapConstants)
                ) ||
                !commands->set_graphics_texture(
                    tone_map_scene_texture_binding,
                    *working_color
                ) ||
                !commands->set_graphics_texture(exposure_texture_binding,metered) ||
                !commands->set_graphics_sampler(
                    tone_map_sampler_binding,
                    *state_->tone_map_sampler
                ) ||
                !commands->draw(3U) ||
                !commands->end_render_pass() ||
                (swapchain != nullptr && !commands->present(*swapchain))) {
                set_diagnostics(diagnostics, "VICE Runtime could not execute the tone-map presentation pass.");
                return false;
            }
            presented = true;
            break;
        }
        }
    }
    if (!presented) {
        set_diagnostics(diagnostics, "VICE Runtime post-process plan did not present the frame.");
        return false;
    }
    const bool capture_visibility = profile_visibility_ && !instances.empty() && swapchain == nullptr;
    const auto visibility_index_bytes = instances.size() * sizeof(std::uint32_t);
    constexpr auto visibility_count_bytes = 2 * sizeof(std::uint32_t);
    if (capture_visibility) {
        auto& readback = state_->visibility_profile_readback;
        const auto size = visibility_count_bytes + 2 * visibility_index_bytes;
        if (!readback || readback->size() < size) {
            readback = state_->device->create_buffer(render::BufferDesc{
                .size = size,
                .usage = render::BufferUsage::copy_destination,
                .memory = render::MemoryLocation::gpu_to_cpu,
                .debug_name = "VICE Runtime visibility profile readback",
            });
        }
        const auto frustum = state_->visibility.result();
        if (!readback || frustum.visible_count == nullptr || camera_visibility.visible_count == nullptr ||
            frustum.visible_indices == nullptr || camera_visibility.visible_indices == nullptr ||
            !commands->copy_buffer(*frustum.visible_count, 0, *readback, 0, sizeof(std::uint32_t)) ||
            !commands->copy_buffer(*camera_visibility.visible_count, 0, *readback,
                sizeof(std::uint32_t), sizeof(std::uint32_t)) ||
            !commands->copy_buffer(*frustum.visible_indices, 0, *readback,
                visibility_count_bytes, visibility_index_bytes) ||
            !commands->copy_buffer(*camera_visibility.visible_indices, 0, *readback,
                visibility_count_bytes + visibility_index_bytes, visibility_index_bytes)) {
            set_diagnostics(diagnostics, "VICE Runtime could not capture GPU visibility counters.");
            return false;
        }
    }
    const auto submit_start = Clock::now();
    frame_profile_.encode_seconds = elapsed(encode_start, submit_start);
    const auto submission = state_->device->submit(std::move(commands));
    if (submission == render::invalid_submission) {
        set_diagnostics(diagnostics, "VICE Runtime scene submission failed.");
        return false;
    }
    if (state_->planetary_terrain_cache != nullptr &&
        !state_->planetary_draw_tiles.empty()) {
        state_->planetary_terrain_cache->mark_submitted(
            state_->planetary_draw_tiles, submission
        );
    }
    if (planetary_camera_frame.has_value() &&
        state_->planetary_body.has_value() &&
        state_->planetary_body_pose.has_value()) {
        state_->previous_planetary_body = state_->planetary_body;
        state_->previous_planetary_body_pose = state_->planetary_body_pose;
        state_->previous_planetary_camera = planetary_camera_frame;
    }
    const bool defer_completion = swapchain != nullptr && target == nullptr && !capture_visibility;
    if (defer_completion) {
        auto& pending = state_->pending_frames[frame_slot];
        pending.submission = submission;
        pending.complete_ray_scene =
            render_diagnostics_.build_ray_scene && state_->ray_tracing_scene.telemetry().supported;
        pending.swap_cascades = uses_shadow_cascades;
        pending.swap_point_slots = {};
        for (std::size_t slot = 0; slot < point_shadow_views.size(); ++slot) {
            pending.swap_point_slots[slot] = point_shadow_views[slot].has_value();
        }
        pending.gpu_start = gpu_start;
        ++state_->scene_frame_index;
        frame_profile_.submit_seconds = elapsed(submit_start, Clock::now());
        frame_profile_.gpu_seconds = state_->last_completed_gpu_seconds;
    } else {
        if (!state_->device->wait_for_submission(submission)) {
            set_diagnostics(diagnostics, "VICE Runtime scene submission failed.");
            return false;
        }
        if (render_diagnostics_.build_ray_scene && state_->ray_tracing_scene.telemetry().supported &&
            !state_->ray_tracing_scene.complete_synchronous_frame(*state_->device, submission)) {
            set_diagnostics(diagnostics, "VICE Runtime could not confirm the completed ray-tracing frame.");
            return false;
        }

        for (std::size_t slot = 0; slot < point_shadow_views.size(); ++slot) {
            if (!point_shadow_views[slot]) continue;
            std::swap(state_->point_history[slot], state_->point_pending[slot]);
            for (auto& face : state_->point_history[slot]) face.valid = true;
        }
        if (uses_shadow_cascades) std::swap(state_->directional_shadow_snapshot, next_shadows);
        frame_profile_.submit_seconds = elapsed(submit_start, Clock::now());
        frame_profile_.gpu_seconds = state_->device->submitted_gpu_seconds() - gpu_start;
        state_->last_completed_gpu_seconds = frame_profile_.gpu_seconds;
    }
    if (capture_visibility) {
        auto& readback = *state_->visibility_profile_readback;
        std::array<std::uint32_t, 2> counters{};
        if (!readback.read(0, std::as_writable_bytes(std::span{counters})) ||
            counters[0] > instances.size() || counters[1] > counters[0]) {
            set_diagnostics(diagnostics, "VICE Runtime could not read GPU visibility counters.");
            return false;
        }
        frame_profile_.frustum_survivors = counters[0];
        frame_profile_.hiz_survivors = counters[1];
        std::unordered_set<world::PersistentId, world::PersistentIdHash> objects;
        objects.reserve(instances.size());
        for (const auto& instance : instances) objects.insert(instance.entity);
        frame_profile_.resident_objects = objects.size();
        const auto count_objects = [&](const auto offset, const auto count) -> std::optional<std::size_t> {
            std::vector<std::uint32_t> indices(count);
            if (count > 0 && !readback.read(offset, std::as_writable_bytes(std::span{indices}))) return {};
            objects.clear();
            for (const auto index : indices) {
                if (index >= instances.size()) return {};
                objects.insert(instances[index].entity);
            }
            return objects.size();
        };
        frame_profile_.frustum_objects = count_objects(visibility_count_bytes, counters[0]);
        frame_profile_.hiz_objects = count_objects(visibility_count_bytes + visibility_index_bytes, counters[1]);
        if (!frame_profile_.frustum_objects || !frame_profile_.hiz_objects) {
            set_diagnostics(diagnostics, "VICE Runtime could not read GPU visible object indices.");
            return false;
        }
    }

    state_->hiz_history.commit(
        runtime_camera.entity,
        camera_global_position,
        runtime_camera.forward,
        runtime_camera.up,
        runtime_camera.camera,
        runtime_camera.aspect_ratio,
        runtime_apply_projection_jitter(camera_relative_view_projection, jitter),
        instances
    );

    state_->previous_models.clear();
    if (temporal_resolved || temporal_upscaled) {
        state_->previous_camera_relative_view_projection = camera_relative_view_projection;
        state_->previous_models.reserve(instances.size());
        for (const auto& instance : instances) {
            state_->previous_models.emplace(instance.entity, runtime_model_matrix(instance));
        }
        state_->temporal_history.commit_frame(
            runtime_camera.entity,
            unjittered_view_projection,
            view_projection,
            jitter,
            runtime_camera.position,
            runtime_camera.forward,
            camera_global_position
        );
    } else {
        state_->temporal_history.reset();
    }
    detail::runtime_screen_space_diffuse_gi_note_lit_history_written(temporal_resolved);
    state_->history_write_index = 1U - state_->history_write_index;
    frame_profile_.conventional_texture_residency_generation = state_->materials.texture_residency_generation();
    frame_profile_.material_cache = state_->gpu_material_scene.cache_telemetry();
    frame_profile_.completed = true;

    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

} // namespace vice::runtime
