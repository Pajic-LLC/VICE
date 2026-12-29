#pragma once

#include <vice/render/rhi.hpp>

#include <array>
#include <string_view>

namespace vice::runtime::detail {

inline constexpr std::uint32_t screen_space_reflections_group_size = 8U;

inline constexpr render::ShaderBindingKey screen_space_reflections_constants_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0U,
    .space = 0U,
    .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_reflections_depth_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 0U,
    .space = 0U,
    .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_reflections_color_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 1U,
    .space = 0U,
    .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_reflections_guide_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 2U,
    .space = 0U,
    .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_reflections_motion_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 3U,
    .space = 0U,
    .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_reflections_previous_depth_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 4U,
    .space = 0U,
    .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_reflections_history_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 5U,
    .space = 0U,
    .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_reflections_output_binding{
    .register_class = render::ShaderRegisterClass::unordered_access,
    .binding = 6U,
    .space = 0U,
    .array_element = 0U,
};

inline constexpr std::array screen_space_reflections_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 0U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 1U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 2U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 3U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 4U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 5U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::unordered_access,
        .binding = 6U, .space = 0U, .count = 1U, .unbounded = false,
    },
};



inline constexpr std::string_view screen_space_reflections_hlsl_source = R"(
cbuffer SsrFrame : register(b0) {
    float4 camera_position_near;
    float4 camera_forward_far;
    float4 camera_right_tan_half_fov;
    float4 camera_up_aspect;
    float4 target_size_jitter;
    float4 trace_parameters;
    float4 history_parameters;
    float4 camera_position;
    column_major float4x4 previous_view_projection;
};
Texture2D<float> camera_depth : register(t0);
Texture2D<float4> previous_scene_color : register(t1);
Texture2D<float4> surface_guide : register(t2);
Texture2D<float4> motion_vectors : register(t3);
Texture2D<float> previous_depth : register(t4);
Texture2D<float4> radiance_history : register(t5);
RWTexture2D<float4> radiance_out : register(u6);

