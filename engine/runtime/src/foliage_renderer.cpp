#include <vice/runtime/foliage_renderer.hpp>

#include <vice/render/constant_ring.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace vice::runtime {
namespace {

constexpr render::ShaderBindingKey foliage_frame_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0U,
    .space = 0U,
    .array_element = 0U,
};

inline constexpr std::array foliage_shader_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0U,
        .space = 0U,
        .count = 1U,
        .unbounded = false,
    },
};

constexpr render::ShaderBindingKey foliage_motion_frame_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 1U,
    .space = 0U,
    .array_element = 0U,
};

inline constexpr std::array foliage_motion_shader_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 1U,
        .space = 0U,
        .count = 1U,
        .unbounded = false,
    },
};

struct FoliageGpuVertex {
    float position[3]{};
    float normal[3]{};
    float uv[2]{};
    // x optical thickness, y canopy wetness, z frost, w snow droop.
    float surface_state[4]{};
    float response_state[4]{};
};
static_assert(sizeof(FoliageGpuVertex) == 64U);

struct FoliageMotionGpuVertex {
    float current_position[3]{};
    float previous_position[3]{};
};
static_assert(sizeof(FoliageMotionGpuVertex) == 24U);

struct FoliageGpuInstance {
    float root_scale[4]{};
    float heading_height_bend[4]{};
    float wind_snow[4]{};
    float surface_state[4]{};
    float response_state[4]{};
};
static_assert(sizeof(FoliageGpuInstance) == 80U);

struct FoliageFrameConstants {
    math::Mat4 clip_from_world{};
    float base_color[4]{};
    float sun_direction_intensity[4]{};
    float sun_color_roughness[4]{};
    float sky_irradiance[4]{};
    float camera_position[4]{};
};
static_assert(sizeof(FoliageFrameConstants) == 144U);

struct FoliageMotionConstants {
    math::Mat4 current_clip_from_world{};
    math::Mat4 previous_clip_from_world{};
};
static_assert(sizeof(FoliageMotionConstants) == 128U);

constexpr std::string_view foliage_hlsl_source = R"(
cbuffer FoliageFrame : register(b0, space0) {
    float4x4 clip_from_world;
    float4 base_color;
    float4 sun_direction_intensity;
    float4 sun_color_roughness;
    float4 sky_irradiance;
    float4 camera_position;
};

float3 vice_foliage_safe_normalize(float3 value, float3 fallback) {
    float length_squared = dot(value, value);
    return length_squared > 1.0e-8 ? value * rsqrt(length_squared) : fallback;
}

struct FoliageVertexIn {
    float3 position : POSITION0;
    float3 normal : NORMAL0;
    float2 uv : TEXCOORD0;
    float4 surface_state : TEXCOORD1;
    float4 response_state : TEXCOORD2;
    float4 root_scale : TEXCOORD3;
    float4 heading_height_bend : TEXCOORD4;
    float4 wind_snow : TEXCOORD5;
    float4 instance_surface_state : TEXCOORD6;
    float4 instance_response_state : TEXCOORD7;
};

struct FoliageVertexOut {
    float4 position : SV_Position;
    float3 world_position : TEXCOORD0;
    float3 world_normal : TEXCOORD1;
    float2 uv : TEXCOORD2;
    float4 surface_state : TEXCOORD3;
    float4 response_state : TEXCOORD4;
};

float3 vice_foliage_rotate_y(float3 value, float cosine, float sine) {
    return float3(cosine * value.x + sine * value.z, value.y,
        -sine * value.x + cosine * value.z);
}

float3 vice_foliage_rodrigues(float3 value, float3 axis, float angle) {
    float cosine = cos(angle);
    float sine = sin(angle);
    return value * cosine + cross(axis, value) * sine +
        axis * dot(axis, value) * (1.0 - cosine);
}

FoliageVertexOut vice_foliage_vs(FoliageVertexIn input) {
    FoliageVertexOut output;
    float3 local_position = vice_foliage_rotate_y(
        input.position * input.root_scale.w,
        input.heading_height_bend.x,
        input.heading_height_bend.y);
    float3 local_normal = vice_foliage_safe_normalize(
        vice_foliage_rotate_y(input.normal, input.heading_height_bend.x,
            input.heading_height_bend.y),
        float3(0.0, 1.0, 0.0));
    float height_fraction = saturate(local_position.y /
        max(input.heading_height_bend.z, 0.0001));
    float3 wind_direction = vice_foliage_safe_normalize(
        input.wind_snow.xyz, float3(1.0, 0.0, 0.0));
    float3 bend_axis = vice_foliage_safe_normalize(
        cross(float3(0.0, 1.0, 0.0), wind_direction),
        float3(1.0, 0.0, 0.0));
    float weighted_bend = input.heading_height_bend.w *
        height_fraction * height_fraction;
    local_position = vice_foliage_rodrigues(local_position, bend_axis, weighted_bend);
    local_normal = vice_foliage_safe_normalize(
        vice_foliage_rodrigues(local_normal, bend_axis, weighted_bend),
        float3(0.0, 1.0, 0.0));
    local_position.y -= saturate(input.wind_snow.w) *
        input.heading_height_bend.z * 0.12 * height_fraction * height_fraction;
    float3 world_position = input.root_scale.xyz + local_position;
    output.position = mul(clip_from_world, float4(world_position, 1.0));
    output.world_position = world_position;
    output.world_normal = local_normal;
    output.uv = input.uv;
    output.surface_state = float4(input.surface_state.x,
        input.instance_surface_state.xyz);
    output.response_state = input.instance_response_state;
    return output;
}

float4 vice_foliage_fs(FoliageVertexOut input, bool front_face : SV_IsFrontFace) : SV_Target0 {
    float3 normal = vice_foliage_safe_normalize(front_face ? input.world_normal : -input.world_normal, float3(0.0, 1.0, 0.0));
    float3 light_direction = vice_foliage_safe_normalize(sun_direction_intensity.xyz, float3(0.0, 1.0, 0.0));
    float3 view_direction = vice_foliage_safe_normalize(camera_position.xyz - input.world_position, normal);
    float3 half_direction = vice_foliage_safe_normalize(light_direction + view_direction, light_direction);
    float ndl = max(dot(normal, light_direction), 0.0);
    float backlight = max(dot(-normal, light_direction), 0.0);
    float thickness = saturate(input.surface_state.x);
    float wetness = saturate(input.surface_state.y);
    float frost = saturate(input.surface_state.z);
    float snow = saturate(input.surface_state.w);
    float roughness = clamp(sun_color_roughness.w * (1.0 - wetness * 0.22), 0.08, 0.95);
    float specular_power = lerp(96.0, 12.0, roughness);
    float leaf_sheen = saturate(input.response_state.x);
    float leaf_darkening = saturate(input.response_state.y);
    float growth_factor = saturate(input.response_state.z);
    float specular = pow(max(dot(normal, half_direction), 0.0), specular_power) *
        (0.08 + wetness * 0.24 + leaf_sheen * 0.42);
    float transmission = backlight * (1.0 - thickness) * 0.65;
    float3 leaf = base_color.rgb * (sky_irradiance.rgb + sun_color_roughness.rgb *
        sun_direction_intensity.w * (ndl + transmission));
    leaf *= (1.0 - leaf_darkening * 0.28) * lerp(0.78, 1.0, growth_factor);
    leaf += sun_color_roughness.rgb * specular;
    leaf = lerp(leaf, leaf * float3(0.82, 0.90, 1.02), frost * 0.62);
    leaf = lerp(leaf, float3(0.78, 0.82, 0.84), snow * 0.82);
    leaf *= 1.0 - wetness * 0.12;
    return float4(max(leaf, 0.0), 1.0);
}

cbuffer FoliageMotionFrame : register(b1, space0) {
    float4x4 current_clip_from_world;
    float4x4 previous_clip_from_world;
};

struct FoliageMotionVertexIn {
    float3 current_position : POSITION0;
    float3 previous_position : NORMAL0;
};

struct FoliageMotionVertexOut {
    float4 position : SV_Position;
    float4 current_clip : TEXCOORD0;
    float4 previous_clip : TEXCOORD1;
};

FoliageMotionVertexOut vice_foliage_motion_vs(FoliageMotionVertexIn input) {
    FoliageMotionVertexOut output;
    output.current_clip = mul(current_clip_from_world, float4(input.current_position, 1.0));
    output.previous_clip = mul(previous_clip_from_world, float4(input.previous_position, 1.0));
    output.position = output.current_clip;
    output.position.z -= 1.1920928955e-7 * output.position.w;
    return output;
}

float4 vice_foliage_motion_fs(FoliageMotionVertexOut input) : SV_Target0 {
    float current_w = abs(input.current_clip.w) > 0.000001
        ? input.current_clip.w : (input.current_clip.w < 0.0 ? -0.000001 : 0.000001);
    float previous_w = abs(input.previous_clip.w) > 0.000001
        ? input.previous_clip.w : (input.previous_clip.w < 0.0 ? -0.000001 : 0.000001);
    float2 current_ndc = input.current_clip.xy / current_w;
    float2 previous_ndc = input.previous_clip.xy / previous_w;
    float2 velocity = (current_ndc - previous_ndc) * float2(0.5, -0.5);
    return float4(velocity, input.previous_clip.w, 1.0);
}
)";

constexpr std::string_view foliage_metal_source = R"(
#include <metal_stdlib>
using namespace metal;

float3 vice_foliage_safe_normalize(float3 value, float3 fallback) {
    const float length_squared = dot(value, value);
    return length_squared > 1.0e-8f ? value * rsqrt(length_squared) : fallback;
}

struct FoliageFrame {
    float4x4 clip_from_world;
    float4 base_color;
    float4 sun_direction_intensity;
    float4 sun_color_roughness;
    float4 sky_irradiance;
    float4 camera_position;
};

struct FoliageVertexIn {
    float3 position [[attribute(11)]];
    float3 normal [[attribute(12)]];
    float2 uv [[attribute(13)]];
    float4 surface_state [[attribute(14)]];
    float4 response_state [[attribute(15)]];
    float4 root_scale [[attribute(16)]];
    float4 heading_height_bend [[attribute(17)]];
    float4 wind_snow [[attribute(18)]];
    float4 instance_surface_state [[attribute(19)]];
    float4 instance_response_state [[attribute(20)]];
};

struct FoliageVertexOut {
    float4 position [[position]];
    float3 world_position;
    float3 world_normal;
    float2 uv;
    float4 surface_state;
    float4 response_state;
};

float3 vice_foliage_rotate_y(float3 value, float cosine, float sine) {
    return float3(cosine * value.x + sine * value.z, value.y,
        -sine * value.x + cosine * value.z);
}

float3 vice_foliage_rodrigues(float3 value, float3 axis, float angle) {
    const float cosine = cos(angle);
    const float sine = sin(angle);
    return value * cosine + cross(axis, value) * sine +
        axis * dot(axis, value) * (1.0f - cosine);
}

vertex FoliageVertexOut vice_foliage_vs(
    FoliageVertexIn input [[stage_in]],
    constant FoliageFrame& frame [[buffer(0)]]
) {
    FoliageVertexOut output;
    float3 local_position = vice_foliage_rotate_y(
        input.position * input.root_scale.w,
        input.heading_height_bend.x,
        input.heading_height_bend.y);
    float3 local_normal = vice_foliage_safe_normalize(
        vice_foliage_rotate_y(input.normal, input.heading_height_bend.x,
            input.heading_height_bend.y),
        float3(0.0f, 1.0f, 0.0f));
    const float height_fraction = clamp(local_position.y /
        max(input.heading_height_bend.z, 0.0001f), 0.0f, 1.0f);
    const float3 wind_direction = vice_foliage_safe_normalize(
        input.wind_snow.xyz, float3(1.0f, 0.0f, 0.0f));
    const float3 bend_axis = vice_foliage_safe_normalize(
        cross(float3(0.0f, 1.0f, 0.0f), wind_direction),
        float3(1.0f, 0.0f, 0.0f));
    const float weighted_bend = input.heading_height_bend.w *
        height_fraction * height_fraction;
    local_position = vice_foliage_rodrigues(local_position, bend_axis, weighted_bend);
    local_normal = vice_foliage_safe_normalize(
        vice_foliage_rodrigues(local_normal, bend_axis, weighted_bend),
        float3(0.0f, 1.0f, 0.0f));
    local_position.y -= clamp(input.wind_snow.w, 0.0f, 1.0f) *
        input.heading_height_bend.z * 0.12f * height_fraction * height_fraction;
    const float3 world_position = input.root_scale.xyz + local_position;
    output.position = frame.clip_from_world * float4(world_position, 1.0f);
    output.world_position = world_position;
    output.world_normal = local_normal;
    output.uv = input.uv;
    output.surface_state = float4(input.surface_state.x, input.instance_surface_state.xyz);
    output.response_state = input.instance_response_state;
    return output;
}

