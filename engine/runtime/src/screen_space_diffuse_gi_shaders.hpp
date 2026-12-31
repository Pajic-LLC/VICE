#pragma once

#include <vice/render/rhi.hpp>

#include <array>
#include <cstdint>
#include <string_view>

namespace vice::runtime::detail {

inline constexpr std::uint32_t screen_space_diffuse_gi_group_size = 8U;

inline constexpr render::ShaderBindingKey screen_space_diffuse_gi_constants_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_diffuse_gi_depth_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 0U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_diffuse_gi_color_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 1U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_diffuse_gi_guide_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 2U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_diffuse_gi_motion_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 3U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_diffuse_gi_previous_depth_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 4U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_diffuse_gi_history_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 5U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_diffuse_gi_half_depth_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 9U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_diffuse_gi_output_binding{
    .register_class = render::ShaderRegisterClass::unordered_access,
    .binding = 6U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_diffuse_gi_environment_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 7U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_diffuse_gi_environment_sampler_binding{
    .register_class = render::ShaderRegisterClass::sampler,
    .binding = 0U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey screen_space_diffuse_gi_half_depth_output_binding{
    .register_class = render::ShaderRegisterClass::unordered_access,
    .binding = 8U, .space = 0U, .array_element = 0U,
};

// Each kernel declares only the resources it uses. Metal requires every
// resource in a pipeline layout to be bound before dispatch, so the trace and
// upsample pipelines must not share the union of both kernels.
// Trace: b0, t0-t5, t7, s0, u6, u8.
inline constexpr std::array screen_space_diffuse_gi_trace_resources{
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
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::unordered_access,
        .binding = 8U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 7U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::sampler,
        .binding = 0U, .space = 0U, .count = 1U, .unbounded = false,
    },
};

// Upsample: b0, t0-t5, t9, u6.
inline constexpr std::array screen_space_diffuse_gi_upsample_resources{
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
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 9U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::unordered_access,
        .binding = 6U, .space = 0U, .count = 1U, .unbounded = false,
    },
};


inline constexpr std::string_view screen_space_diffuse_gi_hlsl_source = R"VICE_SSGI_HLSL(// Original VICE screen-space diffuse GI implementation.
// The trace and resolve kernels share the same source for Metal and D3D12.

cbuffer SsgiFrame : register(b0) {
    float4 camera_position_near;
    float4 camera_forward_far;
    float4 camera_right_tan_half_fov;
    float4 camera_up_aspect;
    float4 target_size_jitter;
    float4 trace_parameters;
    float4 history_parameters;
};
Texture2D<float> camera_depth : register(t0);
Texture2D<float4> previous_scene_color : register(t1);
Texture2D<float4> surface_guide : register(t2);
Texture2D<float4> motion_vectors : register(t3);
Texture2D<float> previous_depth : register(t4);
Texture2D<float4> radiance_history : register(t5);
Texture2D<float> half_depth_in : register(t9);
RWTexture2D<float4> radiance_out : register(u6);
RWTexture2D<float> half_depth_out : register(u8);
Texture2D<float4> environment_irradiance : register(t7);
SamplerState environment_sampler : register(s0);

static const float VICE_SSGI_PI = 3.14159265358979323846;

float3 vice_ssgi_finite(float3 value) {
    // NaN fails the comparison and infinity exceeds the clamp.
    return value.x == value.x && value.y == value.y && value.z == value.z
        ? clamp(value, 0.0, 65504.0)
        : 0.0;
}

// Sky irradiance arriving from a missed direction, divided by PI so it is
// expressed as the same cosine-weighted average radiance the GPU PBR
// diffuse environment term uses (irradiance * intensity / PI).
float3 vice_ssgi_environment_radiance(float3 direction) {
    const float3 d = normalize(direction);
    const float longitude = atan2(d.z, d.x) + camera_position_near.z;
    const float latitude = acos(clamp(d.y, -1.0, 1.0));
    const float2 uv = float2(
        frac(longitude / (2.0 * VICE_SSGI_PI) + 0.5),
        latitude / VICE_SSGI_PI
    );
    return vice_ssgi_finite(
        environment_irradiance.SampleLevel(environment_sampler, uv, 0.0).rgb
    ) * max(camera_position_near.y, 0.0);
}

float vice_ssgi_linear_depth(float device_depth) {
    const float near_plane = max(camera_position_near.w, 0.0001);
    const float far_plane = max(camera_forward_far.w, near_plane + 0.0001);
    return (near_plane * far_plane) /
        max(far_plane - device_depth * (far_plane - near_plane), 0.0001);
}

float3 vice_ssgi_view_position(float2 uv, float linear_depth) {
    const float2 ndc =
        float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0) - target_size_jitter.zw;
    return float3(
        ndc.x * camera_up_aspect.w * camera_right_tan_half_fov.w,
        ndc.y * camera_right_tan_half_fov.w,
        -1.0
    ) * linear_depth;
}

float3 vice_ssgi_oct_decode(float2 encoded) {
    float2 f = encoded * 2.0 - 1.0;
    float3 n = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    const float t = saturate(-n.z);
    n.x += n.x >= 0.0 ? -t : t;
    n.y += n.y >= 0.0 ? -t : t;
    return normalize(n);
}