float vice_linear_depth(float device_depth) {
    const float near_plane = max(camera_position_near.w, 0.0001);
    const float far_plane = max(camera_forward_far.w, near_plane + 0.0001);
    return (near_plane * far_plane) / max(far_plane - device_depth * (far_plane - near_plane), 0.0001);
}
float3 vice_view_position(float2 uv, float linear_depth) {
    const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0) - target_size_jitter.zw;
    return float3(ndc.x * camera_up_aspect.w * camera_right_tan_half_fov.w, ndc.y * camera_right_tan_half_fov.w, -1.0) * linear_depth;
}
float3 vice_world_from_view(float3 view_position) {
    return camera_position.xyz + camera_right_tan_half_fov.xyz * view_position.x + camera_up_aspect.xyz * view_position.y - camera_forward_far.xyz * view_position.z;
}
float2 vice_project_view(float3 view_position) {
    const float inv_z = 1.0 / max(-view_position.z, 0.0001);
    const float2 ndc = float2(view_position.x * inv_z / (camera_up_aspect.w * camera_right_tan_half_fov.w), view_position.y * inv_z / camera_right_tan_half_fov.w);
    return float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5) + target_size_jitter.zw * float2(0.5, -0.5);
}
float3 vice_oct_decode(float2 encoded) {
    float2 f = encoded * 2.0 - 1.0;
    float3 n = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    const float t = saturate(-n.z);
    n.x += n.x >= 0.0 ? -t : t;
    n.y += n.y >= 0.0 ? -t : t;
    return normalize(n);
}
float2 vice_project_previous(float3 world_position) {
    const float4 clip = mul(previous_view_projection, float4(world_position, 1.0));
    const float2 ndc = clip.xy / max(clip.w, 0.0001);
    return float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
}
bool vice_clip_screen_segment(float2 p0, float2 p1, float width, float height, out float t0, out float t1) {
    t0 = 0.0; t1 = 1.0;
    const float2 d = p1 - p0;
    const float4 p = float4(-d.x, d.x, -d.y, d.y);
    const float4 q = float4(p0.x, width - p0.x, p0.y, height - p0.y);
    [unroll] for (int i = 0; i < 4; ++i) {
        if (abs(p[i]) < 1.0e-6) {
            if (q[i] < 0.0) return false;
        } else {
            const float t = q[i] / p[i];
            if (p[i] < 0.0) t0 = max(t0, t);
            else t1 = min(t1, t);
        }
    }
    return t0 < t1;
}
float3 vice_perspective_view(float3 origin, float3 end_view, float t) {
    const float d0 = max(-origin.z, 0.0001);
    const float d1 = max(-end_view.z, 0.0001);
    const float k = lerp(1.0 / d0, 1.0 / d1, t);
    const float2 xy = lerp(origin.xy / d0, end_view.xy / d1, t) / max(k, 1.0e-6);
    return float3(xy, -1.0 / max(k, 1.0e-6));
}
bool vice_trace_hit(float3 origin, float3 ray_view, uint width, uint height, uint max_steps, out float2 hit_uv, out float hit_linear) {
    hit_uv = 0.0; hit_linear = 0.0;
    float3 end_view = origin + ray_view * 48.0;
    if (end_view.z > -camera_position_near.w) {
        if (abs(ray_view.z) < 1.0e-5) return false;
        end_view = origin + ray_view * ((-camera_position_near.w - origin.z) / ray_view.z);
    }
    const float2 p0 = vice_project_view(origin) * float2(width, height);
    const float2 p1 = vice_project_view(end_view) * float2(width, height);
    float t0; float t1;
    if (!vice_clip_screen_segment(p0, p1, float(width), float(height), t0, t1)) return false;
    const float2 clipped = lerp(p0, p1, t0);
    const float2 clipped_end = lerp(p0, p1, t1);
    const float pixel_length = max(abs(clipped_end.x - clipped.x), abs(clipped_end.y - clipped.y));
    if (pixel_length < 1.0) return false;
    const uint steps = min(max_steps, max(1u, (uint)ceil(pixel_length)));
    float prev_t = t0;
    float3 prev_view = vice_perspective_view(origin, end_view, t0);
    float prev_delta = -prev_view.z - vice_linear_depth(camera_depth.Load(int3(clamp(vice_project_view(prev_view), 0.0, 1.0) * float2(width, height), 0)));
    [loop] for (uint step = 1u; step <= steps; ++step) {
        const float t = lerp(t0, t1, (float)step / (float)steps);
        const float3 sample_view = vice_perspective_view(origin, end_view, t);
        if (sample_view.z >= -camera_position_near.w) return false;
        const float2 sample_uv = vice_project_view(sample_view);
        if (any(sample_uv < 0.0) || any(sample_uv > 1.0)) return false;
        const int2 sample_px = int2(sample_uv * float2(width, height));
        const float sample_device = camera_depth.Load(int3(sample_px, 0));
        if (sample_device >= 0.999999) {
            prev_t = t; prev_view = sample_view; prev_delta = -1.0; continue;
        }
        const float sample_linear = vice_linear_depth(sample_device);
        const float delta = -sample_view.z - sample_linear;
        if (prev_delta < 0.0 && delta >= 0.0) {
            float lo = prev_t;
            float hi = t;
            [unroll] for (uint refine = 0u; refine < 8u; ++refine) {
                const float mid_t = 0.5 * (lo + hi);
                const float3 mid = vice_perspective_view(origin, end_view, mid_t);
                const float2 mid_uv = vice_project_view(mid);
                const float mid_linear = vice_linear_depth(camera_depth.Load(int3(clamp(mid_uv, 0.0, 1.0) * float2(width, height), 0)));
                if (-mid.z >= mid_linear) hi = mid_t; else lo = mid_t;
            }
            const float3 hit_view = vice_perspective_view(origin, end_view, hi);
            hit_uv = vice_project_view(hit_view);
            hit_linear = vice_linear_depth(camera_depth.Load(int3(clamp(hit_uv, 0.0, 1.0) * float2(width, height), 0)));
            const float behind = -hit_view.z - hit_linear;
            const float thickness = max(0.08, hit_linear * 0.025);
            return hit_linear < camera_forward_far.w && behind >= 0.0 && behind <= thickness;
        }
        prev_t = t;
        prev_view = sample_view;
        prev_delta = delta;
    }
    return false;
}