fragment float4 vice_foliage_fs(
    FoliageVertexOut input [[stage_in]],
    bool front_facing [[front_facing]],
    constant FoliageFrame& frame [[buffer(0)]]
) {
    const float3 normal = vice_foliage_safe_normalize(front_facing ? input.world_normal : -input.world_normal, float3(0.0f, 1.0f, 0.0f));
    const float3 light_direction = vice_foliage_safe_normalize(frame.sun_direction_intensity.xyz, float3(0.0f, 1.0f, 0.0f));
    const float3 view_direction = vice_foliage_safe_normalize(frame.camera_position.xyz - input.world_position, normal);
    const float3 half_direction = vice_foliage_safe_normalize(light_direction + view_direction, light_direction);
    const float ndl = max(dot(normal, light_direction), 0.0f);
    const float backlight = max(dot(-normal, light_direction), 0.0f);
    const float thickness = clamp(input.surface_state.x, 0.0f, 1.0f);
    const float wetness = clamp(input.surface_state.y, 0.0f, 1.0f);
    const float frost = clamp(input.surface_state.z, 0.0f, 1.0f);
    const float snow = clamp(input.surface_state.w, 0.0f, 1.0f);
    const float roughness = clamp(frame.sun_color_roughness.w * (1.0f - wetness * 0.22f), 0.08f, 0.95f);
    const float specular_power = mix(96.0f, 12.0f, roughness);
    const float leaf_sheen = clamp(input.response_state.x, 0.0f, 1.0f);
    const float leaf_darkening = clamp(input.response_state.y, 0.0f, 1.0f);
    const float growth_factor = clamp(input.response_state.z, 0.0f, 1.0f);
    const float specular = pow(max(dot(normal, half_direction), 0.0f), specular_power) *
        (0.08f + wetness * 0.24f + leaf_sheen * 0.42f);
    const float transmission = backlight * (1.0f - thickness) * 0.65f;
    float3 leaf = frame.base_color.rgb * (frame.sky_irradiance.rgb +
        frame.sun_color_roughness.rgb * frame.sun_direction_intensity.w * (ndl + transmission));
    leaf *= (1.0f - leaf_darkening * 0.28f) * mix(0.78f, 1.0f, growth_factor);
    leaf += frame.sun_color_roughness.rgb * specular;
    leaf = mix(leaf, leaf * float3(0.82f, 0.90f, 1.02f), frost * 0.62f);
    leaf = mix(leaf, float3(0.78f, 0.82f, 0.84f), snow * 0.82f);
    leaf *= 1.0f - wetness * 0.12f;
    return float4(max(leaf, float3(0.0f)), 1.0f);
}

float vice_foliage_sign_not_zero(float value) {
    return value >= 0.0 ? 1.0 : -1.0;
}
float2 vice_foliage_oct_encode(float3 normal) {
    normal /= max(abs(normal.x) + abs(normal.y) + abs(normal.z), 1.0e-6);
    float2 encoded = normal.xy;
    if (normal.z < 0.0) {
        encoded = (1.0 - abs(encoded.yx)) *
            float2(vice_foliage_sign_not_zero(encoded.x), vice_foliage_sign_not_zero(encoded.y));
    }
    return encoded * 0.5 + 0.5;
}
float4 vice_foliage_guide_fs(
    FoliageVertexOut input,
    bool front_face : SV_IsFrontFace
) : SV_Target0 {
    float3 normal = vice_foliage_safe_normalize(
        front_face ? input.world_normal : -input.world_normal,
        float3(0.0, 1.0, 0.0)
    );
    return float4(vice_foliage_oct_encode(normal), 0.0, 1.0);
}


float vice_foliage_sign_not_zero(float value) {
    return value >= 0.0f ? 1.0f : -1.0f;
}
float2 vice_foliage_oct_encode(float3 normal) {
    normal /= max(abs(normal.x) + abs(normal.y) + abs(normal.z), 1.0e-6f);
    float2 encoded = normal.xy;
    if (normal.z < 0.0f) {
        encoded = (1.0f - abs(encoded.yx)) *
            float2(vice_foliage_sign_not_zero(encoded.x), vice_foliage_sign_not_zero(encoded.y));
    }
    return encoded * 0.5f + 0.5f;
}
fragment float4 vice_foliage_guide_fs(
    FoliageVertexOut input [[stage_in]],
    bool front_facing [[front_facing]]
) {
    const float3 normal = vice_foliage_safe_normalize(
        front_facing ? input.world_normal : -input.world_normal,
        float3(0.0f, 1.0f, 0.0f)
    );
    return float4(vice_foliage_oct_encode(normal), 0.0f, 1.0f);
}
struct FoliageMotionFrame {
    float4x4 current_clip_from_world;
    float4x4 previous_clip_from_world;
};

struct FoliageMotionVertexIn {
    float3 current_position [[attribute(11)]];
    float3 previous_position [[attribute(12)]];
};

struct FoliageMotionVertexOut {
    float4 position [[position]];
    float4 current_clip;
    float4 previous_clip;
};

vertex FoliageMotionVertexOut vice_foliage_motion_vs(
    FoliageMotionVertexIn input [[stage_in]],
    constant FoliageMotionFrame& frame [[buffer(1)]]
) {
    FoliageMotionVertexOut output;
    output.current_clip = frame.current_clip_from_world * float4(input.current_position, 1.0f);
    output.previous_clip = frame.previous_clip_from_world * float4(input.previous_position, 1.0f);
    output.position = output.current_clip;
    output.position.z -= 1.1920928955e-7f * output.position.w;
    return output;
}

fragment float4 vice_foliage_motion_fs(FoliageMotionVertexOut input [[stage_in]]) {
    const float current_w = abs(input.current_clip.w) > 0.000001f
        ? input.current_clip.w : (input.current_clip.w < 0.0f ? -0.000001f : 0.000001f);
    const float previous_w = abs(input.previous_clip.w) > 0.000001f
        ? input.previous_clip.w : (input.previous_clip.w < 0.0f ? -0.000001f : 0.000001f);
    const float2 current_ndc = input.current_clip.xy / current_w;
    const float2 previous_ndc = input.previous_clip.xy / previous_w;
    const float2 velocity = (current_ndc - previous_ndc) * float2(0.5f, -0.5f);
    return float4(velocity, input.previous_clip.w, 1.0f);
}
)";

struct FoliageCullConstants {
    float camera_position[4]{};
    float camera_forward_near[4]{};
    float camera_right_tan_half_fov[4]{};
    float camera_up_aspect[4]{};
    float lod_distances_far[4]{};
    std::uint32_t instance_count = 0U;
    std::uint32_t maximum_instances = 0U;
    std::uint32_t padding[2]{};
};
static_assert(sizeof(FoliageCullConstants) == 96U);

struct FoliageFinalizeConstants {
    std::uint32_t maximum_instances = 0U;
    std::uint32_t padding[3]{};
    std::uint32_t batches[3][4]{};
};
static_assert(sizeof(FoliageFinalizeConstants) == 64U);

constexpr render::ShaderBindingKey foliage_cull_constants_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0U,
    .space = 0U,
    .array_element = 0U,
};
constexpr render::ShaderBindingKey foliage_cull_source_binding{
    .register_class = render::ShaderRegisterClass::unordered_access,
    .binding = 1U,
    .space = 0U,
    .array_element = 0U,
};
constexpr render::ShaderBindingKey foliage_cull_output_binding{
    .register_class = render::ShaderRegisterClass::unordered_access,
    .binding = 2U,
    .space = 0U,
    .array_element = 0U,
};
constexpr render::ShaderBindingKey foliage_cull_counts_binding{
    .register_class = render::ShaderRegisterClass::unordered_access,
    .binding = 3U,
    .space = 0U,
    .array_element = 0U,
};
constexpr render::ShaderBindingKey foliage_finalize_constants_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 1U,
    .space = 0U,
    .array_element = 0U,
};
constexpr render::ShaderBindingKey foliage_finalize_counts_binding{
    .register_class = render::ShaderRegisterClass::unordered_access,
    .binding = 4U,
    .space = 0U,
    .array_element = 0U,
};
constexpr render::ShaderBindingKey foliage_finalize_indirect_binding{
    .register_class = render::ShaderRegisterClass::unordered_access,
    .binding = 5U,
    .space = 0U,
    .array_element = 0U,
};

inline constexpr std::array foliage_cull_shader_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::unordered_access,
        .binding = 1U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::unordered_access,
        .binding = 2U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::unordered_access,
        .binding = 3U, .space = 0U, .count = 1U, .unbounded = false,
    },
};
inline constexpr std::array foliage_finalize_shader_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 1U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::unordered_access,
        .binding = 4U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::unordered_access,
        .binding = 5U, .space = 0U, .count = 1U, .unbounded = false,
    },
};

constexpr std::string_view foliage_compute_hlsl_source = R"(
cbuffer FoliageCullFrame : register(b0, space0) {
    float4 camera_position;
    float4 camera_forward_near;
    float4 camera_right_tan_half_fov;
    float4 camera_up_aspect;
    float4 lod_distances_far;
    uint instance_count;
    uint maximum_instances;
    uint2 cull_padding;
};

struct FoliageInstance {
    float4 root_scale;
    float4 heading_height_bend;
    float4 wind_snow;
    float4 surface_state;
    float4 response_state;
};

RWStructuredBuffer<FoliageInstance> source_instances : register(u1, space0);
RWStructuredBuffer<FoliageInstance> culled_instances : register(u2, space0);
RWStructuredBuffer<uint> lod_counts : register(u3, space0);

[numthreads(64, 1, 1)]
void vice_foliage_cull_cs(uint3 dispatch_id : SV_DispatchThreadID) {
    const uint instance_index = dispatch_id.x;
    if (instance_index >= instance_count) return;
    const FoliageInstance instance = source_instances[instance_index];
    const float3 delta = instance.root_scale.xyz - camera_position.xyz;
    const float distance_squared = dot(delta, delta);
    const float radius = max(instance.surface_state.w, 0.25);
    const float distance = max(sqrt(max(distance_squared, 0.0)) - radius, 0.0);
    const float depth = dot(delta, camera_forward_near.xyz);
    if (depth + radius < camera_forward_near.w ||
        depth - radius > lod_distances_far.w) return;
    const float projected_depth = max(depth, camera_forward_near.w);
    const float horizontal_slope = camera_right_tan_half_fov.w * camera_up_aspect.w;
    const float vertical_slope = camera_right_tan_half_fov.w;
    const float horizontal_extent = projected_depth * horizontal_slope +
        radius * sqrt(1.0 + horizontal_slope * horizontal_slope);
    const float vertical_extent = projected_depth * vertical_slope +
        radius * sqrt(1.0 + vertical_slope * vertical_slope);
    if (abs(dot(delta, camera_right_tan_half_fov.xyz)) > horizontal_extent ||
        abs(dot(delta, camera_up_aspect.xyz)) > vertical_extent) return;
    uint lod = 0U;
    if (distance > lod_distances_far.x) lod = 1U;
    if (distance > lod_distances_far.y) lod = 2U;
    if (distance > lod_distances_far.z) return;
    uint local_index = 0U;
    InterlockedAdd(lod_counts[lod], 1U, local_index);
    if (local_index < maximum_instances) {
        culled_instances[lod * maximum_instances + local_index] = instance;
    }
}

cbuffer FoliageFinalizeFrame : register(b1, space0) {
    uint finalize_maximum_instances;
    uint3 finalize_padding;
    uint4 batch_metadata[3];
};

RWStructuredBuffer<uint> finalize_lod_counts : register(u4, space0);
RWStructuredBuffer<uint> indirect_words : register(u5, space0);

[numthreads(64, 1, 1)]
void vice_foliage_finalize_cs(uint3 dispatch_id : SV_DispatchThreadID) {
    const uint lod = dispatch_id.x;
    if (lod >= 3U) return;
    const uint4 metadata = batch_metadata[lod];
    const uint word = lod * 5U;
    indirect_words[word + 0U] = metadata.x;
    indirect_words[word + 1U] = min(finalize_lod_counts[lod], finalize_maximum_instances);
    indirect_words[word + 2U] = metadata.y;
    indirect_words[word + 3U] = metadata.z;
    indirect_words[word + 4U] = metadata.w;
}
)";

constexpr std::string_view foliage_compute_metal_source = R"(
#include <metal_stdlib>
using namespace metal;

struct FoliageInstance {
    float4 root_scale;
    float4 heading_height_bend;
    float4 wind_snow;
    float4 surface_state;
    float4 response_state;
};

struct FoliageCullFrame {
    float4 camera_position;
    float4 camera_forward_near;
    float4 camera_right_tan_half_fov;
    float4 camera_up_aspect;
    float4 lod_distances_far;
    uint instance_count;
    uint maximum_instances;
    uint2 cull_padding;
};

struct FoliageFinalizeFrame {
    uint maximum_instances;
    uint3 finalize_padding;
    uint4 batch_metadata[3];
};

kernel void vice_foliage_cull_cs(
    constant FoliageCullFrame& frame [[buffer(0)]],
    device FoliageInstance* source_instances [[buffer(1)]],
    device FoliageInstance* culled_instances [[buffer(2)]],
    device atomic_uint* lod_counts [[buffer(3)]],
    uint instance_index [[thread_position_in_grid]]
) {
    if (instance_index >= frame.instance_count) return;
    const FoliageInstance instance = source_instances[instance_index];
    const float3 delta = instance.root_scale.xyz - frame.camera_position.xyz;
    const float distance_squared = dot(delta, delta);
    const float radius = max(instance.surface_state.w, 0.25f);
    const float distance = max(sqrt(max(distance_squared, 0.0f)) - radius, 0.0f);
    const float depth = dot(delta, frame.camera_forward_near.xyz);
    if (depth + radius < frame.camera_forward_near.w ||
        depth - radius > frame.lod_distances_far.w) return;
    const float projected_depth = max(depth, frame.camera_forward_near.w);
    const float horizontal_slope =
        frame.camera_right_tan_half_fov.w * frame.camera_up_aspect.w;
    const float vertical_slope = frame.camera_right_tan_half_fov.w;
    const float horizontal_extent = projected_depth * horizontal_slope +
        radius * sqrt(1.0f + horizontal_slope * horizontal_slope);
    const float vertical_extent = projected_depth * vertical_slope +
        radius * sqrt(1.0f + vertical_slope * vertical_slope);
    if (abs(dot(delta, frame.camera_right_tan_half_fov.xyz)) > horizontal_extent ||
        abs(dot(delta, frame.camera_up_aspect.xyz)) > vertical_extent) return;
    uint lod = 0U;
    if (distance > frame.lod_distances_far.x) lod = 1U;
    if (distance > frame.lod_distances_far.y) lod = 2U;
    if (distance > frame.lod_distances_far.z) return;
    const uint local_index = atomic_fetch_add_explicit(
        &lod_counts[lod], 1U, memory_order_relaxed
    );
    if (local_index < frame.maximum_instances) {
        culled_instances[lod * frame.maximum_instances + local_index] = instance;
    }
}