float3 vice_ssgi_world_normal(uint2 pixel, float2 uv, float linear_depth) {
    if (camera_position_near.x >= 0.5) {
        return vice_ssgi_oct_decode(surface_guide.Load(int3(pixel, 0)).xy);
    }
    const uint width = (uint)target_size_jitter.x;
    const uint height = (uint)target_size_jitter.y;
    const float2 texel = 1.0 / float2(width, height);
    const float3 center = vice_ssgi_view_position(uv, linear_depth);
    const float3 right = vice_ssgi_view_position(
        uv + float2(texel.x, 0.0),
        vice_ssgi_linear_depth(camera_depth.Load(int3(min(pixel.x + 1u, width - 1u), pixel.y, 0)))
    );
    const float3 up = vice_ssgi_view_position(
        uv + float2(0.0, texel.y),
        vice_ssgi_linear_depth(camera_depth.Load(int3(pixel.x, min(pixel.y + 1u, height - 1u), 0)))
    );
    float3 view_normal = normalize(cross(right - center, center - up));
    if (dot(view_normal, -center) < 0.0) view_normal = -view_normal;
    return normalize(
        camera_right_tan_half_fov.xyz * view_normal.x +
        camera_up_aspect.xyz * view_normal.y -
        camera_forward_far.xyz * view_normal.z
    );
}

float2 vice_ssgi_project_view(float3 view_position) {
    const float inv_z = 1.0 / max(-view_position.z, 0.0001);
    const float2 ndc = float2(
        view_position.x * inv_z /
            (camera_up_aspect.w * camera_right_tan_half_fov.w),
        view_position.y * inv_z / camera_right_tan_half_fov.w
    );
    return float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5) +
        target_size_jitter.zw * float2(0.5, -0.5);
}