[numthreads(8, 8, 1)]
void vice_screen_space_reflections_cs(uint3 id : SV_DispatchThreadID) {
    const uint width = (uint)target_size_jitter.x;
    const uint height = (uint)target_size_jitter.y;
    const uint scale = max((uint)trace_parameters.w, 1u);
    const uint trace_width = (width + scale - 1u) / scale;
    const uint trace_height = (height + scale - 1u) / scale;
    if (id.x >= trace_width || id.y >= trace_height) return;
    const uint2 pixel = min(id.xy * scale + scale / 2u, uint2(width - 1u, height - 1u));
    float4 resolved = 0.0;
    const float device_depth = camera_depth.Load(int3(pixel, 0));
    if (device_depth < 0.999999 && camera_position.w >= 0.5) {
        const float2 texel = 1.0 / float2(width, height);
        const float2 uv = (float2(pixel) + 0.5) * texel;
        const float linear_depth = vice_linear_depth(device_depth);
        const float3 view_position = vice_view_position(uv, linear_depth);
        const float3 world_position = vice_world_from_view(view_position);
        const float3 view_dir = normalize(camera_position.xyz - world_position);
        float3 normal;
        if (trace_parameters.z >= 0.5) {
            normal = vice_oct_decode(surface_guide.Load(int3(pixel, 0)).xy);
        } else {
            const float3 right = vice_view_position(uv + float2(texel.x, 0.0), vice_linear_depth(camera_depth.Load(int3(min(pixel.x + 1u, width - 1u), pixel.y, 0))));
            const float3 up = vice_view_position(uv + float2(0.0, texel.y), vice_linear_depth(camera_depth.Load(int3(pixel.x, min(pixel.y + 1u, height - 1u), 0))));
            float3 view_normal = normalize(cross(right - view_position, view_position - up));
            if (dot(view_normal, -view_position) < 0.0) view_normal = -view_normal;
            normal = normalize(camera_right_tan_half_fov.xyz * view_normal.x + camera_up_aspect.xyz * view_normal.y - camera_forward_far.xyz * view_normal.z);
        }
        const float3 reflection = normalize(reflect(-view_dir, normal));
        const float3 ray_view = float3(dot(reflection, camera_right_tan_half_fov.xyz), dot(reflection, camera_up_aspect.xyz), -dot(reflection, camera_forward_far.xyz));
        const float3 origin = view_position + ray_view * max(0.02, linear_depth * 0.002);
        float2 hit_uv; float hit_linear;
        if (vice_trace_hit(origin, ray_view, width, height, max((uint)trace_parameters.x, 8u), hit_uv, hit_linear)) {
            const float3 hit_world = vice_world_from_view(vice_view_position(hit_uv, hit_linear));
            const float2 prev_uv = vice_project_previous(hit_world);
            if (all(prev_uv >= 0.0) && all(prev_uv <= 1.0)) {
                const float3 hit_radiance = previous_scene_color.Load(int3(prev_uv * float2(width, height), 0)).rgb;
                const float edge = saturate(min(min(hit_uv.x, hit_uv.y), min(1.0 - hit_uv.x, 1.0 - hit_uv.y)) * 12.0);
                resolved = float4(max(hit_radiance, 0.0), edge);
            }
        }
    }
    for (uint oy = 0u; oy < scale; ++oy) {
        for (uint ox = 0u; ox < scale; ++ox) {
            const uint2 out_px = id.xy * scale + uint2(ox, oy);
            if (out_px.x < width && out_px.y < height) radiance_out[out_px] = resolved;
        }
    }
}
)";