kernel void vice_foliage_finalize_cs(
    constant FoliageFinalizeFrame& frame [[buffer(1)]],
    device uint* lod_counts [[buffer(4)]],
    device uint* indirect_words [[buffer(5)]],
    uint lod [[thread_position_in_grid]]
) {
    if (lod >= 3U) return;
    const uint4 metadata = frame.batch_metadata[lod];
    const uint word = lod * 5U;
    indirect_words[word + 0U] = metadata.x;
    indirect_words[word + 1U] = min(lod_counts[lod], frame.maximum_instances);
    indirect_words[word + 2U] = metadata.y;
    indirect_words[word + 3U] = metadata.z;
    indirect_words[word + 4U] = metadata.w;
}
)";

struct BuiltFoliageBatch {
    std::vector<FoliageGpuVertex> visible_vertices;
    std::vector<FoliageMotionGpuVertex> motion_vertices;
    std::vector<std::uint32_t> indices;
    std::uint32_t plant_count = 0U;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

[[nodiscard]] bool finite_vec3(const math::Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] bool finite_matrix(const math::Mat4& matrix) noexcept {
    return std::ranges::all_of(matrix.values, [](const float value) {
        return std::isfinite(value);
    });
}

[[nodiscard]] math::Vec3 scale_vec3(const math::Vec3 value, const float scale) noexcept {
    return {value.x * scale, value.y * scale, value.z * scale};
}

[[nodiscard]] math::Vec3 add_vec3(const math::Vec3 left, const math::Vec3 right) noexcept {
    return {left.x + right.x, left.y + right.y, left.z + right.z};
}

[[nodiscard]] math::Vec3 rotate_y(const math::Vec3 value, const float angle) noexcept {
    const float cosine = std::cos(angle);
    const float sine = std::sin(angle);
    return {
        cosine * value.x + sine * value.z,
        value.y,
        -sine * value.x + cosine * value.z,
    };
}

[[nodiscard]] bool valid_material(const RuntimeFoliageMaterial& material) noexcept {
    return finite_vec3(material.base_color) &&
        finite_vec3(material.sun_direction_world) &&
        finite_vec3(material.sun_color) &&
        finite_vec3(material.sky_irradiance) &&
        math::dot(material.sun_direction_world, material.sun_direction_world) > 1.0e-8F &&
        std::isfinite(material.sun_intensity) && material.sun_intensity >= 0.0F &&
        material.sun_intensity <= 100.0F &&
        std::isfinite(material.roughness) && material.roughness >= 0.08F &&
        material.roughness <= 0.95F;
}

[[nodiscard]] BuiltFoliageBatch build_batch(
    const RuntimeRealityMatrixFrame& current_reality,
    const RuntimeRealityMatrixFrame& previous_reality,
    const RuntimeFoliageRenderDesc& desc,
    const bool history_valid,
    const RuntimeFoliageRendererSettings& settings
) {
    BuiltFoliageBatch result;
    const auto fail = [&](const std::string_view message) {
        result.diagnostics = message;
        return result;
    };

    if (!current_reality.valid || !std::isfinite(current_reality.unix_seconds) ||
        (history_valid && (!previous_reality.valid || !std::isfinite(previous_reality.unix_seconds))) ||
        !finite_matrix(desc.clip_from_world) ||
        (history_valid && !finite_matrix(desc.previous_clip_from_world)) ||
        !finite_vec3(desc.camera_position_world) || !valid_material(desc.material)) {
        return fail("Invalid Reality Matrix frame or foliage render constants.");
    }
    if (desc.vertices.empty() || desc.indices.empty() || desc.plants.empty() ||
        desc.indices.size() % 3U != 0U) {
        return fail("Foliage batch requires vertices, triangle indices and plant instances.");
    }
    if (desc.vertices.size() > settings.maximum_vertices ||
        desc.indices.size() > settings.maximum_indices ||
        desc.plants.size() > settings.maximum_vertices / desc.vertices.size() ||
        desc.plants.size() > settings.maximum_indices / desc.indices.size()) {
        return fail("Foliage source batch exceeds its configured vertex or index budget.");
    }
    const std::size_t total_vertices = desc.vertices.size() * desc.plants.size();
    const std::size_t total_indices = desc.indices.size() * desc.plants.size();
    if (total_vertices > settings.maximum_vertices || total_indices > settings.maximum_indices ||
        total_vertices > std::numeric_limits<std::uint32_t>::max()) {
        return fail("Expanded foliage batch exceeds the renderer's indexable budget.");
    }
    for (const auto index : desc.indices) {
        if (index >= desc.vertices.size()) {
            return fail("Foliage index references a vertex outside the source mesh.");
        }
    }
    for (const auto& vertex : desc.vertices) {
        if (!finite_vec3(vertex.position) || !finite_vec3(vertex.normal) ||
            !std::isfinite(vertex.uv[0]) || !std::isfinite(vertex.uv[1]) ||
            !std::isfinite(vertex.optical_thickness) ||
            math::dot(vertex.normal, vertex.normal) <= 1.0e-8F ||
            vertex.optical_thickness < 0.0F || vertex.optical_thickness > 1.0F) {
            return fail("Foliage mesh contains a non-finite vertex or invalid optical thickness.");
        }
    }

    result.visible_vertices.reserve(total_vertices);
    result.motion_vertices.reserve(total_vertices);
    result.indices.reserve(total_indices);
    for (std::size_t plant_index = 0U; plant_index < desc.plants.size(); ++plant_index) {
        const auto& plant = desc.plants[plant_index];
        const bool transform_valid = finite_vec3(plant.root_world) &&
            std::isfinite(plant.heading_radians) && std::isfinite(plant.scale) &&
            plant.scale >= 0.01F && plant.scale <= 100.0F &&
            std::isfinite(plant.plant_height_m) && plant.plant_height_m >= 0.05F &&
            plant.plant_height_m <= 1000.0F;
        const bool previous_valid = finite_vec3(plant.previous_root_world) &&
            std::isfinite(plant.previous_heading_radians) &&
            std::isfinite(plant.previous_scale) &&
            plant.previous_scale >= 0.01F && plant.previous_scale <= 100.0F;
        if (!transform_valid || (history_valid && !previous_valid) ||
            !runtime_vegetation_species_settings_valid(plant.species)) {
            return fail("Foliage instance contains an invalid transform or species profile.");
        }

        const RuntimeVegetationResponse current_response =
            evaluate_runtime_vegetation_response(current_reality, plant.species);
        const RuntimeVegetationResponse previous_response = history_valid
            ? evaluate_runtime_vegetation_response(previous_reality, plant.species)
            : current_response;
        const math::Vec3 previous_root = history_valid ? plant.previous_root_world : plant.root_world;
        const float previous_heading = history_valid ? plant.previous_heading_radians : plant.heading_radians;
        const float previous_scale = history_valid ? plant.previous_scale : plant.scale;

        for (const auto& vertex : desc.vertices) {
            const math::Vec3 current_local = rotate_y(scale_vec3(vertex.position, plant.scale), plant.heading_radians);
            const math::Vec3 current_normal = math::normalize(rotate_y(vertex.normal, plant.heading_radians));
            const auto current_deformed = deform_runtime_vegetation_vertex(
                current_local, current_normal, plant.plant_height_m * plant.scale, current_response
            );
            const math::Vec3 current_world = add_vec3(plant.root_world, current_deformed.position);

            const math::Vec3 previous_local = rotate_y(scale_vec3(vertex.position, previous_scale), previous_heading);
            const math::Vec3 previous_normal = math::normalize(rotate_y(vertex.normal, previous_heading));
            const auto previous_deformed = deform_runtime_vegetation_vertex(
                previous_local, previous_normal, plant.plant_height_m * previous_scale, previous_response
            );
            const math::Vec3 previous_world = add_vec3(previous_root, previous_deformed.position);
            if (!finite_vec3(current_world) || !finite_vec3(previous_world) ||
                !finite_vec3(current_deformed.normal)) {
                return fail("Foliage deformation produced a non-finite vertex.");
            }

            result.visible_vertices.push_back(FoliageGpuVertex{
                .position = {current_world.x, current_world.y, current_world.z},
                .normal = {
                    current_deformed.normal.x, current_deformed.normal.y, current_deformed.normal.z
                },
                .uv = {vertex.uv[0], vertex.uv[1]},
                .surface_state = {
                    vertex.optical_thickness,
                    std::clamp(current_response.canopy_wetness, 0.0F, 1.0F),
                    std::clamp(current_response.frost_coverage, 0.0F, 1.0F),
                    std::clamp(current_response.snow_droop_fraction, 0.0F, 1.0F),
                },
                .response_state = {
                    std::clamp(current_response.leaf_sheen, 0.0F, 1.0F),
                    std::clamp(current_response.leaf_darkening, 0.0F, 1.0F),
                    std::clamp(current_response.growth_factor, 0.0F, 1.0F),
                    std::clamp(current_response.gust_factor / 1.8F, 0.0F, 1.0F),
                },
            });
            result.motion_vertices.push_back(FoliageMotionGpuVertex{
                .current_position = {current_world.x, current_world.y, current_world.z},
                .previous_position = {previous_world.x, previous_world.y, previous_world.z},
            });
        }

        const auto base = static_cast<std::uint32_t>(plant_index * desc.vertices.size());
        for (const auto index : desc.indices) result.indices.push_back(base + index);
    }

    result.plant_count = static_cast<std::uint32_t>(desc.plants.size());
    return result;
}

[[nodiscard]] BuiltFoliageBatch build_lod_motion_batch(
    const RuntimeRealityMatrixFrame& current_reality,
    const RuntimeRealityMatrixFrame& previous_reality,
    const RuntimeFoliageRenderDesc& desc,
    const bool history_valid,
    const RuntimeFoliageRendererSettings& settings
) {
    BuiltFoliageBatch combined;
    const auto fail = [&](const std::string_view message) {
        combined.diagnostics = message;
        return combined;
    };
    if (!runtime_foliage_lod_settings_valid(desc.lod_settings) ||
        !finite_vec3(desc.camera_position_world)) {
        return fail("Foliage motion pass received invalid camera position or LOD thresholds.");
    }
    const bool medium_vertices_present = !desc.medium_detail_vertices.empty();
    const bool medium_indices_present = !desc.medium_detail_indices.empty();
    const bool low_vertices_present = !desc.low_detail_vertices.empty();
    const bool low_indices_present = !desc.low_detail_indices.empty();
    if (medium_vertices_present != medium_indices_present ||
        low_vertices_present != low_indices_present) {
        return fail("Each optional foliage LOD must provide both vertices and indices.");
    }
    const std::span<const RuntimeFoliageVertex> mesh_vertices[3]{
        desc.vertices,
        medium_vertices_present ? desc.medium_detail_vertices : desc.vertices,
        low_vertices_present ? desc.low_detail_vertices :
            (medium_vertices_present ? desc.medium_detail_vertices : desc.vertices),
    };
    const std::span<const std::uint32_t> mesh_indices[3]{
        desc.indices,
        medium_indices_present ? desc.medium_detail_indices : desc.indices,
        low_indices_present ? desc.low_detail_indices :
            (medium_indices_present ? desc.medium_detail_indices : desc.indices),
    };
    std::array<std::vector<RuntimeFoliagePlantInstance>, 3U> grouped_plants;
    float maximum_local_radius_squared = 0.0F;
    for (const auto& mesh : mesh_vertices) {
        for (const auto& vertex : mesh) {
            if (!finite_vec3(vertex.position)) continue;
            maximum_local_radius_squared = std::max(
                maximum_local_radius_squared, math::dot(vertex.position, vertex.position)
            );
        }
    }
    const float maximum_local_radius = std::sqrt(maximum_local_radius_squared);

    for (const auto& plant : desc.plants) {
        if (!finite_vec3(plant.root_world)) {
            return fail("Foliage motion LOD selection received a non-finite plant position.");
        }
        const float dx = plant.root_world.x - desc.camera_position_world.x;
        const float dy = plant.root_world.y - desc.camera_position_world.y;
        const float dz = plant.root_world.z - desc.camera_position_world.z;
        const float bound_radius = std::max(
            maximum_local_radius * plant.scale +
                plant.plant_height_m * plant.scale * 0.4F,
            0.25F
        );
        const float surface_distance = std::max(
            std::sqrt(dx * dx + dy * dy + dz * dz) - bound_radius,
            0.0F
        );
        const RuntimeFoliageLod lod = select_runtime_foliage_lod(
            surface_distance, desc.lod_settings
        );
        if (lod != RuntimeFoliageLod::culled) {
            grouped_plants[static_cast<std::size_t>(lod)].push_back(plant);
        }
    }
    for (std::size_t lod = 0U; lod < 3U; ++lod) {
        if (grouped_plants[lod].empty()) continue;
        RuntimeFoliageRenderDesc lod_desc = desc;
        lod_desc.vertices = mesh_vertices[lod];
        lod_desc.indices = mesh_indices[lod];
        lod_desc.medium_detail_vertices = {};
        lod_desc.medium_detail_indices = {};
        lod_desc.low_detail_vertices = {};
        lod_desc.low_detail_indices = {};
        lod_desc.plants = grouped_plants[lod];
        auto part = build_batch(
            current_reality, previous_reality, lod_desc, history_valid, settings
        );
        if (!part) return fail(part.diagnostics);
        if (combined.visible_vertices.size() > settings.maximum_vertices - part.visible_vertices.size() ||
            combined.indices.size() > settings.maximum_indices - part.indices.size()) {
            return fail("Combined foliage LOD motion geometry exceeds the renderer's upload budget.");
        }
        const auto vertex_base = static_cast<std::uint32_t>(combined.visible_vertices.size());
        combined.visible_vertices.insert(
            combined.visible_vertices.end(), part.visible_vertices.begin(), part.visible_vertices.end());
        combined.motion_vertices.insert(
            combined.motion_vertices.end(), part.motion_vertices.begin(), part.motion_vertices.end());
        for (const auto index : part.indices) combined.indices.push_back(vertex_base + index);
        combined.plant_count += part.plant_count;
    }
    return combined;
}

} // namespace