bool vice_ssgi_clip_segment(
    float2 p0,
    float2 p1,
    float width,
    float height,
    out float t0,
    out float t1
) {
    t0 = 0.0;
    t1 = 1.0;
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

float3 vice_ssgi_perspective_view(float3 origin, float3 end_view, float t) {
    const float d0 = max(-origin.z, 0.0001);
    const float d1 = max(-end_view.z, 0.0001);
    const float k = lerp(1.0 / d0, 1.0 / d1, t);
    const float2 xy =
        lerp(origin.xy / d0, end_view.xy / d1, t) / max(k, 1.0e-6);
    return float3(xy, -1.0 / max(k, 1.0e-6));
}

bool vice_ssgi_trace_hit(
    float3 origin,
    float3 ray_view,
    uint width,
    uint height,
    uint max_steps,
    float max_distance,
    out float2 hit_uv,
    out float hit_linear,
    out float hit_distance
) {
    hit_uv = 0.0;
    hit_linear = 0.0;
    hit_distance = 0.0;
    float3 end_view = origin + ray_view * max_distance;
    if (end_view.z > -camera_position_near.w) {
        if (abs(ray_view.z) < 1.0e-5) return false;
        end_view = origin +
            ray_view * ((-camera_position_near.w - origin.z) / ray_view.z);
    }
    const float2 p0 = vice_ssgi_project_view(origin) * float2(width, height);
    const float2 p1 = vice_ssgi_project_view(end_view) * float2(width, height);
    float t0;
    float t1;
    if (!vice_ssgi_clip_segment(p0, p1, float(width), float(height), t0, t1)) {
        return false;
    }
    const float2 clipped = lerp(p0, p1, t0);
    const float2 clipped_end = lerp(p0, p1, t1);
    const float pixel_length = max(
        abs(clipped_end.x - clipped.x),
        abs(clipped_end.y - clipped.y)
    );
    if (pixel_length < 1.0) return false;
    const uint steps = min(max_steps, max(1u, (uint)ceil(pixel_length)));
    float previous_t = t0;
    const float3 first_view = vice_ssgi_perspective_view(origin, end_view, t0);
    float previous_delta = -first_view.z - vice_ssgi_linear_depth(
        camera_depth.Load(int3(
            clamp(vice_ssgi_project_view(first_view), 0.0, 1.0) *
                float2(width, height),
            0
        ))
    );
    [loop] for (uint step = 1u; step <= steps; ++step) {
        const float t = lerp(t0, t1, (float)step / (float)steps);
        const float3 sample_view = vice_ssgi_perspective_view(origin, end_view, t);
        if (sample_view.z >= -camera_position_near.w) return false;
        const float2 sample_uv = vice_ssgi_project_view(sample_view);
        if (any(sample_uv < 0.0) || any(sample_uv > 1.0)) return false;
        const int2 sample_pixel = int2(sample_uv * float2(width, height));
        const float sample_device = camera_depth.Load(int3(sample_pixel, 0));
        if (sample_device >= 0.999999) {
            previous_t = t;
            previous_delta = -1.0;
            continue;
        }
        const float sample_linear = vice_ssgi_linear_depth(sample_device);
        const float delta = -sample_view.z - sample_linear;
        if (previous_delta < 0.0 && delta >= 0.0) {
            float lo = previous_t;
            float hi = t;
            [unroll] for (uint refine = 0u; refine < 8u; ++refine) {
                const float mid_t = 0.5 * (lo + hi);
                const float3 mid = vice_ssgi_perspective_view(origin, end_view, mid_t);
                const float2 mid_uv = vice_ssgi_project_view(mid);
                const float mid_linear = vice_ssgi_linear_depth(
                    camera_depth.Load(int3(
                        clamp(mid_uv, 0.0, 1.0) * float2(width, height),
                        0
                    ))
                );
                if (-mid.z >= mid_linear) hi = mid_t;
                else lo = mid_t;
            }
            const float3 hit_view = vice_ssgi_perspective_view(origin, end_view, hi);
            hit_uv = vice_ssgi_project_view(hit_view);
            hit_linear = vice_ssgi_linear_depth(camera_depth.Load(int3(
                clamp(hit_uv, 0.0, 1.0) * float2(width, height),
                0
            )));
            const float behind = -hit_view.z - hit_linear;
            hit_distance = length(hit_view - origin);
            const float thickness = max(0.06, hit_linear * 0.02);
            return hit_linear < camera_forward_far.w &&
                behind >= 0.0 && behind <= thickness;
        }
        previous_t = t;
        previous_delta = delta;
    }
    return false;
}

uint vice_ssgi_hash(uint value) {
    value ^= value >> 16u;
    value *= 0x7FEB352Du;
    value ^= value >> 15u;
    value *= 0x846CA68Bu;
    value ^= value >> 16u;
    return value;
}

float vice_ssgi_random(uint seed) {
    return (float)(vice_ssgi_hash(seed) & 0x00FFFFFFu) / 16777216.0;
}

float3 vice_ssgi_cosine_direction(float3 normal, float u1, float u2) {
    const float radius = sqrt(saturate(u1));
    const float phi = 6.28318530718 * u2;
    const float local_x = radius * cos(phi);
    const float local_y = radius * sin(phi);
    const float local_z = sqrt(max(1.0 - u1, 0.0));
    const float3 helper = abs(normal.z) < 0.999
        ? float3(0.0, 0.0, 1.0)
        : float3(0.0, 1.0, 0.0);
    const float3 tangent = normalize(cross(helper, normal));
    const float3 bitangent = cross(normal, tangent);
    return normalize(
        tangent * local_x + bitangent * local_y + normal * local_z
    );
}

[numthreads(8, 8, 1)]
void vice_screen_space_diffuse_gi_trace_cs(uint3 id : SV_DispatchThreadID) {
    const uint width = (uint)target_size_jitter.x;
    const uint height = (uint)target_size_jitter.y;
    const uint scale = max((uint)trace_parameters.w, 1u);
    const uint trace_width = (width + scale - 1u) / scale;
    const uint trace_height = (height + scale - 1u) / scale;
    if (id.x >= trace_width || id.y >= trace_height) return;

    const uint2 pixel = min(
        id.xy * scale + scale / 2u,
        uint2(width - 1u, height - 1u)
    );
    const float device_depth = camera_depth.Load(int3(pixel, 0));
    if (device_depth >= 0.999999) {
        radiance_out[id.xy] = 0.0;
        half_depth_out[id.xy] = 0.0;
        return;
    }

    const float2 uv = (float2(pixel) + 0.5) / float2(width, height);
    const float linear_depth = vice_ssgi_linear_depth(device_depth);
    if (history_parameters.x < 0.5) {
        radiance_out[id.xy] = 0.0;
        half_depth_out[id.xy] = linear_depth;
        return;
    }
    const float3 view_position = vice_ssgi_view_position(uv, linear_depth);
    const float3 world_normal = vice_ssgi_world_normal(pixel, uv, linear_depth);
    const uint ray_count = clamp((uint)trace_parameters.x, 1u, 8u);
    const uint max_steps = max((uint)trace_parameters.y, 8u);
    const float max_distance = max(trace_parameters.z, 0.25);
    const uint pixel_seed = pixel.x ^ (pixel.y * 0x9E3779B9u);
    float3 accumulated = 0.0;

    [loop] for (uint ray_index = 0u; ray_index < ray_count; ++ray_index) {
        const uint seed = pixel_seed ^
            ((uint)history_parameters.y * 0x85EBCA6Bu) ^
            (ray_index * 0xC2B2AE35u);
        const float u1 = vice_ssgi_random(seed);
        const float u2 = frac(
            vice_ssgi_random(seed ^ 0xA511E9B3u) +
            (float)ray_index * 0.61803398875
        );
        const float3 world_direction =
            vice_ssgi_cosine_direction(world_normal, u1, u2);
        const float3 ray_view = float3(
            dot(world_direction, camera_right_tan_half_fov.xyz),
            dot(world_direction, camera_up_aspect.xyz),
            -dot(world_direction, camera_forward_far.xyz)
        );
        const float3 origin = view_position +
            ray_view * max(0.025, linear_depth * 0.0015);
        float2 hit_uv;
        float hit_linear;
        float hit_distance;
        // Every ray contributes one sample. A ray that misses, leaves the
        // screen, or cannot read previous lit radiance contributes the sky
        // irradiance for its direction, so partial hits are not brighter
        // than the hemisphere average.
        float3 sample_radiance = vice_ssgi_environment_radiance(world_direction);
        if (vice_ssgi_trace_hit(
                origin, ray_view, width, height, max_steps, max_distance,
                hit_uv, hit_linear, hit_distance
            )) {
            const uint2 hit_pixel = min(
                uint2(hit_uv * float2(width, height)),
                uint2(width - 1u, height - 1u)
            );
            const float2 hit_motion = motion_vectors.Load(int3(hit_pixel, 0)).xy;
            const float2 previous_hit_uv = hit_uv - hit_motion;
            if (all(previous_hit_uv >= 0.0) && all(previous_hit_uv <= 1.0)) {
                const uint2 previous_hit_pixel = min(
                    uint2(previous_hit_uv * float2(width, height)),
                    uint2(width - 1u, height - 1u)
                );
                const float previous_hit_device =
                    previous_depth.Load(int3(previous_hit_pixel, 0));
                const float previous_hit_linear =
                    vice_ssgi_linear_depth(previous_hit_device);
                const float hit_depth_delta = abs(previous_hit_linear - hit_linear) /
                    max(hit_linear, 0.1);
                if (previous_hit_device < 0.999999 &&
                    hit_depth_delta <= max(history_parameters.w * 4.0, 0.12)) {
                    const float edge = saturate(min(
                        min(hit_uv.x, hit_uv.y),
                        min(1.0 - hit_uv.x, 1.0 - hit_uv.y)
                    ) * 12.0);
                    const float distance_weight =
                        saturate(1.0 - hit_distance / max_distance);
                    const float weight = edge * distance_weight;
                    const float3 hit_radiance = min(
                        vice_ssgi_finite(
                            previous_scene_color.Load(int3(previous_hit_pixel, 0)).rgb
                        ),
                        32.0
                    );
                    sample_radiance = lerp(sample_radiance, hit_radiance, weight);
                }
            }
        }
        accumulated += sample_radiance;
    }

    float3 resolved = accumulated / (float)ray_count;
    float effective_samples = 9.0;

    if (history_parameters.x >= 0.5) {
        const float2 receiver_motion =
            motion_vectors.Load(int3(pixel, 0)).xy;
        const float2 previous_uv = uv - receiver_motion;
        if (all(previous_uv >= 0.0) && all(previous_uv <= 1.0)) {
            const uint2 previous_pixel = min(
                uint2(previous_uv * float2(width, height)),
                uint2(width - 1u, height - 1u)
            );
            const float previous_device =
                previous_depth.Load(int3(previous_pixel, 0));
            if (previous_device < 0.999999) {
                const float previous_linear =
                    vice_ssgi_linear_depth(previous_device);
                const float relative_error =
                    abs(previous_linear - linear_depth) / max(linear_depth, 0.1);
                const float motion_weight =
                    saturate(1.0 - length(receiver_motion) * 24.0);
                if (relative_error <= history_parameters.w && motion_weight > 0.0) {
                    const uint2 history_pixel = min(
                        uint2(previous_uv * float2(trace_width, trace_height)),
                        uint2(trace_width - 1u, trace_height - 1u)
                    );
                    const float4 history =
                        radiance_history.Load(int3(history_pixel, 0));
                    const float blend = saturate(
                        history_parameters.z * motion_weight
                    );
                    resolved = lerp(resolved, vice_ssgi_finite(history.rgb), blend);
                    effective_samples = min(
                        18.0,
                        effective_samples + history.a * blend
                    );
                }
            }
        }
    }

    radiance_out[id.xy] = float4(
        vice_ssgi_finite(resolved),
        saturate(effective_samples / 18.0) * 18.0
    );
    half_depth_out[id.xy] = linear_depth;
}

[numthreads(8, 8, 1)]
void vice_screen_space_diffuse_gi_upsample_cs(uint3 id : SV_DispatchThreadID) {
    const uint width = (uint)target_size_jitter.x;
    const uint height = (uint)target_size_jitter.y;
    if (id.x >= width || id.y >= height) return;
    const uint scale = max((uint)trace_parameters.w, 1u);
    const uint trace_width = (width + scale - 1u) / scale;
    const uint trace_height = (height + scale - 1u) / scale;
    const float device_depth = camera_depth.Load(int3(id.xy, 0));
    if (device_depth >= 0.999999) {
        radiance_out[id.xy] = 0.0;
        return;
    }

    const float2 uv = (float2(id.xy) + 0.5) / float2(width, height);
    const float linear_depth = vice_ssgi_linear_depth(device_depth);
    float3 center_normal = float3(0.0, 0.0, 1.0);
    if (camera_position_near.x >= 0.5) {
        center_normal = vice_ssgi_world_normal(id.xy, uv, linear_depth);
    }
    const float2 trace_position =
        uv * float2(trace_width, trace_height) - 0.5;
    const int2 base = int2(floor(trace_position));
    const float2 fraction = frac(trace_position);
    float3 radiance_sum = 0.0;
    float radiance_weight_sum = 0.0;
    float confidence_sum = 0.0;
    float spatial_weight_sum = 0.0;

    [unroll] for (uint oy = 0u; oy < 2u; ++oy) {
        [unroll] for (uint ox = 0u; ox < 2u; ++ox) {
            const int2 candidate = clamp(
                base + int2(ox, oy),
                int2(0, 0),
                int2(trace_width - 1u, trace_height - 1u)
            );
            const float4 sample =
                radiance_history.Load(int3(candidate, 0));
            if (sample.a <= 0.01) continue;
            const float sample_depth =
                half_depth_in.Load(int3(candidate, 0));
            if (sample_depth <= 0.0) continue;

            const uint2 sample_pixel = min(
                uint2(candidate) * scale + scale / 2u,
                uint2(width - 1u, height - 1u)
            );
            const float2 sample_uv =
                (float2(sample_pixel) + 0.5) / float2(width, height);
            float normal_weight = 1.0;
            if (camera_position_near.x >= 0.5) {
                const float3 sample_normal = vice_ssgi_world_normal(
                    sample_pixel, sample_uv, sample_depth
                );
                normal_weight = pow(
                    saturate(dot(center_normal, sample_normal)),
                    12.0
                );
            }
            const float depth_tolerance = max(linear_depth * 0.025, 0.05);
            const float depth_weight = exp(
                -abs(sample_depth - linear_depth) / depth_tolerance
            );
            const float bilinear_x = ox == 0u
                ? 1.0 - fraction.x : fraction.x;
            const float bilinear_y = oy == 0u
                ? 1.0 - fraction.y : fraction.y;
            const float spatial_weight =
                bilinear_x * bilinear_y * depth_weight * normal_weight;
            const float confidence = saturate(sample.a / 18.0);
            const float radiance_weight = spatial_weight * confidence;
            radiance_sum += sample.rgb * radiance_weight;
            radiance_weight_sum += radiance_weight;
            confidence_sum += sample.a * spatial_weight;
            spatial_weight_sum += spatial_weight;
        }
    }

    const float confidence = spatial_weight_sum > 0.0001
        ? confidence_sum / spatial_weight_sum
        : 0.0;
    const float3 resolved = radiance_weight_sum > 0.0001
        ? radiance_sum / radiance_weight_sum
        : 0.0;
    radiance_out[id.xy] = float4(
        vice_ssgi_finite(resolved),
        saturate(vice_ssgi_finite(confidence.xxx).x / 18.0) * 18.0
    );
}

)VICE_SSGI_HLSL";