inline constexpr std::string_view screen_space_reflections_metal_source = R"(
#include <metal_stdlib>
using namespace metal;
struct SsrFrame {
    float4 camera_position_near;
    float4 camera_forward_far;
    float4 camera_right_tan_half_fov;
    float4 camera_up_aspect;
    float4 target_size_jitter;
    float4 trace_parameters;
    float4 history_parameters;
    float4 camera_position;
    float4x4 previous_view_projection;
};
float vice_linear_depth(float device_depth, constant SsrFrame& frame) {
    const float near_plane = max(frame.camera_position_near.w, 0.0001f);
    const float far_plane = max(frame.camera_forward_far.w, near_plane + 0.0001f);
    return (near_plane * far_plane) / max(far_plane - device_depth * (far_plane - near_plane), 0.0001f);
}
float3 vice_view_position(float2 uv, float linear_depth, constant SsrFrame& frame) {
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f) - frame.target_size_jitter.zw;
    return float3(ndc.x * frame.camera_up_aspect.w * frame.camera_right_tan_half_fov.w, ndc.y * frame.camera_right_tan_half_fov.w, -1.0f) * linear_depth;
}
float3 vice_world_from_view(float3 view_position, constant SsrFrame& frame) {
    return frame.camera_position.xyz + frame.camera_right_tan_half_fov.xyz * view_position.x + frame.camera_up_aspect.xyz * view_position.y - frame.camera_forward_far.xyz * view_position.z;
}
float2 vice_project_view(float3 view_position, constant SsrFrame& frame) {
    const float inv_z = 1.0f / max(-view_position.z, 0.0001f);
    const float2 ndc = float2(view_position.x * inv_z / (frame.camera_up_aspect.w * frame.camera_right_tan_half_fov.w), view_position.y * inv_z / frame.camera_right_tan_half_fov.w);
    return float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) + frame.target_size_jitter.zw * float2(0.5f, -0.5f);
}
float3 vice_oct_decode(float2 encoded) {
    float2 f = encoded * 2.0f - 1.0f;
    float3 n = float3(f.x, f.y, 1.0f - abs(f.x) - abs(f.y));
    const float t = saturate(-n.z);
    n.x += n.x >= 0.0f ? -t : t;
    n.y += n.y >= 0.0f ? -t : t;
    return normalize(n);
}
float2 vice_project_previous(float3 world_position, constant SsrFrame& frame) {
    const float4 clip = frame.previous_view_projection * float4(world_position, 1.0f);
    const float2 ndc = clip.xy / max(clip.w, 0.0001f);
    return float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f);
}
bool vice_clip_screen_segment(float2 p0, float2 p1, float width, float height, thread float& t0, thread float& t1) {
    t0 = 0.0f; t1 = 1.0f;
    const float2 d = p1 - p0;
    const float4 p = float4(-d.x, d.x, -d.y, d.y);
    const float4 q = float4(p0.x, width - p0.x, p0.y, height - p0.y);
    for (int i = 0; i < 4; ++i) {
        if (abs(p[i]) < 1.0e-6f) {
            if (q[i] < 0.0f) return false;
        } else {
            const float t = q[i] / p[i];
            if (p[i] < 0.0f) t0 = max(t0, t);
            else t1 = min(t1, t);
        }
    }
    return t0 < t1;
}
float3 vice_perspective_view(float3 origin, float3 end_view, float t) {
    const float d0 = max(-origin.z, 0.0001f);
    const float d1 = max(-end_view.z, 0.0001f);
    const float k = mix(1.0f / d0, 1.0f / d1, t);
    const float2 xy = mix(origin.xy / d0, end_view.xy / d1, t) / max(k, 1.0e-6f);
    return float3(xy, -1.0f / max(k, 1.0e-6f));
}
kernel void vice_screen_space_reflections_cs(
    constant SsrFrame& frame [[buffer(0)]],
    depth2d<float> camera_depth [[texture(0)]],
    texture2d<float> previous_scene_color [[texture(1)]],
    texture2d<float> surface_guide [[texture(2)]],
    texture2d<float> motion_vectors [[texture(3)]],
    depth2d<float> previous_depth [[texture(4)]],
    texture2d<float> radiance_history [[texture(5)]],
    texture2d<float, access::write> radiance_out [[texture(6)]],
    uint2 id [[thread_position_in_grid]]) {
    const uint width = (uint)frame.target_size_jitter.x;
    const uint height = (uint)frame.target_size_jitter.y;
    const uint scale = max((uint)frame.trace_parameters.w, 1u);
    const uint trace_width = (width + scale - 1u) / scale;
    const uint trace_height = (height + scale - 1u) / scale;
    if (id.x >= trace_width || id.y >= trace_height) return;
    const uint2 pixel = min(id * scale + scale / 2u, uint2(width - 1u, height - 1u));
    float4 resolved = float4(0.0f);
    const float device_depth = camera_depth.read(pixel);
    if (device_depth < 0.999999f && frame.camera_position.w >= 0.5f) {
        const float2 texel = 1.0f / float2(width, height);
        const float2 uv = (float2(pixel) + 0.5f) * texel;
        const float linear_depth = vice_linear_depth(device_depth, frame);
        const float3 view_position = vice_view_position(uv, linear_depth, frame);
        const float3 world_position = vice_world_from_view(view_position, frame);
        const float3 view_dir = normalize(frame.camera_position.xyz - world_position);
        float3 normal;
        if (frame.trace_parameters.z >= 0.5f) {
            normal = vice_oct_decode(surface_guide.read(pixel).xy);
        } else {
            const uint2 right_id = uint2(min(pixel.x + 1u, width - 1u), pixel.y);
            const uint2 up_id = uint2(pixel.x, min(pixel.y + 1u, height - 1u));
            const float3 right = vice_view_position(uv + float2(texel.x, 0.0f), vice_linear_depth(camera_depth.read(right_id), frame), frame);
            const float3 up = vice_view_position(uv + float2(0.0f, texel.y), vice_linear_depth(camera_depth.read(up_id), frame), frame);
            float3 view_normal = normalize(cross(right - view_position, view_position - up));
            if (dot(view_normal, -view_position) < 0.0f) view_normal = -view_normal;
            normal = normalize(frame.camera_right_tan_half_fov.xyz * view_normal.x + frame.camera_up_aspect.xyz * view_normal.y - frame.camera_forward_far.xyz * view_normal.z);
        }
        const float3 reflection = normalize(reflect(-view_dir, normal));
        const float3 ray_view = float3(dot(reflection, frame.camera_right_tan_half_fov.xyz), dot(reflection, frame.camera_up_aspect.xyz), -dot(reflection, frame.camera_forward_far.xyz));
        const float3 origin = view_position + ray_view * max(0.02f, linear_depth * 0.002f);
        float3 end_view = origin + ray_view * 48.0f;
        if (end_view.z > -frame.camera_position_near.w && abs(ray_view.z) >= 1.0e-5f) {
            end_view = origin + ray_view * ((-frame.camera_position_near.w - origin.z) / ray_view.z);
        }
        const float2 p0 = vice_project_view(origin, frame) * float2(width, height);
        const float2 p1 = vice_project_view(end_view, frame) * float2(width, height);
        float t0; float t1;
        if (vice_clip_screen_segment(p0, p1, float(width), float(height), t0, t1)) {
            const float2 clipped = mix(p0, p1, t0);
            const float2 clipped_end = mix(p0, p1, t1);
            const float pixel_length = max(abs(clipped_end.x - clipped.x), abs(clipped_end.y - clipped.y));
            const uint max_steps = max((uint)frame.trace_parameters.x, 8u);
            const uint steps = pixel_length < 1.0f ? 0u : min(max_steps, max(1u, (uint)ceil(pixel_length)));
            float prev_t = t0;
            float3 prev_view = vice_perspective_view(origin, end_view, t0);
            float prev_delta = -prev_view.z - vice_linear_depth(camera_depth.read(uint2(clamp(vice_project_view(prev_view, frame), 0.0f, 1.0f) * float2(width, height))), frame);
            bool hit = false;
            float2 hit_uv = uv;
            float hit_linear = linear_depth;
            for (uint step = 1u; step <= steps; ++step) {
                const float t = mix(t0, t1, float(step) / float(steps));
                const float3 sample_view = vice_perspective_view(origin, end_view, t);
                if (sample_view.z >= -frame.camera_position_near.w) break;
                const float2 sample_uv = vice_project_view(sample_view, frame);
                if (any(sample_uv < 0.0f) || any(sample_uv > 1.0f)) break;
                const uint2 sample_px = uint2(clamp(sample_uv, 0.0f, 1.0f) * float2(width, height));
                const float sample_device = camera_depth.read(sample_px);
                if (sample_device >= 0.999999f) { prev_t = t; prev_view = sample_view; prev_delta = -1.0f; continue; }
                const float sample_linear = vice_linear_depth(sample_device, frame);
                const float delta = -sample_view.z - sample_linear;
                if (prev_delta < 0.0f && delta >= 0.0f) {
                    float lo = prev_t;
                    float hi = t;
                    for (uint refine = 0u; refine < 8u; ++refine) {
                        const float mid_t = 0.5f * (lo + hi);
                        const float3 mid = vice_perspective_view(origin, end_view, mid_t);
                        const float2 mid_uv = vice_project_view(mid, frame);
                        const float mid_linear = vice_linear_depth(camera_depth.read(uint2(clamp(mid_uv, 0.0f, 1.0f) * float2(width, height))), frame);
                        if (-mid.z >= mid_linear) hi = mid_t; else lo = mid_t;
                    }
                    const float3 hit_view = vice_perspective_view(origin, end_view, hi);
                    hit_uv = vice_project_view(hit_view, frame);
                    hit_linear = vice_linear_depth(camera_depth.read(uint2(clamp(hit_uv, 0.0f, 1.0f) * float2(width, height))), frame);
                    const float behind = -hit_view.z - hit_linear;
                    const float thickness = max(0.08f, hit_linear * 0.025f);
                    hit = hit_linear < frame.camera_forward_far.w && behind >= 0.0f && behind <= thickness;
                    break;
                }
                prev_t = t;
                prev_view = sample_view;
                prev_delta = delta;
            }
            if (hit) {
                const float3 hit_world = vice_world_from_view(vice_view_position(hit_uv, hit_linear, frame), frame);
                const float2 prev_uv = vice_project_previous(hit_world, frame);
                if (all(prev_uv >= 0.0f) && all(prev_uv <= 1.0f)) {
                    const float edge = saturate(min(min(hit_uv.x, hit_uv.y), min(1.0f - hit_uv.x, 1.0f - hit_uv.y)) * 12.0f);
                    resolved = float4(max(previous_scene_color.read(uint2(prev_uv * float2(width, height))).rgb, 0.0f), edge);
                }
            }
        }
    }
    for (uint oy = 0u; oy < scale; ++oy) {
        for (uint ox = 0u; ox < scale; ++ox) {
            const uint2 out_px = id * scale + uint2(ox, oy);
            if (out_px.x < width && out_px.y < height) radiance_out.write(resolved, out_px);
        }
    }
}
)";

} // namespace vice::runtime::detail