namespace {
std::uint64_t foliage_mix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

float foliage_random_unit(std::uint64_t value) noexcept {
    return static_cast<float>(foliage_mix64(value) >> 40U) / 16777216.0F;
}
} // namespace

bool runtime_foliage_population_settings_valid(
    const RuntimeFoliagePopulationSettings& settings
) noexcept {
    return settings.candidate_cell_area_m2 > 0.0F &&
        std::isfinite(settings.candidate_cell_area_m2) &&
        settings.density_per_m2 >= 0.0F && std::isfinite(settings.density_per_m2) &&
        settings.maximum_slope_radians >= 0.0F &&
        settings.maximum_slope_radians <= 1.5707964F &&
        std::isfinite(settings.maximum_slope_radians) &&
        settings.minimum_fertility >= 0.0F && settings.minimum_fertility <= 1.0F &&
        settings.minimum_scale > 0.0F && settings.maximum_scale >= settings.minimum_scale &&
        std::isfinite(settings.minimum_scale) && std::isfinite(settings.maximum_scale) &&
        settings.minimum_height_m > 0.05F && settings.maximum_height_m >= settings.minimum_height_m &&
        std::isfinite(settings.minimum_height_m) && std::isfinite(settings.maximum_height_m) &&
        settings.maximum_heading_radians > 0.0F &&
        settings.maximum_heading_radians <= 6.2831855F &&
        std::isfinite(settings.maximum_heading_radians) && settings.maximum_plants > 0U &&
        runtime_vegetation_species_settings_valid(settings.species);
}

RuntimeFoliagePopulationResult generate_runtime_foliage_population(
    const std::span<const RuntimeFoliagePlacementCandidate> candidates,
    const RuntimeFoliagePopulationSettings& settings
) {
    RuntimeFoliagePopulationResult result;
    if (!runtime_foliage_population_settings_valid(settings)) {
        result.diagnostics = "Foliage population settings are invalid.";
        return result;
    }
    result.plants.reserve(std::min<std::size_t>(candidates.size(), settings.maximum_plants));
    for (const auto& candidate : candidates) {
        if (!finite_vec3(candidate.root_world) ||
            !std::isfinite(candidate.terrain_slope_radians) ||
            !std::isfinite(candidate.fertility) || candidate.terrain_slope_radians < 0.0F ||
            candidate.fertility < 0.0F || candidate.fertility > 1.0F) {
            result.diagnostics = "Foliage placement candidate contains invalid terrain data.";
            result.plants.clear();
            return result;
        }
        if (candidate.terrain_slope_radians > settings.maximum_slope_radians ||
            candidate.fertility < settings.minimum_fertility) continue;

        const float probability = std::clamp(
            settings.density_per_m2 * settings.candidate_cell_area_m2 * candidate.fertility,
            0.0F, 1.0F
        );
        const std::uint64_t key = foliage_mix64(candidate.stable_id ^ settings.seed);
        if (foliage_random_unit(key) >= probability) continue;
        if (result.plants.size() >= settings.maximum_plants) {
            result.diagnostics = "Foliage population exceeded its configured plant budget.";
            result.plants.clear();
            return result;
        }
        const float scale = settings.minimum_scale +
            (settings.maximum_scale - settings.minimum_scale) * foliage_random_unit(key ^ 0xA24BAED4963EE407ULL);
        const float height = settings.minimum_height_m +
            (settings.maximum_height_m - settings.minimum_height_m) * foliage_random_unit(key ^ 0x9FB21C651E98DF25ULL);
        const float heading = settings.maximum_heading_radians *
            foliage_random_unit(key ^ 0xC13FA9A902A6328FULL);
        result.plants.push_back(RuntimeFoliagePlantInstance{
            .root_world = candidate.root_world,
            .heading_radians = heading,
            .scale = scale,
            .plant_height_m = height,
            .previous_root_world = candidate.root_world,
            .previous_heading_radians = heading,
            .previous_scale = scale,
            .species = settings.species,
        });
    }
    return result;
}

bool runtime_foliage_lod_settings_valid(const RuntimeFoliageLodSettings& settings) noexcept {
    return std::isfinite(settings.high_detail_distance_m) &&
        std::isfinite(settings.medium_detail_distance_m) &&
        std::isfinite(settings.low_detail_distance_m) &&
        settings.high_detail_distance_m >= 0.0F &&
        settings.medium_detail_distance_m > settings.high_detail_distance_m &&
        settings.low_detail_distance_m > settings.medium_detail_distance_m;
}

RuntimeFoliageLod select_runtime_foliage_lod(
    const float camera_distance_m,
    const RuntimeFoliageLodSettings& settings
) noexcept {
    if (!runtime_foliage_lod_settings_valid(settings) ||
        !std::isfinite(camera_distance_m) || camera_distance_m < 0.0F) {
        return RuntimeFoliageLod::culled;
    }
    if (camera_distance_m <= settings.high_detail_distance_m) return RuntimeFoliageLod::high_detail;
    if (camera_distance_m <= settings.medium_detail_distance_m) return RuntimeFoliageLod::medium_detail;
    if (camera_distance_m <= settings.low_detail_distance_m) return RuntimeFoliageLod::low_detail;
    return RuntimeFoliageLod::culled;
}

RuntimeFoliageRayTracingGeometry build_runtime_foliage_ray_tracing_geometry(
    const RuntimeRealityMatrixFrame& reality,
    const RuntimeFoliageRenderDesc& desc,
    const RuntimeFoliageRendererSettings settings
) {
    RuntimeFoliageRayTracingGeometry result;
    if (settings.maximum_vertices < 3U || settings.maximum_indices < 3U ||
        settings.maximum_instances == 0U || !finite_vec3(desc.camera_position_world)) {
        result.diagnostics = "Foliage ray geometry received invalid budgets or camera position.";
        return result;
    }
    auto batch = build_lod_motion_batch(reality, reality, desc, false, settings);
    if (!batch) {
        result.diagnostics = batch.diagnostics;
        return result;
    }
    result.positions.reserve(batch.visible_vertices.size());
    constexpr std::uint64_t fnv_offset = 14695981039346656037ULL;
    constexpr std::uint64_t fnv_prime = 1099511628211ULL;
    std::uint64_t fingerprint = fnv_offset;
    const auto hash_u32 = [&](const std::uint32_t value) {
        for (std::uint32_t byte = 0U; byte < 4U; ++byte) {
            fingerprint ^= static_cast<std::uint8_t>(value >> (byte * 8U));
            fingerprint *= fnv_prime;
        }
    };
    for (const auto& vertex : batch.visible_vertices) {
        const math::Vec3 camera_relative{
            vertex.position[0] - desc.camera_position_world.x,
            vertex.position[1] - desc.camera_position_world.y,
            vertex.position[2] - desc.camera_position_world.z,
        };
        if (!finite_vec3(camera_relative)) {
            result.diagnostics = "Foliage ray deformation produced a non-finite camera-relative vertex.";
            result.positions.clear();
            return result;
        }
        result.positions.push_back(camera_relative);
        hash_u32(std::bit_cast<std::uint32_t>(camera_relative.x));
        hash_u32(std::bit_cast<std::uint32_t>(camera_relative.y));
        hash_u32(std::bit_cast<std::uint32_t>(camera_relative.z));
    }
    result.indices = std::move(batch.indices);
    for (const auto index : result.indices) hash_u32(index);
    result.source_fingerprint = fingerprint == 0U ? 1U : fingerprint;
    return result;
}

render::VertexBufferLayoutDesc runtime_foliage_vertex_layout() noexcept {
    static constexpr std::array attributes{
        render::VertexAttributeDesc{
            .semantic = "POSITION", .semantic_index = 0U, .shader_location = 0U,
            .format = render::VertexFormat::float32x3, .offset = 0U,
        },
        render::VertexAttributeDesc{
            .semantic = "NORMAL", .semantic_index = 0U, .shader_location = 1U,
            .format = render::VertexFormat::float32x3, .offset = 12U,
        },
        render::VertexAttributeDesc{
            .semantic = "TEXCOORD", .semantic_index = 0U, .shader_location = 2U,
            .format = render::VertexFormat::float32x2, .offset = 24U,
        },
        render::VertexAttributeDesc{
            .semantic = "TEXCOORD", .semantic_index = 1U, .shader_location = 3U,
            .format = render::VertexFormat::float32x4, .offset = 32U,
        },
        render::VertexAttributeDesc{
            .semantic = "TEXCOORD", .semantic_index = 2U, .shader_location = 4U,
            .format = render::VertexFormat::float32x4, .offset = 48U,
        },
    };
    return render::VertexBufferLayoutDesc{
        .stride = static_cast<std::uint32_t>(sizeof(FoliageGpuVertex)),
        .step_mode = render::VertexStepMode::per_vertex,
        .step_rate = 1U,
        .attributes = attributes,
    };
}

render::VertexBufferLayoutDesc runtime_foliage_instance_layout() noexcept {
    static constexpr std::array attributes{
        render::VertexAttributeDesc{
            .semantic = "TEXCOORD", .semantic_index = 3U, .shader_location = 5U,
            .format = render::VertexFormat::float32x4, .offset = 0U,
        },
        render::VertexAttributeDesc{
            .semantic = "TEXCOORD", .semantic_index = 4U, .shader_location = 6U,
            .format = render::VertexFormat::float32x4, .offset = 16U,
        },
        render::VertexAttributeDesc{
            .semantic = "TEXCOORD", .semantic_index = 5U, .shader_location = 7U,
            .format = render::VertexFormat::float32x4, .offset = 32U,
        },
        render::VertexAttributeDesc{
            .semantic = "TEXCOORD", .semantic_index = 6U, .shader_location = 8U,
            .format = render::VertexFormat::float32x4, .offset = 48U,
        },
        render::VertexAttributeDesc{
            .semantic = "TEXCOORD", .semantic_index = 7U, .shader_location = 9U,
            .format = render::VertexFormat::float32x4, .offset = 64U,
        },
    };
    return render::VertexBufferLayoutDesc{
        .stride = static_cast<std::uint32_t>(sizeof(FoliageGpuInstance)),
        .step_mode = render::VertexStepMode::per_instance,
        .step_rate = 1U,
        .attributes = attributes,
    };
}

render::VertexBufferLayoutDesc runtime_foliage_motion_vertex_layout() noexcept {
    static constexpr std::array attributes{
        render::VertexAttributeDesc{
            .semantic = "POSITION", .semantic_index = 0U, .shader_location = 0U,
            .format = render::VertexFormat::float32x3, .offset = 0U,
        },
        render::VertexAttributeDesc{
            .semantic = "NORMAL", .semantic_index = 0U, .shader_location = 1U,
            .format = render::VertexFormat::float32x3, .offset = 12U,
        },
    };
    return render::VertexBufferLayoutDesc{
        .stride = static_cast<std::uint32_t>(sizeof(FoliageMotionGpuVertex)),
        .step_mode = render::VertexStepMode::per_vertex,
        .step_rate = 1U,
        .attributes = attributes,
    };
}

class RuntimeFoliageRenderer::Impl final {
public:
    explicit Impl(const RuntimeFoliageRendererSettings requested) : settings{requested} {
        config_valid = settings.maximum_vertices >= 3U &&
            settings.maximum_vertices <= 1'000'000U &&
            settings.maximum_indices >= 3U &&
            settings.maximum_indices <= 6'000'000U &&
            settings.maximum_instances >= 1U &&
            settings.maximum_instances <= 1'000'000U;
    }