inline constexpr std::string_view screen_space_diffuse_gi_metal_source = R"VICE_SSGI_METAL(
#include <metal_stdlib>
using namespace metal;

struct SsgiFrame {
    float4 camera_position_near;
    float4 camera_forward_far;
    float4 camera_right_tan_half_fov;
    float4 camera_up_aspect;
    float4 target_size_jitter;
    float4 trace_parameters;
    float4 history_parameters;
};

static constant float VICE_SSGI_PI = 3.14159265358979323846f;

float3 vice_ssgi_finite(float3 value) {
    // NaN fails the comparison and infinity exceeds the clamp.
    return value.x == value.x && value.y == value.y && value.z == value.z
        ? clamp(value, 0.0f, 65504.0f)
        : 0.0f;
}

// Sky irradiance arriving from a missed direction, divided by PI so it is
// expressed as the same cosine-weighted average radiance the GPU PBR
// diffuse environment term uses (irradiance * intensity / PI).
float3 vice_ssgi_environment_radiance(
    float3 direction,
    constant SsgiFrame& frame,
    texture2d<float> environment_irradiance,
    sampler environment_sampler
) {
    const float3 d = normalize(direction);
    const float longitude = atan2(d.z, d.x) + frame.camera_position_near.z;
    const float latitude = acos(clamp(d.y, -1.0f, 1.0f));
    const float2 uv = float2(
        fract(longitude / (2.0f * VICE_SSGI_PI) + 0.5f),
        latitude / VICE_SSGI_PI
    );
    return vice_ssgi_finite(
        environment_irradiance.sample(environment_sampler, uv, level(0.0f)).rgb
    ) * max(frame.camera_position_near.y, 0.0f);
}

