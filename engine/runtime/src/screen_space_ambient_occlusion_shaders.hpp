#pragma once

#include <vice/render/rhi.hpp>

#include <array>
#include <string_view>

namespace vice::runtime::detail {

inline constexpr std::uint32_t screen_space_ao_group_size = 8U;

inline constexpr render::ShaderBindingKey screen_space_ao_constants_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0U,
    .space = 0U,
    .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_ao_depth_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 0U,
    .space = 0U,
    .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_ao_visibility_binding{
    .register_class = render::ShaderRegisterClass::unordered_access,
    .binding = 1U,
    .space = 0U,
    .array_element = 0U,
};

inline constexpr std::array screen_space_ao_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0U,
        .space = 0U,
        .count = 1U,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 0U,
        .space = 0U,
        .count = 1U,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::unordered_access,
        .binding = 1U,
        .space = 0U,
        .count = 1U,
        .unbounded = false,
    },
};

inline constexpr std::string_view screen_space_ao_hlsl_source = R"(
cbuffer AoFrame : register(b0) {
    float4 camera_position_near;
    float4 camera_forward_far;
    float4 camera_right_tan_half_fov;
    float4 camera_up_aspect;
    float4 target_size_jitter;
    float4 ao_parameters;
};
Texture2D<float> camera_depth : register(t0);
RWTexture2D<float> visibility_out : register(u1);

float vice_linear_depth(float device_depth) {
    const float near_plane = max(camera_position_near.w, 0.0001);
    const float far_plane = max(camera_forward_far.w, near_plane + 0.0001);
    return (near_plane * far_plane) / max(far_plane - device_depth * (far_plane - near_plane), 0.0001);
}

float3 vice_view_position(float2 uv, float linear_depth) {
    const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0) - target_size_jitter.zw;
    const float tan_half = camera_right_tan_half_fov.w;
    const float aspect = camera_up_aspect.w;
    return float3(ndc.x * aspect * tan_half, ndc.y * tan_half, -1.0) * linear_depth;
}

[numthreads(8, 8, 1)]
void vice_runtime_ssao_cs(uint3 id : SV_DispatchThreadID) {
    const uint width = (uint)target_size_jitter.x;
    const uint height = (uint)target_size_jitter.y;
    if (id.x >= width || id.y >= height) return;
    const float device_depth = camera_depth.Load(int3(id.xy, 0));
    if (device_depth >= 0.999999) {
        visibility_out[id.xy] = 1.0;
        return;
    }
    const float2 texel = 1.0 / float2(width, height);
    const float2 uv = (float2(id.xy) + 0.5) * texel;
    const float linear_depth = vice_linear_depth(device_depth);
    const float3 center = vice_view_position(uv, linear_depth);
    const float3 right = vice_view_position(uv + float2(texel.x, 0.0),
        vice_linear_depth(camera_depth.Load(int3(min(id.x + 1, width - 1), id.y, 0))));
    const float3 up = vice_view_position(uv + float2(0.0, texel.y),
        vice_linear_depth(camera_depth.Load(int3(id.x, min(id.y + 1, height - 1), 0))));
    float3 normal = normalize(cross(right - center, center - up));
    if (dot(normal, -center) < 0.0) normal = -normal;

    const uint slices = max((uint)ao_parameters.z, 1);
    const uint steps = max((uint)ao_parameters.w, 1);
    const float radius = max(ao_parameters.x, 0.05);
    const float intensity = max(ao_parameters.y, 0.0);
    float occlusion = 0.0;
    for (uint slice = 0; slice < slices; ++slice) {
        const float angle = (6.2831853 * (slice + 0.5)) / slices;
        const float2 dir = float2(cos(angle), sin(angle));
        float horizon = -1.0;
        for (uint step = 1; step <= steps; ++step) {
            const float t = (step + 0.35) / steps;
            const float2 sample_uv = uv + dir * texel * (2.0 + t * radius * 48.0 / max(linear_depth, 0.2));
            if (any(sample_uv < 0.0) || any(sample_uv > 1.0)) continue;
            const int2 sample_px = int2(sample_uv * float2(width, height));
            const float sample_device = camera_depth.Load(int3(sample_px, 0));
            if (sample_device >= 0.999999) continue;
            const float3 sample_pos = vice_view_position(sample_uv, vice_linear_depth(sample_device));
            const float3 delta = sample_pos - center;
            const float dist = length(delta);
            if (dist < 0.0001 || dist > radius * 2.4) continue;
            const float nd = dot(normal, delta / dist);
            const float range = saturate(1.0 - dist / (radius * 2.4));
            horizon = max(horizon, nd * range);
        }
        occlusion += saturate(horizon);
    }
    const float visibility = saturate(1.0 - intensity * (occlusion / slices));
    visibility_out[id.xy] = visibility;
}
)";