    RuntimeFoliageRendererSettings settings{};
    bool config_valid = false;
    render::Device* device = nullptr;
    std::unique_ptr<render::ShaderModule> vertex_shader;
    std::unique_ptr<render::ShaderModule> fragment_shader;
    std::unique_ptr<render::ShaderModule> guide_fragment_shader;
    std::unique_ptr<render::ShaderModule> cull_compute_shader;
    std::unique_ptr<render::ShaderModule> finalize_compute_shader;
    std::unique_ptr<render::ShaderModule> motion_vertex_shader;
    std::unique_ptr<render::ShaderModule> motion_fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> pipeline;
    std::unique_ptr<render::GraphicsPipeline> shadow_pipeline;
    std::unique_ptr<render::GraphicsPipeline> guide_pipeline;
    std::unique_ptr<render::GraphicsPipeline> motion_pipeline;
    std::unique_ptr<render::ComputePipeline> cull_compute_pipeline;
    std::unique_ptr<render::ComputePipeline> finalize_compute_pipeline;
    // HDR source data, surface-guide data and motion data are separate rings:
    // later CPU writes in the same command list must not mutate earlier draws.
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> visible_vertices{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> instance_data{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> instance_data_upload{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> motion_vertices{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> motion_indices{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> indices{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> guide_visible_vertices{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> guide_instance_data{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> guide_indices{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> shadow_visible_vertices{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> shadow_instance_data{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> shadow_indices{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> culled_instances{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> lod_counts{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> lod_counts_upload{};
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> indirect_arguments{};
    std::array<std::uint32_t, render::max_frames_in_flight> prepared_instance_counts{};
    std::array<std::uint32_t, render::max_frames_in_flight> prepared_geometry_vertices{};
    std::array<std::uint32_t, render::max_frames_in_flight> prepared_geometry_triangles{};
    std::array<std::array<std::uint32_t, 3U>, render::max_frames_in_flight> prepared_index_counts{};
    std::array<bool, render::max_frames_in_flight> prepared{};
    std::unique_ptr<render::Buffer> frame_constants;
    std::array<std::unique_ptr<render::Buffer>, runtime_foliage_shadow_view_count> shadow_frame_constants{};
    std::unique_ptr<render::Buffer> guide_frame_constants;
    std::unique_ptr<render::Buffer> motion_constants;
    std::unique_ptr<render::Buffer> cull_constants;
    std::unique_ptr<render::Buffer> finalize_constants;
};

RuntimeFoliageRenderer::RuntimeFoliageRenderer(const RuntimeFoliageRendererSettings settings)
    : impl_{std::make_unique<Impl>(settings)} {}
RuntimeFoliageRenderer::~RuntimeFoliageRenderer() = default;
RuntimeFoliageRenderer::RuntimeFoliageRenderer(RuntimeFoliageRenderer&&) noexcept = default;
RuntimeFoliageRenderer& RuntimeFoliageRenderer::operator=(RuntimeFoliageRenderer&&) noexcept = default;

bool RuntimeFoliageRenderer::valid() const noexcept {
    return impl_ != nullptr && impl_->config_valid;
}

bool RuntimeFoliageRenderer::initialize(
    render::Device& device,
    const render::TextureFormat color_format,
    std::string* const diagnostics
) {
    const auto fail = [&](const std::string_view message) {
        if (diagnostics != nullptr) *diagnostics = message;
        return false;
    };
    if (!valid() || color_format == render::TextureFormat::undefined ||
        color_format == render::TextureFormat::depth32_float) {
        return fail("Invalid foliage renderer settings or HDR color format.");
    }
    if (impl_->device != nullptr && impl_->device != &device) {
        return fail("Foliage renderer cannot migrate live resources between Devices.");
    }
    if (impl_->pipeline != nullptr) {
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    const bool metal = device.backend() == render::Backend::metal;
    const auto language = metal
        ? render::ShaderSourceLanguage::metal
        : render::ShaderSourceLanguage::hlsl;
    const std::string_view source = metal ? foliage_metal_source : foliage_hlsl_source;

    render::ShaderModuleDesc vertex_desc;
    vertex_desc.stage = render::ShaderStage::vertex;
    vertex_desc.language = language;
    vertex_desc.source = source;
    vertex_desc.resources = foliage_shader_resources;
    vertex_desc.entry_point = "vice_foliage_vs";
    vertex_desc.debug_name = "VICE Reality Matrix foliage vertex";
    render::ShaderModuleDesc fragment_desc = vertex_desc;
    fragment_desc.stage = render::ShaderStage::fragment;
    fragment_desc.entry_point = "vice_foliage_fs";
    fragment_desc.debug_name = "VICE Reality Matrix foliage fragment";

    render::ShaderModuleDesc guide_fragment_desc = fragment_desc;
    guide_fragment_desc.resources = {};
    guide_fragment_desc.entry_point = "vice_foliage_guide_fs";
    guide_fragment_desc.debug_name = "VICE foliage diffuse GI normal guide";
    render::ShaderModuleDesc cull_compute_desc;
    cull_compute_desc.stage = render::ShaderStage::compute;
    cull_compute_desc.language = language;
    cull_compute_desc.source = metal ? foliage_compute_metal_source : foliage_compute_hlsl_source;
    cull_compute_desc.resources = foliage_cull_shader_resources;
    cull_compute_desc.entry_point = "vice_foliage_cull_cs";
    cull_compute_desc.debug_name = "VICE foliage GPU distance and LOD compaction";
    render::ShaderModuleDesc finalize_compute_desc = cull_compute_desc;
    finalize_compute_desc.resources = foliage_finalize_shader_resources;
    finalize_compute_desc.entry_point = "vice_foliage_finalize_cs";
    finalize_compute_desc.debug_name = "VICE foliage indexed-indirect argument generation";

    render::ShaderModuleDesc motion_vertex_desc = vertex_desc;
    motion_vertex_desc.resources = foliage_motion_shader_resources;
    motion_vertex_desc.entry_point = "vice_foliage_motion_vs";
    motion_vertex_desc.debug_name = "VICE foliage motion vertex";
    render::ShaderModuleDesc motion_fragment_desc = motion_vertex_desc;
    motion_fragment_desc.stage = render::ShaderStage::fragment;
    motion_fragment_desc.resources = foliage_motion_shader_resources;
    motion_fragment_desc.entry_point = "vice_foliage_motion_fs";
    motion_fragment_desc.debug_name = "VICE foliage motion fragment";

    auto vertex_shader = device.create_shader_module(vertex_desc);
    auto fragment_shader = device.create_shader_module(fragment_desc);
    auto guide_fragment_shader = device.create_shader_module(guide_fragment_desc);
    auto cull_compute_shader = device.create_shader_module(cull_compute_desc);
    auto finalize_compute_shader = device.create_shader_module(finalize_compute_desc);
    auto motion_vertex_shader = device.create_shader_module(motion_vertex_desc);
    auto motion_fragment_shader = device.create_shader_module(motion_fragment_desc);
    if (vertex_shader == nullptr || fragment_shader == nullptr ||
        guide_fragment_shader == nullptr || cull_compute_shader == nullptr ||
        finalize_compute_shader == nullptr ||
        motion_vertex_shader == nullptr || motion_fragment_shader == nullptr ||
        vertex_shader->stage() != render::ShaderStage::vertex ||
        fragment_shader->stage() != render::ShaderStage::fragment ||
        motion_vertex_shader->stage() != render::ShaderStage::vertex ||
        motion_fragment_shader->stage() != render::ShaderStage::fragment) {
        return fail("Could not create the foliage forward and motion shader pairs.");
    }

    const auto visible_layout = runtime_foliage_vertex_layout();
    const auto instance_layout = runtime_foliage_instance_layout();
    const std::array visible_layouts{visible_layout, instance_layout};
    render::GraphicsPipelineDesc pipeline_desc;
    pipeline_desc.vertex_shader = vertex_shader.get();
    pipeline_desc.fragment_shader = fragment_shader.get();
    pipeline_desc.color_format = color_format;
    pipeline_desc.topology = render::PrimitiveTopology::triangle_list;
    pipeline_desc.cull_mode = render::CullMode::none;
    pipeline_desc.blend = render::BlendMode::opaque;
    pipeline_desc.depth.format = render::TextureFormat::depth32_float;
    pipeline_desc.depth.test_enabled = true;
    pipeline_desc.depth.write_enabled = true;
    pipeline_desc.depth.compare = render::CompareOp::less_equal;
    pipeline_desc.vertex_buffers = visible_layouts;
    pipeline_desc.debug_name = "VICE opaque two-sided foliage HDR pipeline";
    auto pipeline = device.create_graphics_pipeline(pipeline_desc);
    if (pipeline == nullptr) return fail("Could not create the foliage HDR pipeline.");

    render::GraphicsPipelineDesc shadow_pipeline_desc = pipeline_desc;
    shadow_pipeline_desc.fragment_shader = nullptr;
    shadow_pipeline_desc.color_format = render::TextureFormat::undefined;
    shadow_pipeline_desc.depth.format = render::TextureFormat::depth32_float;
    shadow_pipeline_desc.depth.test_enabled = true;
    shadow_pipeline_desc.depth.write_enabled = true;
    shadow_pipeline_desc.depth.compare = render::CompareOp::less_equal;
    shadow_pipeline_desc.debug_name = "VICE Reality Matrix foliage directional-shadow pipeline";
    auto shadow_pipeline = device.create_graphics_pipeline(shadow_pipeline_desc);
    if (shadow_pipeline == nullptr) {
        return fail("Could not create the foliage depth-only shadow pipeline.");
    }
    render::GraphicsPipelineDesc guide_pipeline_desc = pipeline_desc;
    guide_pipeline_desc.fragment_shader = guide_fragment_shader.get();
    guide_pipeline_desc.color_format = render::TextureFormat::rgba16_float;
    guide_pipeline_desc.depth.write_enabled = false;
    guide_pipeline_desc.depth.compare = render::CompareOp::less_equal;
    guide_pipeline_desc.debug_name = "VICE foliage diffuse-GI normal guide pipeline";
    auto guide_pipeline = device.create_graphics_pipeline(guide_pipeline_desc);
    if (guide_pipeline == nullptr) {
        return fail("Could not create the foliage normal-guide pipeline.");
    }

    const auto motion_layout = runtime_foliage_motion_vertex_layout();
    const std::array motion_layouts{motion_layout};
    render::GraphicsPipelineDesc motion_pipeline_desc = pipeline_desc;
    motion_pipeline_desc.vertex_shader = motion_vertex_shader.get();
    motion_pipeline_desc.fragment_shader = motion_fragment_shader.get();
    motion_pipeline_desc.color_format = render::TextureFormat::rgba16_float;
    motion_pipeline_desc.depth.write_enabled = false;
    motion_pipeline_desc.vertex_buffers = motion_layouts;
    motion_pipeline_desc.debug_name = "VICE foliage motion-vector pipeline";
    auto motion_pipeline = device.create_graphics_pipeline(motion_pipeline_desc);
    if (motion_pipeline == nullptr) return fail("Could not create the foliage motion-vector pipeline.");

    render::ComputePipelineDesc cull_compute_pipeline_desc;
    cull_compute_pipeline_desc.compute_shader = cull_compute_shader.get();
    cull_compute_pipeline_desc.thread_group_size = {64U, 1U, 1U};
    cull_compute_pipeline_desc.debug_name = "VICE foliage GPU LOD cull pipeline";
    auto cull_compute_pipeline = device.create_compute_pipeline(cull_compute_pipeline_desc);
    render::ComputePipelineDesc finalize_compute_pipeline_desc;
    finalize_compute_pipeline_desc.compute_shader = finalize_compute_shader.get();
    finalize_compute_pipeline_desc.thread_group_size = {64U, 1U, 1U};
    finalize_compute_pipeline_desc.debug_name = "VICE foliage GPU indirect finalize pipeline";
    auto finalize_compute_pipeline = device.create_compute_pipeline(finalize_compute_pipeline_desc);
    if (cull_compute_pipeline == nullptr || finalize_compute_pipeline == nullptr) {
        return fail("Could not create foliage GPU cull/finalize compute pipelines.");
    }

    const render::BufferDesc visible_desc{
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_vertices) * sizeof(FoliageGpuVertex),
        .usage = render::BufferUsage::vertex,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE frame-local foliage vertices",
    };
    const render::BufferDesc instance_desc{
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_instances) * sizeof(FoliageGpuInstance),
        .usage = render::BufferUsage::storage | render::BufferUsage::copy_destination,
        .memory = render::MemoryLocation::gpu_only,
        .debug_name = "VICE GPU foliage source instance data",
    };
    const render::BufferDesc instance_upload_desc{
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_instances) * sizeof(FoliageGpuInstance),
        .usage = render::BufferUsage::copy_source,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE CPU foliage source instance staging",
    };
    const render::BufferDesc shadow_visible_desc{
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_vertices) * sizeof(FoliageGpuVertex),
        .usage = render::BufferUsage::vertex,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE frame-local foliage shadow vertices",
    };
    const render::BufferDesc shadow_instance_desc{
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_instances) * sizeof(FoliageGpuInstance),
        .usage = render::BufferUsage::vertex,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE frame-local foliage shadow instance data",
    };
    const render::BufferDesc shadow_index_desc{
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_indices) * sizeof(std::uint32_t),
        .usage = render::BufferUsage::index,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE frame-local foliage shadow indices",
    };
    const render::BufferDesc culled_instance_desc{
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_instances) * 3U * sizeof(FoliageGpuInstance),
        .usage = render::BufferUsage::vertex | render::BufferUsage::storage,
        .memory = render::MemoryLocation::gpu_only,
        .debug_name = "VICE GPU-compacted foliage per-instance streams",
    };
    const render::BufferDesc lod_count_desc{
        .size = 3U * sizeof(std::uint32_t),
        .usage = render::BufferUsage::storage | render::BufferUsage::copy_destination,
        .memory = render::MemoryLocation::gpu_only,
        .debug_name = "VICE foliage GPU LOD counts",
    };
    const render::BufferDesc lod_count_upload_desc{
        .size = 3U * sizeof(std::uint32_t),
        .usage = render::BufferUsage::copy_source,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE foliage CPU LOD count zero staging",
    };
    const render::BufferDesc indirect_argument_desc{
        .size = 3U * sizeof(render::IndexedIndirectDrawArguments),
        .usage = render::BufferUsage::storage | render::BufferUsage::indirect,
        .memory = render::MemoryLocation::gpu_only,
        .debug_name = "VICE foliage GPU indexed-indirect arguments",
    };
    const render::BufferDesc motion_desc{
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_vertices) * sizeof(FoliageMotionGpuVertex),
        .usage = render::BufferUsage::vertex,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE frame-local foliage motion vertices",
    };
    const render::BufferDesc motion_index_desc{
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_indices) * sizeof(std::uint32_t),
        .usage = render::BufferUsage::index,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE frame-local foliage motion indices",
    };
    const render::BufferDesc guide_visible_desc{
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_vertices) * sizeof(FoliageGpuVertex),
        .usage = render::BufferUsage::vertex,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE frame-local foliage GI guide vertices",
    };
    const render::BufferDesc guide_instance_desc{
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_instances) * sizeof(FoliageGpuInstance),
        .usage = render::BufferUsage::vertex,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE frame-local foliage GI guide instances",
    };
    const render::BufferDesc guide_index_desc{
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_indices) * sizeof(std::uint32_t),
        .usage = render::BufferUsage::index,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE frame-local foliage GI guide indices",
    };
    const render::BufferDesc index_desc{
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_indices) * sizeof(std::uint32_t),
        .usage = render::BufferUsage::index,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE frame-local foliage indices",
    };
    if (!render::is_valid(visible_desc) || !render::is_valid(instance_desc) ||
        !render::is_valid(shadow_visible_desc) || !render::is_valid(shadow_instance_desc) ||
        !render::is_valid(shadow_index_desc) || !render::is_valid(culled_instance_desc) ||
        !render::is_valid(lod_count_desc) || !render::is_valid(lod_count_upload_desc) ||
        !render::is_valid(instance_upload_desc) || !render::is_valid(indirect_argument_desc) ||
        !render::is_valid(motion_desc) || !render::is_valid(motion_index_desc) ||
        !render::is_valid(guide_visible_desc) || !render::is_valid(guide_instance_desc) ||
        !render::is_valid(guide_index_desc) || !render::is_valid(index_desc)) {
        return fail("Foliage dynamic buffer descriptors are invalid.");
    }

    for (std::size_t slot = 0U; slot < render::max_frames_in_flight; ++slot) {
        impl_->visible_vertices[slot] = device.create_buffer(visible_desc);
        impl_->instance_data[slot] = device.create_buffer(instance_desc);
        impl_->instance_data_upload[slot] = device.create_buffer(instance_upload_desc);
        impl_->motion_vertices[slot] = device.create_buffer(motion_desc);
        impl_->motion_indices[slot] = device.create_buffer(motion_index_desc);
        impl_->indices[slot] = device.create_buffer(index_desc);
        impl_->guide_visible_vertices[slot] = device.create_buffer(guide_visible_desc);
        impl_->guide_instance_data[slot] = device.create_buffer(guide_instance_desc);
        impl_->guide_indices[slot] = device.create_buffer(guide_index_desc);
        impl_->shadow_visible_vertices[slot] = device.create_buffer(shadow_visible_desc);
        impl_->shadow_instance_data[slot] = device.create_buffer(shadow_instance_desc);
        impl_->shadow_indices[slot] = device.create_buffer(shadow_index_desc);
        impl_->culled_instances[slot] = device.create_buffer(culled_instance_desc);
        impl_->lod_counts[slot] = device.create_buffer(lod_count_desc);
        impl_->lod_counts_upload[slot] = device.create_buffer(lod_count_upload_desc);
        impl_->indirect_arguments[slot] = device.create_buffer(indirect_argument_desc);
        if (impl_->visible_vertices[slot] == nullptr ||
            impl_->instance_data[slot] == nullptr ||
            impl_->instance_data_upload[slot] == nullptr ||
            impl_->motion_vertices[slot] == nullptr || impl_->motion_indices[slot] == nullptr ||
            impl_->indices[slot] == nullptr ||
            impl_->guide_visible_vertices[slot] == nullptr ||
            impl_->guide_instance_data[slot] == nullptr || impl_->guide_indices[slot] == nullptr ||
            impl_->shadow_visible_vertices[slot] == nullptr ||
            impl_->shadow_instance_data[slot] == nullptr ||
            impl_->shadow_indices[slot] == nullptr ||
            impl_->culled_instances[slot] == nullptr ||
            impl_->lod_counts[slot] == nullptr ||
            impl_->lod_counts_upload[slot] == nullptr ||
            impl_->indirect_arguments[slot] == nullptr) {
            return fail("Could not allocate frame-local foliage geometry buffers.");
        }
    }
    auto frame_constants = render::create_frame_buffered_uniform(
        device, sizeof(FoliageFrameConstants), "VICE foliage frame constants"
    );
    auto guide_frame_constants = render::create_frame_buffered_uniform(
        device, sizeof(FoliageFrameConstants), "VICE foliage guide frame constants"
    );
    auto motion_constants = render::create_frame_buffered_uniform(
        device, sizeof(FoliageMotionConstants), "VICE foliage motion constants"
    );
    auto cull_constants = render::create_frame_buffered_uniform(
        device, sizeof(FoliageCullConstants), "VICE foliage GPU LOD cull constants"
    );
    auto finalize_constants = render::create_frame_buffered_uniform(
        device, sizeof(FoliageFinalizeConstants), "VICE foliage GPU indirect constants"
    );
    std::array<std::unique_ptr<render::Buffer>, runtime_foliage_shadow_view_count>
        shadow_frame_constants{};
    for (auto& constants : shadow_frame_constants) {
        constants = render::create_frame_buffered_uniform(
            device, sizeof(FoliageFrameConstants), "VICE foliage shadow frame constants"
        );
        if (constants == nullptr) {
            return fail("Could not allocate frame-buffered foliage shadow constants.");
        }
    }
    if (frame_constants == nullptr || guide_frame_constants == nullptr ||
        motion_constants == nullptr || cull_constants == nullptr ||
        finalize_constants == nullptr) {
        return fail("Could not allocate frame-buffered foliage constants.");
    }

    impl_->device = &device;
    impl_->vertex_shader = std::move(vertex_shader);
    impl_->fragment_shader = std::move(fragment_shader);
    impl_->guide_fragment_shader = std::move(guide_fragment_shader);
    impl_->cull_compute_shader = std::move(cull_compute_shader);
    impl_->finalize_compute_shader = std::move(finalize_compute_shader);
    impl_->motion_vertex_shader = std::move(motion_vertex_shader);
    impl_->motion_fragment_shader = std::move(motion_fragment_shader);
    impl_->pipeline = std::move(pipeline);
    impl_->shadow_pipeline = std::move(shadow_pipeline);
    impl_->guide_pipeline = std::move(guide_pipeline);
    impl_->motion_pipeline = std::move(motion_pipeline);
    impl_->cull_compute_pipeline = std::move(cull_compute_pipeline);
    impl_->finalize_compute_pipeline = std::move(finalize_compute_pipeline);
    impl_->shadow_frame_constants = std::move(shadow_frame_constants);
    impl_->frame_constants = std::move(frame_constants);
    impl_->guide_frame_constants = std::move(guide_frame_constants);
    impl_->motion_constants = std::move(motion_constants);
    impl_->cull_constants = std::move(cull_constants);
    impl_->finalize_constants = std::move(finalize_constants);
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

namespace {

struct FoliageInstancedDrawRange {
    std::uint32_t index_count = 0U;
    std::uint32_t first_index = 0U;
    std::int32_t vertex_offset = 0;
    std::uint32_t first_instance = 0U;
    std::uint32_t instance_count = 0U;
    std::uint32_t vertex_count = 0U;
};

struct BuiltFoliageInstancedBatch {
    std::vector<FoliageGpuVertex> vertices;
    std::vector<FoliageGpuInstance> instances;
    std::vector<std::uint32_t> indices;
    std::array<FoliageInstancedDrawRange, 3U> draws{};
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

[[nodiscard]] BuiltFoliageInstancedBatch build_instanced_batch(
    const RuntimeRealityMatrixFrame& reality,
    const RuntimeFoliageRenderDesc& desc,
    const RuntimeFoliageRendererSettings& settings,
    const bool cpu_lod_selection = true
) {
    BuiltFoliageInstancedBatch result;
    const auto fail = [&](const std::string_view message) {
        result.diagnostics = message;
        return result;
    };
    if (!reality.valid || !std::isfinite(reality.unix_seconds) ||
        !finite_matrix(desc.clip_from_world) || !finite_vec3(desc.camera_position_world) ||
        !finite_vec3(desc.camera_forward_world) || !finite_vec3(desc.camera_up_world) ||
        math::dot(desc.camera_forward_world, desc.camera_forward_world) <= 1.0e-8F ||
        math::dot(desc.camera_up_world, desc.camera_up_world) <= 1.0e-8F ||
        !std::isfinite(desc.camera_vertical_fov_radians) ||
        desc.camera_vertical_fov_radians <= 0.01F || desc.camera_vertical_fov_radians >= 3.13F ||
        !std::isfinite(desc.camera_aspect_ratio) || desc.camera_aspect_ratio <= 0.01F ||
        !std::isfinite(desc.camera_near_plane_m) || desc.camera_near_plane_m <= 0.0F ||
        !std::isfinite(desc.camera_far_plane_m) || desc.camera_far_plane_m <= desc.camera_near_plane_m ||
        !valid_material(desc.material) || !runtime_foliage_lod_settings_valid(desc.lod_settings)) {
        return fail("Invalid Reality Matrix frame, LOD settings or foliage render constants.");
    }
    if (desc.vertices.empty() || desc.indices.empty() || desc.plants.empty() ||
        desc.indices.size() % 3U != 0U) {
        return fail("Instanced foliage requires vertices, triangle indices and plant instances.");
    }
    const bool medium_vertices_present = !desc.medium_detail_vertices.empty();
    const bool medium_indices_present = !desc.medium_detail_indices.empty();
    const bool low_vertices_present = !desc.low_detail_vertices.empty();
    const bool low_indices_present = !desc.low_detail_indices.empty();
    if (medium_vertices_present != medium_indices_present ||
        low_vertices_present != low_indices_present) {
        return fail("Each optional foliage LOD must provide both vertices and indices.");
    }
    if (desc.plants.size() > settings.maximum_instances) {
        return fail("Instanced foliage exceeds its configured instance budget.");
    }

    const std::span<const RuntimeFoliageVertex> mesh_vertices[3]{
        desc.vertices,
        medium_vertices_present ? desc.medium_detail_vertices : desc.vertices,
        low_vertices_present ? desc.low_detail_vertices :
            (medium_vertices_present ? desc.medium_detail_vertices : desc.vertices),
    };
    const std::span<const std::uint32_t> mesh_indices[3]{
        desc.indices,
        medium_indices_present ? desc.medium_detail_indices : desc.indices,
        low_indices_present ? desc.low_detail_indices :
            (medium_indices_present ? desc.medium_detail_indices : desc.indices),
    };
    std::array<std::vector<FoliageGpuInstance>, 3U> grouped_instances;
    std::array<std::uint32_t, 3U> vertex_offsets{};
    std::array<std::uint32_t, 3U> first_indices{};

    for (std::size_t lod = 0U; lod < 3U; ++lod) {
        if (mesh_vertices[lod].empty() || mesh_indices[lod].empty() ||
            mesh_indices[lod].size() % 3U != 0U ||
            mesh_vertices[lod].size() > settings.maximum_vertices ||
            mesh_indices[lod].size() > settings.maximum_indices) {
            return fail("Foliage LOD mesh is empty, malformed or exceeds the shared geometry budget.");
        }
        bool reused_geometry = false;
        for (std::size_t previous_lod = 0U; previous_lod < lod; ++previous_lod) {
            if (mesh_vertices[lod].data() == mesh_vertices[previous_lod].data() &&
                mesh_vertices[lod].size() == mesh_vertices[previous_lod].size() &&
                mesh_indices[lod].data() == mesh_indices[previous_lod].data() &&
                mesh_indices[lod].size() == mesh_indices[previous_lod].size()) {
                vertex_offsets[lod] = vertex_offsets[previous_lod];
                first_indices[lod] = first_indices[previous_lod];
                reused_geometry = true;
                break;
            }
        }
        if (!reused_geometry) {
            if (result.vertices.size() > settings.maximum_vertices - mesh_vertices[lod].size() ||
                result.indices.size() > settings.maximum_indices - mesh_indices[lod].size() ||
                result.vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
                return fail("Combined foliage LOD geometry exceeds the renderer's upload budget.");
            }
            vertex_offsets[lod] = static_cast<std::uint32_t>(result.vertices.size());
            first_indices[lod] = static_cast<std::uint32_t>(result.indices.size());
            for (const auto& vertex : mesh_vertices[lod]) {
                if (!finite_vec3(vertex.position) || !finite_vec3(vertex.normal) ||
                    !std::isfinite(vertex.uv[0]) || !std::isfinite(vertex.uv[1]) ||
                    !std::isfinite(vertex.optical_thickness) ||
                    math::dot(vertex.normal, vertex.normal) <= 1.0e-8F ||
                    vertex.optical_thickness < 0.0F || vertex.optical_thickness > 1.0F) {
                    return fail("Foliage LOD mesh contains a non-finite vertex or invalid optical thickness.");
                }
                result.vertices.push_back(FoliageGpuVertex{
                    .position = {vertex.position.x, vertex.position.y, vertex.position.z},
                    .normal = {vertex.normal.x, vertex.normal.y, vertex.normal.z},
                    .uv = {vertex.uv[0], vertex.uv[1]},
                    .surface_state = {vertex.optical_thickness, 0.0F, 0.0F, 0.0F},
                    .response_state = {},
                });
            }
            for (const auto index : mesh_indices[lod]) {
                if (index >= mesh_vertices[lod].size()) {
                    return fail("Foliage LOD index references a vertex outside its mesh.");
                }
                result.indices.push_back(index);
            }
        }
        result.draws[lod] = FoliageInstancedDrawRange{
            .index_count = static_cast<std::uint32_t>(mesh_indices[lod].size()),
            .first_index = first_indices[lod],
            .vertex_offset = static_cast<std::int32_t>(vertex_offsets[lod]),
            .vertex_count = static_cast<std::uint32_t>(mesh_vertices[lod].size()),
        };
    }

    float maximum_local_radius_squared = 0.0F;
    for (const auto& vertex : result.vertices) {
        const math::Vec3 position{
            vertex.position[0], vertex.position[1], vertex.position[2]
        };
        maximum_local_radius_squared = std::max(
            maximum_local_radius_squared, math::dot(position, position)
        );
    }
    const float maximum_local_radius = std::sqrt(maximum_local_radius_squared);

    for (const auto& plant : desc.plants) {
        if (!finite_vec3(plant.root_world) || !std::isfinite(plant.heading_radians) ||
            !std::isfinite(plant.scale) || plant.scale < 0.01F || plant.scale > 100.0F ||
            !std::isfinite(plant.plant_height_m) || plant.plant_height_m < 0.05F ||
            plant.plant_height_m > 1000.0F ||
            !runtime_vegetation_species_settings_valid(plant.species)) {
            return fail("Foliage instance contains an invalid transform or species profile.");
        }
        RuntimeFoliageLod lod = RuntimeFoliageLod::high_detail;
        if (cpu_lod_selection) {
            const float dx = plant.root_world.x - desc.camera_position_world.x;
            const float dy = plant.root_world.y - desc.camera_position_world.y;
            const float dz = plant.root_world.z - desc.camera_position_world.z;
            const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            lod = select_runtime_foliage_lod(distance, desc.lod_settings);
        }
        if (cpu_lod_selection && lod == RuntimeFoliageLod::culled) continue;
        const std::size_t lod_index = static_cast<std::size_t>(lod);
        const RuntimeVegetationResponse response =
            evaluate_runtime_vegetation_response(reality, plant.species);
        const float cosine = std::cos(plant.heading_radians);
        const float sine = std::sin(plant.heading_radians);
        FoliageGpuInstance instance{
            .root_scale = {plant.root_world.x, plant.root_world.y, plant.root_world.z, plant.scale},
            .heading_height_bend = {
                cosine, sine, plant.plant_height_m * plant.scale, response.bend_angle_radians
            },
            .wind_snow = {
                response.wind_direction_world.x, response.wind_direction_world.y,
                response.wind_direction_world.z, response.snow_droop_fraction
            },
            .surface_state = {
                std::clamp(response.canopy_wetness, 0.0F, 1.0F),
                std::clamp(response.frost_coverage, 0.0F, 1.0F),
                std::clamp(response.snow_droop_fraction, 0.0F, 1.0F),
                std::max(maximum_local_radius * plant.scale +
                    plant.plant_height_m * plant.scale * 0.4F, 0.25F)
            },
            .response_state = {
                std::clamp(response.leaf_sheen, 0.0F, 1.0F),
                std::clamp(response.leaf_darkening, 0.0F, 1.0F),
                std::clamp(response.growth_factor, 0.0F, 1.0F), 0.0F
            },
        };
        if (cpu_lod_selection) grouped_instances[lod_index].push_back(instance);
        else result.instances.push_back(instance);
    }

    for (std::size_t lod = 0U; lod < 3U; ++lod) {
        auto& draw = result.draws[lod];
        if (cpu_lod_selection) {
            draw.first_instance = static_cast<std::uint32_t>(result.instances.size());
            draw.instance_count = static_cast<std::uint32_t>(grouped_instances[lod].size());
            result.instances.insert(result.instances.end(),
                grouped_instances[lod].begin(), grouped_instances[lod].end());
        } else {
            // Each LOD gets a fixed output partition populated by the GPU culler.
            draw.first_instance = static_cast<std::uint32_t>(lod) * settings.maximum_instances;
            draw.instance_count = 0U;
        }
    }
    return result;
}

} // namespace

RuntimeFoliageRenderResult RuntimeFoliageRenderer::prepare_draw(
    render::CommandList& commands,
    const RuntimeRealityMatrixFrame& reality,
    const RuntimeFoliageRenderDesc& desc
) {
    RuntimeFoliageRenderResult result;
    const auto fail = [&](const std::string_view message) {
        result.diagnostics = message;
        return result;
    };
    if (!valid() || impl_->device == nullptr || impl_->cull_compute_pipeline == nullptr ||
        impl_->finalize_compute_pipeline == nullptr || impl_->cull_constants == nullptr ||
        impl_->finalize_constants == nullptr) {
        return fail("Foliage GPU cull/indirect pipeline is not initialized.");
    }
    const std::uint32_t slot = render::frame_upload_slot();
    if (slot >= render::max_frames_in_flight || impl_->visible_vertices[slot] == nullptr ||
        impl_->instance_data[slot] == nullptr || impl_->instance_data_upload[slot] == nullptr ||
        impl_->indices[slot] == nullptr || impl_->culled_instances[slot] == nullptr ||
        impl_->lod_counts[slot] == nullptr || impl_->lod_counts_upload[slot] == nullptr ||
        impl_->indirect_arguments[slot] == nullptr) {
        return fail("Foliage GPU preparation slot is outside the frame-buffered resource ring.");
    }
    // Never let an unsuccessful second preparation consume previous frame data.
    impl_->prepared[slot] = false;
    auto batch = build_instanced_batch(reality, desc, impl_->settings, false);
    if (!batch) return fail(batch.diagnostics);
    if (batch.instances.empty()) return fail("Foliage GPU preparation has no plant instances.");

    FoliageCullConstants cull{};
    const math::Vec3 camera_forward = math::normalize(desc.camera_forward_world);
    const math::Vec3 authored_camera_up = math::normalize(desc.camera_up_world);
    const math::Vec3 camera_right = math::normalize(
        math::cross(camera_forward, authored_camera_up)
    );
    if (math::dot(camera_right, camera_right) <= 1.0e-8F) {
        return fail("Foliage GPU culling requires a non-degenerate camera basis.");
    }
    const math::Vec3 camera_up = math::normalize(math::cross(camera_right, camera_forward));
    const float tan_half_fov = std::tan(desc.camera_vertical_fov_radians * 0.5F);
    cull.camera_position[0] = desc.camera_position_world.x;
    cull.camera_position[1] = desc.camera_position_world.y;
    cull.camera_position[2] = desc.camera_position_world.z;
    cull.camera_position[3] = 1.0F;
    cull.camera_forward_near[0] = camera_forward.x;
    cull.camera_forward_near[1] = camera_forward.y;
    cull.camera_forward_near[2] = camera_forward.z;
    cull.camera_forward_near[3] = desc.camera_near_plane_m;
    cull.camera_right_tan_half_fov[0] = camera_right.x;
    cull.camera_right_tan_half_fov[1] = camera_right.y;
    cull.camera_right_tan_half_fov[2] = camera_right.z;
    cull.camera_right_tan_half_fov[3] = tan_half_fov;
    cull.camera_up_aspect[0] = camera_up.x;
    cull.camera_up_aspect[1] = camera_up.y;
    cull.camera_up_aspect[2] = camera_up.z;
    cull.camera_up_aspect[3] = desc.camera_aspect_ratio;
    cull.lod_distances_far[0] = desc.lod_settings.high_detail_distance_m;
    cull.lod_distances_far[1] = desc.lod_settings.medium_detail_distance_m;
    cull.lod_distances_far[2] = desc.lod_settings.low_detail_distance_m;
    cull.lod_distances_far[3] = desc.camera_far_plane_m;
    cull.instance_count = static_cast<std::uint32_t>(batch.instances.size());
    cull.maximum_instances = impl_->settings.maximum_instances;

    FoliageFinalizeConstants finalize{};
    finalize.maximum_instances = impl_->settings.maximum_instances;
    for (std::size_t lod = 0U; lod < 3U; ++lod) {
        finalize.batches[lod][0] = batch.draws[lod].index_count;
        finalize.batches[lod][1] = batch.draws[lod].first_index;
        finalize.batches[lod][2] = std::bit_cast<std::uint32_t>(batch.draws[lod].vertex_offset);
        finalize.batches[lod][3] = batch.draws[lod].first_instance;
    }
    const std::array<std::uint32_t, 3U> zero_counts{};
    const auto input_view = render::BufferViewDesc{
        .offset = 0U,
        .size = static_cast<std::uint64_t>(batch.instances.size()) * sizeof(FoliageGpuInstance),
        .structure_stride = sizeof(FoliageGpuInstance),
    };
    const auto output_view = render::BufferViewDesc{
        .offset = 0U,
        .size = static_cast<std::uint64_t>(impl_->settings.maximum_instances) *
            3U * sizeof(FoliageGpuInstance),
        .structure_stride = sizeof(FoliageGpuInstance),
    };
    const auto counts_view = render::BufferViewDesc{
        .offset = 0U,
        .size = sizeof(zero_counts),
        .structure_stride = sizeof(std::uint32_t),
    };
    const auto indirect_view = render::BufferViewDesc{
        .offset = 0U,
        .size = 3U * sizeof(render::IndexedIndirectDrawArguments),
        .structure_stride = sizeof(std::uint32_t),
    };
    const auto instance_bytes =
        std::as_bytes(std::span<const FoliageGpuInstance>{batch.instances});
    const auto zero_count_bytes = std::as_bytes(std::span<const std::uint32_t>{zero_counts});
    if (!impl_->visible_vertices[slot]->write(
            0U, std::as_bytes(std::span<const FoliageGpuVertex>{batch.vertices})
        ) ||
        !impl_->instance_data_upload[slot]->write(0U, instance_bytes) ||
        !impl_->indices[slot]->write(
            0U, std::as_bytes(std::span<const std::uint32_t>{batch.indices})
        ) ||
        !impl_->lod_counts_upload[slot]->write(0U, zero_count_bytes) ||
        !impl_->cull_constants->write(
            0U, std::as_bytes(std::span<const FoliageCullConstants>{&cull, 1U})
        ) ||
        !impl_->finalize_constants->write(
            0U, std::as_bytes(std::span<const FoliageFinalizeConstants>{&finalize, 1U})
        ) ||
        !commands.copy_buffer(
            *impl_->instance_data_upload[slot], 0U,
            *impl_->instance_data[slot], 0U, instance_bytes.size()
        ) ||
        !commands.copy_buffer(
            *impl_->lod_counts_upload[slot], 0U,
            *impl_->lod_counts[slot], 0U, zero_count_bytes.size()
        )) {
        return fail("Could not stage foliage instances/counts or upload GPU LOD constants.");
    }

    const std::uint32_t cull_groups = (
        static_cast<std::uint32_t>(batch.instances.size()) + 63U
    ) / 64U;
    if (!commands.set_compute_pipeline(*impl_->cull_compute_pipeline) ||
        !commands.set_compute_constant_buffer(
            foliage_cull_constants_binding, *impl_->cull_constants, 0U, sizeof(FoliageCullConstants)
        ) ||
        !commands.set_compute_storage_buffer(
            foliage_cull_source_binding, *impl_->instance_data[slot], input_view
        ) ||
        !commands.set_compute_storage_buffer(
            foliage_cull_output_binding, *impl_->culled_instances[slot], output_view
        ) ||
        !commands.set_compute_storage_buffer(
            foliage_cull_counts_binding, *impl_->lod_counts[slot], counts_view
        ) ||
        !commands.dispatch(render::ComputeDispatchDesc{cull_groups, 1U, 1U})) {
        return fail("Could not dispatch GPU foliage visibility/LOD compaction.");
    }

    if (!commands.set_compute_pipeline(*impl_->finalize_compute_pipeline) ||
        !commands.set_compute_constant_buffer(
            foliage_finalize_constants_binding,
            *impl_->finalize_constants,
            0U,
            sizeof(FoliageFinalizeConstants)
        ) ||
        !commands.set_compute_storage_buffer(
            foliage_finalize_counts_binding, *impl_->lod_counts[slot], counts_view
        ) ||
        !commands.set_compute_storage_buffer(
            foliage_finalize_indirect_binding, *impl_->indirect_arguments[slot], indirect_view
        ) ||
        !commands.dispatch(render::ComputeDispatchDesc{1U, 1U, 1U})) {
        return fail("Could not generate GPU foliage indexed-indirect arguments.");
    }

    for (std::size_t lod = 0U; lod < 3U; ++lod) {
        impl_->prepared_index_counts[slot][lod] = batch.draws[lod].index_count;
    }
    impl_->prepared_instance_counts[slot] = static_cast<std::uint32_t>(batch.instances.size());
    impl_->prepared_geometry_vertices[slot] = static_cast<std::uint32_t>(batch.vertices.size());
    impl_->prepared_geometry_triangles[slot] = static_cast<std::uint32_t>(batch.indices.size() / 3U);
    impl_->prepared[slot] = true;
    result.plants = impl_->prepared_instance_counts[slot];
    result.vertices = impl_->prepared_geometry_vertices[slot];
    result.triangles = impl_->prepared_geometry_triangles[slot];
    return result;
}

RuntimeFoliageRenderResult RuntimeFoliageRenderer::draw(
    render::CommandList& commands,
    const RuntimeRealityMatrixFrame& reality,
    const RuntimeFoliageRenderDesc& desc
) {
    RuntimeFoliageRenderResult result;
    const auto fail = [&](const std::string_view message) {
        result.diagnostics = message;
        return result;
    };
    if (!valid() || impl_->device == nullptr || impl_->pipeline == nullptr ||
        impl_->frame_constants == nullptr) {
        return fail("Foliage renderer is not initialized.");
    }
    const std::uint32_t slot = render::frame_upload_slot();
    if (slot >= render::max_frames_in_flight || !impl_->prepared[slot] ||
        impl_->culled_instances[slot] == nullptr || impl_->visible_vertices[slot] == nullptr ||
        impl_->indices[slot] == nullptr || impl_->indirect_arguments[slot] == nullptr) {
        return fail("Foliage draw requires a successful prepare_draw() for the active frame slot.");
    }
    if (!reality.valid || !std::isfinite(reality.unix_seconds) ||
        !finite_matrix(desc.clip_from_world) || !finite_vec3(desc.camera_position_world) ||
        !valid_material(desc.material)) {
        return fail("Invalid Reality Matrix frame or foliage HDR constants.");
    }

    FoliageFrameConstants constants{};
    constants.clip_from_world = desc.clip_from_world;
    constants.base_color[0] = std::max(desc.material.base_color.x, 0.0F);
    constants.base_color[1] = std::max(desc.material.base_color.y, 0.0F);
    constants.base_color[2] = std::max(desc.material.base_color.z, 0.0F);
    constants.base_color[3] = 1.0F;
    const math::Vec3 sun_direction = math::normalize(desc.material.sun_direction_world);
    constants.sun_direction_intensity[0] = sun_direction.x;
    constants.sun_direction_intensity[1] = sun_direction.y;
    constants.sun_direction_intensity[2] = sun_direction.z;
    constants.sun_direction_intensity[3] = desc.material.sun_intensity;
    constants.sun_color_roughness[0] = std::max(desc.material.sun_color.x, 0.0F);
    constants.sun_color_roughness[1] = std::max(desc.material.sun_color.y, 0.0F);
    constants.sun_color_roughness[2] = std::max(desc.material.sun_color.z, 0.0F);
    constants.sun_color_roughness[3] = desc.material.roughness;
    constants.sky_irradiance[0] = std::max(desc.material.sky_irradiance.x, 0.0F);
    constants.sky_irradiance[1] = std::max(desc.material.sky_irradiance.y, 0.0F);
    constants.sky_irradiance[2] = std::max(desc.material.sky_irradiance.z, 0.0F);
    constants.sky_irradiance[3] = 0.0F;
    constants.camera_position[0] = desc.camera_position_world.x;
    constants.camera_position[1] = desc.camera_position_world.y;
    constants.camera_position[2] = desc.camera_position_world.z;
    constants.camera_position[3] = 1.0F;

    if (!impl_->frame_constants->write(
            0U, std::as_bytes(std::span<const FoliageFrameConstants>{&constants, 1U})
        ) ||
        !commands.set_graphics_pipeline(*impl_->pipeline) ||
        !commands.set_graphics_constant_buffer(
            foliage_frame_binding, *impl_->frame_constants, 0U, sizeof(FoliageFrameConstants)
        ) ||
        !commands.set_vertex_buffer_resolved(0U, *impl_->visible_vertices[slot]) ||
        !commands.set_vertex_buffer_resolved(1U, *impl_->culled_instances[slot]) ||
        !commands.set_index_buffer_resolved(*impl_->indices[slot], render::IndexFormat::uint32)) {
        impl_->prepared[slot] = false;
        return fail("Could not bind foliage geometry and GPU-compacted instances for HDR draws.");
    }

    for (std::size_t lod = 0U; lod < 3U; ++lod) {
        if (impl_->prepared_index_counts[slot][lod] == 0U) continue;
        if (!commands.draw_indexed_indirect(
                *impl_->indirect_arguments[slot],
                static_cast<std::uint64_t>(lod) * sizeof(render::IndexedIndirectDrawArguments)
            )) {
            impl_->prepared[slot] = false;
            return fail("Could not encode a GPU-generated foliage LOD indirect draw.");
        }
    }
    result.plants = impl_->prepared_instance_counts[slot];
    result.vertices = impl_->prepared_geometry_vertices[slot];
    result.triangles = impl_->prepared_geometry_triangles[slot];
    impl_->prepared[slot] = false;
    return result;
}

RuntimeFoliageRenderResult RuntimeFoliageRenderer::draw_surface_guide(
    render::CommandList& commands,
    const RuntimeRealityMatrixFrame& reality,
    const RuntimeFoliageRenderDesc& desc,
    const math::Mat4 clip_from_world
) {
    RuntimeFoliageRenderResult result;
    const auto fail = [&](const std::string_view message) {
        result.diagnostics = message;
        return result;
    };
    if (!valid() || impl_->device == nullptr || impl_->guide_pipeline == nullptr ||
        impl_->guide_frame_constants == nullptr) {
        return fail("Foliage surface-guide renderer is not initialized.");
    }
    RuntimeFoliageRenderDesc guide_desc = desc;
    guide_desc.clip_from_world = clip_from_world;
    auto batch = build_instanced_batch(reality, guide_desc, impl_->settings);
    if (!batch) return fail(batch.diagnostics);
    const std::uint32_t slot = render::frame_upload_slot();
    if (slot >= render::max_frames_in_flight ||
        impl_->guide_visible_vertices[slot] == nullptr ||
        impl_->guide_instance_data[slot] == nullptr ||
        impl_->guide_indices[slot] == nullptr) {
        return fail("Foliage guide upload slot is outside the frame-buffered resource ring.");
    }
    FoliageFrameConstants constants{};
    constants.clip_from_world = clip_from_world;
    if (!impl_->guide_visible_vertices[slot]->write(
            0U, std::as_bytes(std::span<const FoliageGpuVertex>{batch.vertices})
        ) ||
        !impl_->guide_instance_data[slot]->write(
            0U, std::as_bytes(std::span<const FoliageGpuInstance>{batch.instances})
        ) ||
        !impl_->guide_indices[slot]->write(
            0U, std::as_bytes(std::span<const std::uint32_t>{batch.indices})
        ) ||
        !impl_->guide_frame_constants->write(
            0U, std::as_bytes(std::span<const FoliageFrameConstants>{&constants, 1U})
        ) ||
        !commands.set_graphics_pipeline(*impl_->guide_pipeline) ||
        !commands.set_graphics_constant_buffer(
            foliage_frame_binding, *impl_->guide_frame_constants, 0U,
            sizeof(FoliageFrameConstants)
        ) ||
        !commands.set_vertex_buffer_resolved(0U, *impl_->guide_visible_vertices[slot]) ||
        !commands.set_vertex_buffer_resolved(1U, *impl_->guide_instance_data[slot]) ||
        !commands.set_index_buffer_resolved(*impl_->guide_indices[slot], render::IndexFormat::uint32)) {
        return fail("Could not upload foliage guide data or bind the normal-guide pipeline.");
    }
    for (const auto& draw : batch.draws) {
        if (draw.instance_count == 0U) continue;
        if (!commands.draw_indexed(
                draw.index_count, draw.instance_count, draw.first_index,
                draw.vertex_offset, draw.first_instance)) {
            return fail("Could not encode an instanced foliage normal-guide draw.");
        }
        result.plants += draw.instance_count;
        result.vertices += draw.vertex_count * draw.instance_count;
        result.triangles += (draw.index_count / 3U) * draw.instance_count;
    }
    return result;
}

RuntimeFoliageRenderResult RuntimeFoliageRenderer::draw_shadow(
    render::CommandList& commands,
    const RuntimeRealityMatrixFrame& reality,
    const RuntimeFoliageRenderDesc& desc,
    const math::Mat4 clip_from_world,
    const std::uint32_t shadow_view_index
) {
    RuntimeFoliageRenderResult result;
    const auto fail = [&](const std::string_view message) {
        result.diagnostics = message;
        return result;
    };
    if (!valid() || impl_->device == nullptr || impl_->shadow_pipeline == nullptr ||
        shadow_view_index >= runtime_foliage_shadow_view_count ||
        impl_->shadow_frame_constants[shadow_view_index] == nullptr) {
        return fail("Foliage shadow renderer is not initialized or the shadow-view index is invalid.");
    }
    RuntimeFoliageRenderDesc shadow_desc = desc;
    shadow_desc.clip_from_world = clip_from_world;
    // Directional and point-light views can contain relevant casters far beyond
    // the camera's foliage draw distance. Preserve the high/medium/low mesh
    // transition, but do not camera-distance-cull shadow casters. The dedicated
    // camera-depth slot keeps its normal camera LOD cutoff.
    if (shadow_view_index != runtime_foliage_camera_depth_view_index) {
        shadow_desc.lod_settings.low_detail_distance_m = std::numeric_limits<float>::max();
    }
    auto batch = build_instanced_batch(reality, shadow_desc, impl_->settings);
    if (!batch) return fail(batch.diagnostics);

    const std::uint32_t slot = render::frame_upload_slot();
    if (slot >= render::max_frames_in_flight ||
        impl_->shadow_visible_vertices[slot] == nullptr ||
        impl_->shadow_instance_data[slot] == nullptr ||
        impl_->shadow_indices[slot] == nullptr) {
        return fail("Foliage shadow upload slot is outside the frame-buffered resource ring.");
    }
    FoliageFrameConstants constants{};
    constants.clip_from_world = clip_from_world;
    if (!impl_->shadow_visible_vertices[slot]->write(
            0U, std::as_bytes(std::span<const FoliageGpuVertex>{batch.vertices})
        ) ||
        !impl_->shadow_instance_data[slot]->write(
            0U, std::as_bytes(std::span<const FoliageGpuInstance>{batch.instances})
        ) ||
        !impl_->shadow_indices[slot]->write(
            0U, std::as_bytes(std::span<const std::uint32_t>{batch.indices})
        ) ||
        !impl_->shadow_frame_constants[shadow_view_index]->write(
            0U, std::as_bytes(std::span<const FoliageFrameConstants>{&constants, 1U})
        ) ||
        !commands.set_graphics_pipeline(*impl_->shadow_pipeline) ||
        !commands.set_graphics_constant_buffer(
            foliage_frame_binding,
            *impl_->shadow_frame_constants[shadow_view_index],
            0U,
            sizeof(FoliageFrameConstants)
        ) ||
        !commands.set_vertex_buffer_resolved(0U, *impl_->shadow_visible_vertices[slot]) ||
        !commands.set_vertex_buffer_resolved(1U, *impl_->shadow_instance_data[slot]) ||
        !commands.set_index_buffer_resolved(
            *impl_->shadow_indices[slot], render::IndexFormat::uint32
        )) {
        return fail("Could not upload foliage shadow geometry/constants or bind the depth-only pipeline.");
    }
    for (const auto& draw : batch.draws) {
        if (draw.instance_count == 0U) continue;
        if (!commands.draw_indexed(
                draw.index_count, draw.instance_count, draw.first_index,
                draw.vertex_offset, draw.first_instance)) {
            return fail("Could not encode a foliage instanced shadow draw.");
        }
        result.plants += draw.instance_count;
        result.vertices += draw.vertex_count * draw.instance_count;
        result.triangles += (draw.index_count / 3U) * draw.instance_count;
    }
    return result;
}

RuntimeFoliageRenderResult RuntimeFoliageRenderer::draw_motion_vectors(
    render::CommandList& commands,
    const RuntimeRealityMatrixFrame& current_reality,
    const RuntimeRealityMatrixFrame& previous_reality,
    const RuntimeFoliageRenderDesc& desc,
    const bool history_valid
) {
    RuntimeFoliageRenderResult result;
    const auto fail = [&](const std::string_view message) {
        result.diagnostics = message;
        return result;
    };
    if (!valid() || impl_->device == nullptr || impl_->motion_pipeline == nullptr ||
        impl_->motion_constants == nullptr) {
        return fail("Foliage motion renderer is not initialized.");
    }
    auto batch = build_lod_motion_batch(
        current_reality, previous_reality, desc, history_valid, impl_->settings
    );
    if (!batch) return fail(batch.diagnostics);
    if (batch.indices.empty()) return result;

    const std::uint32_t slot = render::frame_upload_slot();
    if (slot >= render::max_frames_in_flight || impl_->motion_vertices[slot] == nullptr ||
        impl_->motion_indices[slot] == nullptr) {
        return fail("Foliage motion upload slot is outside the frame-buffered resource ring.");
    }
    const FoliageMotionConstants constants{
        .current_clip_from_world = desc.clip_from_world,
        .previous_clip_from_world = history_valid
            ? desc.previous_clip_from_world : desc.clip_from_world,
    };
    if (!impl_->motion_vertices[slot]->write(
            0U, std::as_bytes(std::span<const FoliageMotionGpuVertex>{batch.motion_vertices})
        ) ||
        !impl_->motion_indices[slot]->write(
            0U, std::as_bytes(std::span<const std::uint32_t>{batch.indices})
        ) ||
        !impl_->motion_constants->write(
            0U, std::as_bytes(std::span<const FoliageMotionConstants>{&constants, 1U})
        ) ||
        !commands.set_graphics_pipeline(*impl_->motion_pipeline) ||
        !commands.set_graphics_constant_buffer(
            foliage_motion_frame_binding, *impl_->motion_constants, 0U, sizeof(FoliageMotionConstants)
        ) ||
        !commands.set_vertex_buffer_resolved(0U, *impl_->motion_vertices[slot]) ||
        !commands.set_index_buffer_resolved(*impl_->motion_indices[slot], render::IndexFormat::uint32) ||
        !commands.draw_indexed(static_cast<std::uint32_t>(batch.indices.size()))) {
        return fail("Could not upload foliage motion geometry/constants or encode the motion draw.");
    }

    result.plants = batch.plant_count;
    result.vertices = static_cast<std::uint32_t>(batch.motion_vertices.size());
    result.triangles = static_cast<std::uint32_t>(batch.indices.size() / 3U);
    return result;
}

} // namespace vice::runtime