float vice_ssgi_linear_depth(float depth, constant SsgiFrame& frame) {
    const float near_plane = max(frame.camera_position_near.w, 0.0001f);
    const float far_plane = max(frame.camera_forward_far.w, near_plane + 0.0001f);
    return (near_plane * far_plane) /
        max(far_plane - depth * (far_plane - near_plane), 0.0001f);
}

float3 vice_ssgi_view_position(float2 uv, float depth, constant SsgiFrame& frame) {
    const float2 ndc =
        float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f) -
        frame.target_size_jitter.zw;
    return float3(
        ndc.x * frame.camera_up_aspect.w * frame.camera_right_tan_half_fov.w,
        ndc.y * frame.camera_right_tan_half_fov.w,
        -1.0f
    ) * depth;
}

float3 vice_ssgi_oct_decode(float2 encoded) {
    float2 f = encoded * 2.0f - 1.0f;
    float3 n = float3(f.x, f.y, 1.0f - abs(f.x) - abs(f.y));
    const float t = saturate(-n.z);
    n.x += n.x >= 0.0f ? -t : t;
    n.y += n.y >= 0.0f ? -t : t;
    return normalize(n);
}

float3 vice_ssgi_world_normal(
    uint2 pixel,
    float2 uv,
    float depth,
    constant SsgiFrame& frame,
    depth2d<float> camera_depth,
    texture2d<float> surface_guide
) {
    if (frame.camera_position_near.x >= 0.5f) {
        return vice_ssgi_oct_decode(surface_guide.read(pixel).xy);
    }
    const uint width = (uint)frame.target_size_jitter.x;
    const uint height = (uint)frame.target_size_jitter.y;
    const float2 texel = 1.0f / float2(width, height);
    const float3 center = vice_ssgi_view_position(uv, depth, frame);
    const float3 right = vice_ssgi_view_position(
        uv + float2(texel.x, 0.0f),
        vice_ssgi_linear_depth(
            camera_depth.read(uint2(min(pixel.x + 1u, width - 1u), pixel.y)), frame
        ), frame
    );
    const float3 up = vice_ssgi_view_position(
        uv + float2(0.0f, texel.y),
        vice_ssgi_linear_depth(
            camera_depth.read(uint2(pixel.x, min(pixel.y + 1u, height - 1u))), frame
        ), frame
    );
    float3 view_normal = normalize(cross(right - center, center - up));
    if (dot(view_normal, -center) < 0.0f) view_normal = -view_normal;
    return normalize(
        frame.camera_right_tan_half_fov.xyz * view_normal.x +
        frame.camera_up_aspect.xyz * view_normal.y -
        frame.camera_forward_far.xyz * view_normal.z
    );
}

float2 vice_ssgi_project_view(float3 view_position, constant SsgiFrame& frame) {
    const float inv_z = 1.0f / max(-view_position.z, 0.0001f);
    const float2 ndc = float2(
        view_position.x * inv_z /
            (frame.camera_up_aspect.w * frame.camera_right_tan_half_fov.w),
        view_position.y * inv_z / frame.camera_right_tan_half_fov.w
    );
    return float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) +
        frame.target_size_jitter.zw * float2(0.5f, -0.5f);
}