inline constexpr std::string_view screen_space_ao_metal_source = R"(
#include <metal_stdlib>
using namespace metal;

struct AoFrame {
    float4 camera_position_near;
    float4 camera_forward_far;
    float4 camera_right_tan_half_fov;
    float4 camera_up_aspect;
    float4 target_size_jitter;
    float4 ao_parameters;
};

float vice_linear_depth(float device_depth, constant AoFrame& frame) {
    const float near_plane = max(frame.camera_position_near.w, 0.0001f);
    const float far_plane = max(frame.camera_forward_far.w, near_plane + 0.0001f);
    return (near_plane * far_plane) / max(far_plane - device_depth * (far_plane - near_plane), 0.0001f);
}

float3 vice_view_position(float2 uv, float linear_depth, constant AoFrame& frame) {
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f) - frame.target_size_jitter.zw;
    const float tan_half = frame.camera_right_tan_half_fov.w;
    const float aspect = frame.camera_up_aspect.w;
    return float3(ndc.x * aspect * tan_half, ndc.y * tan_half, -1.0f) * linear_depth;
}

kernel void vice_runtime_ssao_cs(
    constant AoFrame& frame [[buffer(0)]],
    depth2d<float> camera_depth [[texture(0)]],
    texture2d<float, access::write> visibility_out [[texture(1)]],
    uint2 id [[thread_position_in_grid]]) {
    const uint width = (uint)frame.target_size_jitter.x;
    const uint height = (uint)frame.target_size_jitter.y;
    if (id.x >= width || id.y >= height) return;
    const float device_depth = camera_depth.read(id);
    if (device_depth >= 0.999999f) {
        visibility_out.write(1.0f, id);
        return;
    }
    const float2 texel = 1.0f / float2(width, height);
    const float2 uv = (float2(id) + 0.5f) * texel;
    const float linear_depth = vice_linear_depth(device_depth, frame);
    const float3 center = vice_view_position(uv, linear_depth, frame);
    const uint2 right_id = uint2(min(id.x + 1, width - 1), id.y);
    const uint2 up_id = uint2(id.x, min(id.y + 1, height - 1));
    const float3 right = vice_view_position(uv + float2(texel.x, 0.0f),
        vice_linear_depth(camera_depth.read(right_id), frame), frame);
    const float3 up = vice_view_position(uv + float2(0.0f, texel.y),
        vice_linear_depth(camera_depth.read(up_id), frame), frame);
    float3 normal = normalize(cross(right - center, center - up));
    if (dot(normal, -center) < 0.0f) normal = -normal;

    const uint slices = max((uint)frame.ao_parameters.z, 1u);
    const uint steps = max((uint)frame.ao_parameters.w, 1u);
    const float radius = max(frame.ao_parameters.x, 0.05f);
    const float intensity = max(frame.ao_parameters.y, 0.0f);
    float occlusion = 0.0f;
    for (uint slice = 0; slice < slices; ++slice) {
        const float angle = (6.2831853f * (slice + 0.5f)) / slices;
        const float2 dir = float2(cos(angle), sin(angle));
        float horizon = -1.0f;
        for (uint step = 1; step <= steps; ++step) {
            const float t = (step + 0.35f) / steps;
            const float2 sample_uv = uv + dir * texel * (2.0f + t * radius * 48.0f / max(linear_depth, 0.2f));
            if (any(sample_uv < 0.0f) || any(sample_uv > 1.0f)) continue;
            const uint2 sample_px = uint2(sample_uv * float2(width, height));
            const float sample_device = camera_depth.read(sample_px);
            if (sample_device >= 0.999999f) continue;
            const float3 sample_pos = vice_view_position(sample_uv, vice_linear_depth(sample_device, frame), frame);
            const float3 delta = sample_pos - center;
            const float dist = length(delta);
            if (dist < 0.0001f || dist > radius * 2.4f) continue;
            const float nd = dot(normal, delta / dist);
            const float range = saturate(1.0f - dist / (radius * 2.4f));
            horizon = max(horizon, nd * range);
        }
        occlusion += saturate(horizon);
    }
    visibility_out.write(saturate(1.0f - intensity * (occlusion / slices)), id);
}
)";

} // namespace vice::runtime::detail