bool vice_ssgi_clip_segment(
    float2 p0,
    float2 p1,
    float width,
    float height,
    thread float& t0,
    thread float& t1
) {
    t0 = 0.0f;
    t1 = 1.0f;
    const float2 d = p1 - p0;
    const float4 p = float4(-d.x, d.x, -d.y, d.y);
    const float4 q = float4(p0.x, width - p0.x, p0.y, height - p0.y);
    for (uint i = 0u; i < 4u; ++i) {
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

float3 vice_ssgi_perspective_view(float3 origin, float3 end_view, float t) {
    const float d0 = max(-origin.z, 0.0001f);
    const float d1 = max(-end_view.z, 0.0001f);
    const float k = mix(1.0f / d0, 1.0f / d1, t);
    const float2 xy =
        mix(origin.xy / d0, end_view.xy / d1, t) / max(k, 1.0e-6f);
    return float3(xy, -1.0f / max(k, 1.0e-6f));
}

bool vice_ssgi_trace_hit(
    float3 origin,
    float3 ray_view,
    uint width,
    uint height,
    uint max_steps,
    float max_distance,
    constant SsgiFrame& frame,
    depth2d<float> camera_depth,
    thread float2& hit_uv,
    thread float& hit_linear,
    thread float& hit_distance
) {
    hit_uv = 0.0f;
    hit_linear = 0.0f;
    hit_distance = 0.0f;
    float3 end_view = origin + ray_view * max_distance;
    if (end_view.z > -frame.camera_position_near.w) {
        if (abs(ray_view.z) < 1.0e-5f) return false;
        end_view = origin +
            ray_view * ((-frame.camera_position_near.w - origin.z) / ray_view.z);
    }
    const float2 p0 = vice_ssgi_project_view(origin, frame) * float2(width, height);
    const float2 p1 = vice_ssgi_project_view(end_view, frame) * float2(width, height);
    float t0;
    float t1;
    if (!vice_ssgi_clip_segment(p0, p1, float(width), float(height), t0, t1)) {
        return false;
    }
    const float2 clipped = mix(p0, p1, t0);
    const float2 clipped_end = mix(p0, p1, t1);
    const float pixel_length = max(abs(clipped_end.x - clipped.x), abs(clipped_end.y - clipped.y));
    if (pixel_length < 1.0f) return false;
    const uint steps = min(max_steps, max(1u, (uint)ceil(pixel_length)));
    float previous_t = t0;
    const float3 first_view = vice_ssgi_perspective_view(origin, end_view, t0);
    const uint2 first_pixel = uint2(clamp(
        vice_ssgi_project_view(first_view, frame), float2(0.0f), float2(1.0f)
    ) * float2(width, height));
    float previous_delta = -first_view.z - vice_ssgi_linear_depth(
        camera_depth.read(first_pixel), frame
    );
    for (uint step = 1u; step <= steps; ++step) {
        const float t = mix(t0, t1, float(step) / float(steps));
        const float3 sample_view = vice_ssgi_perspective_view(origin, end_view, t);
        if (sample_view.z >= -frame.camera_position_near.w) return false;
        const float2 sample_uv = vice_ssgi_project_view(sample_view, frame);
        if (any(sample_uv < 0.0f) || any(sample_uv > 1.0f)) return false;
        const uint2 sample_pixel = uint2(sample_uv * float2(width, height));
        const float sample_device = camera_depth.read(sample_pixel);
        if (sample_device >= 0.999999f) {
            previous_t = t;
            previous_delta = -1.0f;
            continue;
        }
        const float sample_linear = vice_ssgi_linear_depth(sample_device, frame);
        const float delta = -sample_view.z - sample_linear;
        if (previous_delta < 0.0f && delta >= 0.0f) {
            float lo = previous_t;
            float hi = t;
            for (uint refine = 0u; refine < 8u; ++refine) {
                const float mid_t = 0.5f * (lo + hi);
                const float3 mid = vice_ssgi_perspective_view(origin, end_view, mid_t);
                const float2 mid_uv = vice_ssgi_project_view(mid, frame);
                const uint2 mid_pixel = uint2(clamp(
                    mid_uv, float2(0.0f), float2(1.0f)
                ) * float2(width, height));
                const float mid_linear =
                    vice_ssgi_linear_depth(camera_depth.read(mid_pixel), frame);
                if (-mid.z >= mid_linear) hi = mid_t;
                else lo = mid_t;
            }
            const float3 hit_view = vice_ssgi_perspective_view(origin, end_view, hi);
            hit_uv = vice_ssgi_project_view(hit_view, frame);
            const uint2 hit_pixel = uint2(clamp(
                hit_uv, float2(0.0f), float2(1.0f)
            ) * float2(width, height));
            hit_linear = vice_ssgi_linear_depth(camera_depth.read(hit_pixel), frame);
            const float behind = -hit_view.z - hit_linear;
            hit_distance = length(hit_view - origin);
            const float thickness = max(0.06f, hit_linear * 0.02f);
            return hit_linear < frame.camera_forward_far.w &&
                behind >= 0.0f && behind <= thickness;
        }
        previous_t = t;
        previous_delta = delta;
    }
    return false;
}

uint vice_ssgi_hash(uint value) {
    value ^= value >> 16u;
    value *= 0x7FEB352Du;
    value ^= value >> 15u;
    value *= 0x846CA68Bu;
    value ^= value >> 16u;
    return value;
}

float vice_ssgi_random(uint seed) {
    return float(vice_ssgi_hash(seed) & 0x00FFFFFFu) / 16777216.0f;
}

float3 vice_ssgi_cosine_direction(float3 normal, float u1, float u2) {
    const float radius = sqrt(saturate(u1));
    const float phi = 6.28318530718f * u2;
    const float local_x = radius * cos(phi);
    const float local_y = radius * sin(phi);
    const float local_z = sqrt(max(1.0f - u1, 0.0f));
    const float3 helper = abs(normal.z) < 0.999f
        ? float3(0.0f, 0.0f, 1.0f)
        : float3(0.0f, 1.0f, 0.0f);
    const float3 tangent = normalize(cross(helper, normal));
    const float3 bitangent = cross(normal, tangent);
    return normalize(tangent * local_x + bitangent * local_y + normal * local_z);
}

kernel void vice_screen_space_diffuse_gi_trace_cs(
    constant SsgiFrame& frame [[buffer(0)]],
    depth2d<float> camera_depth [[texture(0)]],
    texture2d<float> previous_scene_color [[texture(1)]],
    texture2d<float> surface_guide [[texture(2)]],
    texture2d<float> motion_vectors [[texture(3)]],
    depth2d<float> previous_depth [[texture(4)]],
    texture2d<float> radiance_history [[texture(5)]],
    texture2d<float, access::write> radiance_out [[texture(6)]],
    texture2d<float> environment_irradiance [[texture(7)]],
    texture2d<float, access::write> half_depth_out [[texture(8)]],
    sampler environment_sampler [[sampler(0)]],
    uint2 id [[thread_position_in_grid]]
) {
    const uint width = (uint)frame.target_size_jitter.x;
    const uint height = (uint)frame.target_size_jitter.y;
    const uint scale = max((uint)frame.trace_parameters.w, 1u);
    const uint trace_width = (width + scale - 1u) / scale;
    const uint trace_height = (height + scale - 1u) / scale;
    if (id.x >= trace_width || id.y >= trace_height) return;
    const uint2 pixel = min(
        id * scale + scale / 2u, uint2(width - 1u, height - 1u)
    );
    const float device_depth = camera_depth.read(pixel);
    if (device_depth >= 0.999999f) {
        radiance_out.write(float4(0.0f), id);
        half_depth_out.write(float4(0.0f), id);
        return;
    }

    const float2 uv = (float2(pixel) + 0.5f) / float2(width, height);
    const float linear_depth = vice_ssgi_linear_depth(device_depth, frame);
    if (frame.history_parameters.x < 0.5f) {
        radiance_out.write(float4(0.0f), id);
        half_depth_out.write(float4(linear_depth), id);
        return;
    }
    const float3 view_position = vice_ssgi_view_position(uv, linear_depth, frame);
    const float3 world_normal = vice_ssgi_world_normal(
        pixel, uv, linear_depth, frame, camera_depth, surface_guide
    );
    const uint ray_count = clamp((uint)frame.trace_parameters.x, 1u, 8u);
    const uint max_steps = max((uint)frame.trace_parameters.y, 8u);
    const float max_distance = max(frame.trace_parameters.z, 0.25f);
    const uint pixel_seed = pixel.x ^ (pixel.y * 0x9E3779B9u);
    float3 accumulated = 0.0f;

    for (uint ray_index = 0u; ray_index < ray_count; ++ray_index) {
        const uint seed = pixel_seed ^
            ((uint)frame.history_parameters.y * 0x85EBCA6Bu) ^
            (ray_index * 0xC2B2AE35u);
        const float u1 = vice_ssgi_random(seed);
        const float u2 = fract(
            vice_ssgi_random(seed ^ 0xA511E9B3u) +
            float(ray_index) * 0.61803398875f
        );
        const float3 world_direction =
            vice_ssgi_cosine_direction(world_normal, u1, u2);
        const float3 ray_view = float3(
            dot(world_direction, frame.camera_right_tan_half_fov.xyz),
            dot(world_direction, frame.camera_up_aspect.xyz),
            -dot(world_direction, frame.camera_forward_far.xyz)
        );
        const float3 origin = view_position +
            ray_view * max(0.025f, linear_depth * 0.0015f);
        float2 hit_uv;
        float hit_linear;
        float hit_distance;
        // Every ray contributes one sample. A ray that misses, leaves the
        // screen, or cannot read previous lit radiance contributes the sky
        // irradiance for its direction, so partial hits are not brighter
        // than the hemisphere average.
        float3 sample_radiance = vice_ssgi_environment_radiance(
            world_direction, frame, environment_irradiance, environment_sampler
        );
        if (vice_ssgi_trace_hit(
                origin, ray_view, width, height, max_steps, max_distance,
                frame, camera_depth, hit_uv, hit_linear, hit_distance
            )) {
            const uint2 hit_pixel = min(
                uint2(hit_uv * float2(width, height)), uint2(width - 1u, height - 1u)
            );
            const float2 hit_motion = motion_vectors.read(hit_pixel).xy;
            const float2 previous_hit_uv = hit_uv - hit_motion;
            if (all(previous_hit_uv >= 0.0f) && all(previous_hit_uv <= 1.0f)) {
                const uint2 previous_hit_pixel = min(
                    uint2(previous_hit_uv * float2(width, height)),
                    uint2(width - 1u, height - 1u)
                );
                const float previous_hit_device = previous_depth.read(previous_hit_pixel);
                const float previous_hit_linear =
                    vice_ssgi_linear_depth(previous_hit_device, frame);
                const float hit_depth_delta =
                    abs(previous_hit_linear - hit_linear) / max(hit_linear, 0.1f);
                if (previous_hit_device < 0.999999f &&
                    hit_depth_delta <= max(frame.history_parameters.w * 4.0f, 0.12f)) {
                    const float edge = saturate(min(
                        min(hit_uv.x, hit_uv.y),
                        min(1.0f - hit_uv.x, 1.0f - hit_uv.y)
                    ) * 12.0f);
                    const float distance_weight =
                        saturate(1.0f - hit_distance / max_distance);
                    const float weight = edge * distance_weight;
                    const float3 hit_radiance = min(
                        vice_ssgi_finite(
                            previous_scene_color.read(previous_hit_pixel).rgb
                        ),
                        float3(32.0f)
                    );
                    sample_radiance = mix(sample_radiance, hit_radiance, weight);
                }
            }
        }
        accumulated += sample_radiance;
    }

    float3 resolved = accumulated / float(ray_count);
    float effective_samples = 9.0f;

    if (frame.history_parameters.x >= 0.5f) {
        const float2 receiver_motion = motion_vectors.read(pixel).xy;
        const float2 previous_uv = uv - receiver_motion;
        if (all(previous_uv >= 0.0f) && all(previous_uv <= 1.0f)) {
            const uint2 previous_pixel = min(
                uint2(previous_uv * float2(width, height)),
                uint2(width - 1u, height - 1u)
            );
            const float previous_device = previous_depth.read(previous_pixel);
            if (previous_device < 0.999999f) {
                const float previous_linear =
                    vice_ssgi_linear_depth(previous_device, frame);
                const float relative_error =
                    abs(previous_linear - linear_depth) / max(linear_depth, 0.1f);
                const float motion_weight =
                    saturate(1.0f - length(receiver_motion) * 24.0f);
                if (relative_error <= frame.history_parameters.w && motion_weight > 0.0f) {
                    const uint2 history_pixel = min(
                        uint2(previous_uv * float2(trace_width, trace_height)),
                        uint2(trace_width - 1u, trace_height - 1u)
                    );
                    const float4 history = radiance_history.read(history_pixel);
                    const float blend = saturate(
                        frame.history_parameters.z * motion_weight
                    );
                    resolved = mix(resolved, vice_ssgi_finite(history.rgb), blend);
                    effective_samples = min(
                        18.0f, effective_samples + history.a * blend
                    );
                }
            }
        }
    }

    radiance_out.write(float4(
        vice_ssgi_finite(resolved),
        saturate(effective_samples / 18.0f) * 18.0f
    ), id);
    half_depth_out.write(float4(linear_depth), id);
}

kernel void vice_screen_space_diffuse_gi_upsample_cs(
    constant SsgiFrame& frame [[buffer(0)]],
    depth2d<float> camera_depth [[texture(0)]],
    texture2d<float> previous_scene_color [[texture(1)]],
    texture2d<float> surface_guide [[texture(2)]],
    texture2d<float> motion_vectors [[texture(3)]],
    depth2d<float> previous_depth [[texture(4)]],
    texture2d<float> radiance_history [[texture(5)]],
    texture2d<float, access::read> half_depth_in [[texture(9)]],
    texture2d<float, access::write> radiance_out [[texture(6)]],
    uint2 id [[thread_position_in_grid]]
) {
    const uint width = (uint)frame.target_size_jitter.x;
    const uint height = (uint)frame.target_size_jitter.y;
    if (id.x >= width || id.y >= height) return;
    const uint scale = max((uint)frame.trace_parameters.w, 1u);
    const uint trace_width = (width + scale - 1u) / scale;
    const uint trace_height = (height + scale - 1u) / scale;
    const float device_depth = camera_depth.read(id);
    if (device_depth >= 0.999999f) {
        radiance_out.write(float4(0.0f), id);
        return;
    }

    const float2 uv = (float2(id) + 0.5f) / float2(width, height);
    const float linear_depth = vice_ssgi_linear_depth(device_depth, frame);
    float3 center_normal = float3(0.0f, 0.0f, 1.0f);
    if (frame.camera_position_near.x >= 0.5f) {
        center_normal = vice_ssgi_world_normal(
            id, uv, linear_depth, frame, camera_depth, surface_guide
        );
    }
    const float2 trace_position =
        uv * float2(trace_width, trace_height) - 0.5f;
    const int2 base = int2(floor(trace_position));
    const float2 fraction = fract(trace_position);
    float3 radiance_sum = 0.0f;
    float radiance_weight_sum = 0.0f;
    float confidence_sum = 0.0f;
    float spatial_weight_sum = 0.0f;

    for (uint oy = 0u; oy < 2u; ++oy) {
        for (uint ox = 0u; ox < 2u; ++ox) {
            const int2 candidate = clamp(
                base + int2(ox, oy), int2(0), int2(trace_width - 1u, trace_height - 1u)
            );
            const float4 sample = radiance_history.read(uint2(candidate));
            if (sample.a <= 0.01f) continue;
            const float sample_depth = half_depth_in.read(uint2(candidate)).x;
            if (sample_depth <= 0.0f) continue;
            const uint2 sample_pixel = min(
                uint2(candidate) * scale + scale / 2u,
                uint2(width - 1u, height - 1u)
            );
            const float2 sample_uv =
                (float2(sample_pixel) + 0.5f) / float2(width, height);
            float normal_weight = 1.0f;
            if (frame.camera_position_near.x >= 0.5f) {
                const float3 sample_normal = vice_ssgi_world_normal(
                    sample_pixel, sample_uv, sample_depth, frame,
                    camera_depth, surface_guide
                );
                normal_weight = pow(
                    saturate(dot(center_normal, sample_normal)), 12.0f
                );
            }
            const float depth_tolerance = max(linear_depth * 0.025f, 0.05f);
            const float depth_weight = exp(
                -abs(sample_depth - linear_depth) / depth_tolerance
            );
            const float bilinear_x = ox == 0u ? 1.0f - fraction.x : fraction.x;
            const float bilinear_y = oy == 0u ? 1.0f - fraction.y : fraction.y;
            const float spatial_weight =
                bilinear_x * bilinear_y * depth_weight * normal_weight;
            const float confidence = saturate(sample.a / 18.0f);
            const float radiance_weight = spatial_weight * confidence;
            radiance_sum += sample.rgb * radiance_weight;
            radiance_weight_sum += radiance_weight;
            confidence_sum += sample.a * spatial_weight;
            spatial_weight_sum += spatial_weight;
        }
    }

    const float confidence = spatial_weight_sum > 0.0001f
        ? confidence_sum / spatial_weight_sum
        : 0.0f;
    const float3 resolved = radiance_weight_sum > 0.0001f
        ? radiance_sum / radiance_weight_sum
        : float3(0.0f);
    radiance_out.write(float4(
        vice_ssgi_finite(resolved),
        saturate(vice_ssgi_finite(float3(confidence)).x / 18.0f) * 18.0f
    ), id);
}
)VICE_SSGI_METAL";

} // namespace vice::runtime::detail
