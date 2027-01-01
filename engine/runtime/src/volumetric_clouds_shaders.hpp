#pragma once

#include <vice/render/rhi.hpp>

#include <array>
#include <cstdint>
#include <string_view>

namespace vice::runtime::detail {

inline constexpr std::uint32_t volumetric_cloud_group_size = 8U;

inline constexpr render::ShaderBindingKey volumetric_cloud_constants_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey volumetric_cloud_depth_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 0U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey volumetric_cloud_motion_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 1U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey volumetric_cloud_history_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 2U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey volumetric_cloud_history_depth_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 3U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey volumetric_cloud_radiance_output_binding{
    .register_class = render::ShaderRegisterClass::unordered_access,
    .binding = 5U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey volumetric_cloud_depth_output_binding{
    .register_class = render::ShaderRegisterClass::unordered_access,
    .binding = 6U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey volumetric_cloud_upsample_output_binding{
    .register_class = render::ShaderRegisterClass::unordered_access,
    .binding = 7U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey volumetric_cloud_mean_distance_input_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 4U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey volumetric_cloud_mean_distance_output_binding{
    .register_class = render::ShaderRegisterClass::unordered_access,
    .binding = 8U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey volumetric_cloud_atmosphere_transmittance_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 9U, .space = 0U, .array_element = 0U,
};
inline constexpr render::ShaderBindingKey volumetric_cloud_atmosphere_multiscatter_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 10U, .space = 0U, .array_element = 0U,
};

inline constexpr std::array volumetric_cloud_resources{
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
        .register_class = render::ShaderRegisterClass::unordered_access,
        .binding = 5U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::unordered_access,
        .binding = 6U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::unordered_access,
        .binding = 7U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 4U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::unordered_access,
        .binding = 8U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 9U, .space = 0U, .count = 1U, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 10U, .space = 0U, .count = 1U, .unbounded = false,
    },
};

inline constexpr std::array volumetric_cloud_trace_resources{
    volumetric_cloud_resources[0],
    volumetric_cloud_resources[1],
    volumetric_cloud_resources[2],
    volumetric_cloud_resources[3],
    volumetric_cloud_resources[4],
    volumetric_cloud_resources[5],
    volumetric_cloud_resources[6],
    volumetric_cloud_resources[9],
    volumetric_cloud_resources[10],
    volumetric_cloud_resources[11],
};

inline constexpr std::array volumetric_cloud_upsample_resources{
    volumetric_cloud_resources[0],
    volumetric_cloud_resources[1],
    volumetric_cloud_resources[3],
    volumetric_cloud_resources[4],
    volumetric_cloud_resources[8],
    volumetric_cloud_resources[7],
};

inline constexpr std::string_view volumetric_cloud_hlsl_source = R"VICE_CLOUD_HLSL(
static const float VICE_CLOUD_PI = 3.14159265358979323846;

cbuffer CloudFrame : register(b0, space0) {
    float4 camera_position_near;
    float4 camera_forward_far;
    float4 camera_right_tan_half_fov;
    float4 camera_up_aspect;
    float4 target_size_jitter;
    float4 trace_parameters;
    float4 history_parameters;
    float4 sun_direction_intensity;
    float4 sun_color_turbidity;
    float4 weather_layer_parameters[5];
    float4 weather_layer_shape[5];
    float4 weather_layer_origin[5];
    float4 weather_environment_parameters;
    float4 previous_camera_offset;
    float4 previous_camera_forward;
    float4 previous_camera_right_tan_half_fov;
    float4 previous_camera_up_aspect;
    float4 cloud_planet_parameters;
    float4 planet_center_from_camera;
    float4 atmosphere_parameters;
    float4 moon_color_ambient;
};

Texture2D<float> camera_depth : register(t0, space0);
Texture2D<float4> motion_vectors : register(t1, space0);
Texture2D<float4> radiance_history : register(t2, space0);
Texture2D<float> cloud_depth_history : register(t3, space0);
Texture2D<float> cloud_mean_distance : register(t4, space0);
RWTexture2D<float4> radiance_out : register(u5, space0);
RWTexture2D<float> cloud_depth_out : register(u6, space0);
RWTexture2D<float4> upsampled_clouds_out : register(u7, space0);
RWTexture2D<float> cloud_mean_distance_out : register(u8, space0);
Texture2D<float4> atmosphere_transmittance : register(t9, space0);
Texture2D<float4> atmosphere_multiscatter : register(t10, space0);

float vice_cloud_hash3(float3 p) {
    p = p - floor(p / 32.0) * 32.0;
    float3 q = frac(p * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return frac((q.x + q.y) * q.z);
}

float vice_cloud_noise3(float3 p) {
    const float3 cell = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    const float c000 = vice_cloud_hash3(cell + float3(0.0, 0.0, 0.0));
    const float c100 = vice_cloud_hash3(cell + float3(1.0, 0.0, 0.0));
    const float c010 = vice_cloud_hash3(cell + float3(0.0, 1.0, 0.0));
    const float c110 = vice_cloud_hash3(cell + float3(1.0, 1.0, 0.0));
    const float c001 = vice_cloud_hash3(cell + float3(0.0, 0.0, 1.0));
    const float c101 = vice_cloud_hash3(cell + float3(1.0, 0.0, 1.0));
    const float c011 = vice_cloud_hash3(cell + float3(0.0, 1.0, 1.0));
    const float c111 = vice_cloud_hash3(cell + float3(1.0, 1.0, 1.0));
    const float z0 = lerp(lerp(c000, c100, f.x), lerp(c010, c110, f.x), f.y);
    const float z1 = lerp(lerp(c001, c101, f.x), lerp(c011, c111, f.x), f.y);
    return lerp(z0, z1, f.z);
}

float vice_cloud_vertical_profile(float height, uint type) {
    const float bottom = smoothstep(0.015, 0.22, height);
    const float top = 1.0 - smoothstep(0.76, 1.0, height);
    if (type == 0u) return bottom * top * 0.88 + 0.12 * top;
    if (type == 1u) return bottom * top;
    if (type == 2u) return smoothstep(0.04, 0.30, height) *
        (1.0 - smoothstep(0.76, 1.0, height));
    if (type == 3u) return smoothstep(0.01, 0.18, height) *
        (1.0 - smoothstep(0.86, 1.0, height));
    return smoothstep(0.0, 0.32, height) *
        (1.0 - smoothstep(0.88, 1.0, height));
}

// Cloud altitude model. With a planet body, altitude is the radial distance
// from the planet centre (passed camera-relative) minus the planet radius, so
// cloud shells follow the planet and local up is the radial direction. Without
// a planet the flat-world fallback treats global +Y as up, with a curvature
// correction.
float vice_cloud_altitude_at(float3 camera_relative_position) {
    const float radius = max(cloud_planet_parameters.x, 100000.0);
    if (cloud_planet_parameters.y > 0.5) {
        return length(camera_relative_position - planet_center_from_camera.xyz) - radius;
    }
    const float curvature_height = dot(
        camera_relative_position.xz, camera_relative_position.xz
    ) / (2.0 * radius);
    return camera_position_near.y + camera_relative_position.y + curvature_height;
}

float vice_cloud_camera_altitude() {
    return vice_cloud_altitude_at(float3(0.0, 0.0, 0.0));
}

// Distances along the view ray (origin at the camera) where the cloud altitude
// equals `altitude`. Writes sorted roots and returns how many are real (0..2).
int vice_cloud_shell_roots(
    float altitude, float3 ray_direction, out float first, out float second
) {
    const float radius = max(cloud_planet_parameters.x, 100000.0);
    first = -1.0;
    second = -1.0;
    if (cloud_planet_parameters.y > 0.5) {
        // |t * d - centre|^2 = (radius + altitude)^2
        const float3 centre = planet_center_from_camera.xyz;
        const float shell_radius = radius + altitude;
        const float b = dot(ray_direction, centre);
        const float c = dot(centre, centre) - shell_radius * shell_radius;
        const float discriminant = b * b - c;
        if (discriminant < 0.0) return 0;
        const float root = sqrt(discriminant);
        first = b - root;
        second = b + root;
        return 2;
    }
    const float curvature = (1.0 - ray_direction.y * ray_direction.y) / (2.0 * radius);
    const float offset = camera_position_near.y - altitude;
    if (curvature < 1.0e-9) {
        if (abs(ray_direction.y) < 1.0e-6) return 0;
        first = -offset / ray_direction.y;
        return 1;
    }
    const float discriminant = ray_direction.y * ray_direction.y - 4.0 * curvature * offset;
    if (discriminant < 0.0) return 0;
    const float root = sqrt(discriminant);
    const float r0 = (-ray_direction.y - root) / (2.0 * curvature);
    const float r1 = (-ray_direction.y + root) / (2.0 * curvature);
    first = min(r0, r1);
    second = max(r0, r1);
    return 2;
}

// Ray interval inside one cloud layer, for rays looking up or down. The layer
// lies between the base and top shells; the planet interior (below the base)
// is excluded by taking the nearest boundary ahead of the camera.
bool vice_cloud_layer_interval(
    float base_altitude,
    float top_altitude,
    float camera_altitude,
    float3 ray_direction,
    out float start,
    out float end
) {
    float b0, b1, t0, t1;
    const int base_count = vice_cloud_shell_roots(base_altitude, ray_direction, b0, b1);
    const int top_count = vice_cloud_shell_roots(top_altitude, ray_direction, t0, t1);
    start = 0.0;
    end = -1.0;
    if (camera_altitude > top_altitude) {
        // Above the layer: enter at the first top crossing ahead.
        float entry = -1.0;
        if (top_count > 0 && t0 >= 0.0) entry = t0;
        else if (top_count > 1 && t1 >= 0.0) entry = t1;
        if (entry < 0.0) return false;
        start = entry;
    } else if (camera_altitude < base_altitude) {
        // Below the layer: enter at the first base crossing ahead.
        float entry = -1.0;
        if (base_count > 0 && b0 >= 0.0) entry = b0;
        else if (base_count > 1 && b1 >= 0.0) entry = b1;
        if (entry < 0.0) return false;
        start = entry;
    }
    // Exit at the nearest boundary crossing beyond the entry.
    float exit_distance = 1.0e30;
    if (base_count > 0 && b0 > start + 0.01) exit_distance = min(exit_distance, b0);
    if (base_count > 1 && b1 > start + 0.01) exit_distance = min(exit_distance, b1);
    if (top_count > 0 && t0 > start + 0.01) exit_distance = min(exit_distance, t0);
    if (top_count > 1 && t1 > start + 0.01) exit_distance = min(exit_distance, t1);
    if (exit_distance > 1.0e29) {
        // Flat fallback looking straight up or down from inside the layer.
        if (cloud_planet_parameters.y < 0.5 && abs(ray_direction.y) > 1.0e-6) {
            const float target = ray_direction.y > 0.0 ? top_altitude : base_altitude;
            exit_distance = (target - camera_altitude) / ray_direction.y;
        } else {
            return false;
        }
    }
    float ground_hit = -1.0;
    const float planet_radius = max(cloud_planet_parameters.x, 100000.0);
    if (cloud_planet_parameters.y > 0.5) {
        const float3 centre = planet_center_from_camera.xyz;
        const float b = dot(ray_direction, centre);
        const float c = dot(centre, centre) - planet_radius * planet_radius;
        if (b > 0.0) {
            if (c <= 0.0) {
                ground_hit = 0.0;
            } else {
                const float discriminant = b * b - c;
                if (discriminant >= 0.0) ground_hit = max(b - sqrt(discriminant), 0.0);
            }
        }
    } else if (camera_altitude <= 0.0) {
        if (ray_direction.y < 0.0) ground_hit = 0.0;
    } else {
        float g0, g1;
        const int ground_count = vice_cloud_shell_roots(0.0, ray_direction, g0, g1);
        if (ground_count > 0 && g0 >= 0.0) ground_hit = g0;
        else if (ground_count > 1 && g1 >= 0.0) ground_hit = g1;
    }
    if (ground_hit >= 0.0) {
        if (start >= ground_hit) return false;
        exit_distance = min(exit_distance, ground_hit);
    }
    end = exit_distance;
    return end > start;
}


float vice_cloud_density_at(float3 camera_relative_position) {
    float total_density = 0.0;
    const float world_height = vice_cloud_altitude_at(camera_relative_position);
    [unroll] for (uint layer = 0u; layer < 5u; ++layer) {
        const float4 parameters = weather_layer_parameters[layer];
        const float4 shape = weather_layer_shape[layer];
        const float coverage = saturate(parameters.x);
        const float layer_density = saturate(parameters.y);
        if (coverage <= 0.0001 || layer_density <= 0.0001 ||
            world_height < parameters.z || world_height > parameters.w) continue;
        const float feature = max(shape.x, 50.0);
        const float normalized_height = saturate(
            (world_height - parameters.z) / max(parameters.w - parameters.z, 1.0)
        );
        const float3 p = (camera_relative_position + weather_layer_origin[layer].xyz) / feature;
        float coverage_mask = 1.0;
        if (coverage < 0.999) {
            const float base_shape = vice_cloud_noise3(p * 0.72 + float3(7.1, 19.3, 2.7));
            const float erosion = vice_cloud_noise3(p * 4.2 + float3(11.3, 47.1, 29.7));
            const float shape_value = saturate(base_shape * 0.78 - erosion * 0.22);
            const float threshold = 1.0 - pow(coverage, 1.6);
            coverage_mask = smoothstep(threshold - 0.16, threshold + 0.14, shape_value);
        }
        const uint type = (uint)clamp(shape.y, 0.0, 4.0);
        const float profile = vice_cloud_vertical_profile(normalized_height, type);
        total_density += coverage_mask * profile * layer_density;
    }
    return min(total_density, 2.0);
}

float3 vice_cloud_atmosphere_lut_sample(
    Texture2D<float4> lut, float altitude_m, float zenith_mu
) {
    uint width, height;
    lut.GetDimensions(width, height);
    const float2 p = float2(saturate(zenith_mu * 0.5 + 0.5),
        saturate(altitude_m / 80000.0)) * float2(max(width, 1u) - 1u, max(height, 1u) - 1u);
    const int2 a = int2(floor(p));
    const int2 b = min(a + 1, int2(max((int)width - 1, 0), max((int)height - 1, 0)));
    const float2 f = frac(p);
    const float3 c00 = lut.Load(int3(a, 0)).rgb;
    const float3 c10 = lut.Load(int3(b.x, a.y, 0)).rgb;
    const float3 c01 = lut.Load(int3(a.x, b.y, 0)).rgb;
    const float3 c11 = lut.Load(int3(b, 0)).rgb;
    return lerp(lerp(c00, c10, f.x), lerp(c01, c11, f.x), f.y);
}

float vice_cloud_henyey_greenstein(float cosine_angle, float anisotropy) {
    const float g2 = anisotropy * anisotropy;
    const float denominator = max(1.0 + g2 - 2.0 * anisotropy * cosine_angle, 0.001);
    return (1.0 - g2) / (4.0 * VICE_CLOUD_PI * pow(denominator, 1.5));
}

float vice_cloud_light_transmittance(float3 position, float3 sun_direction, uint light_steps) {
    const float3 local_up = cloud_planet_parameters.y > 0.5
        ? normalize(position - planet_center_from_camera.xyz) : float3(0.0, 1.0, 0.0);
    const float solar_elevation = dot(sun_direction, local_up);
    if (solar_elevation <= 0.025) return 0.35;
    const float light_distance = 13500.0 / max(solar_elevation, 0.18);
    const float step_length = light_distance / max((float)light_steps, 1.0);
    float optical_depth = 0.0;
    [loop] for (uint sample_index = 0u; sample_index < light_steps; ++sample_index) {
        const float distance = (sample_index + 0.5) * step_length;
        const float density = vice_cloud_density_at(position + sun_direction * distance);
        optical_depth += density * step_length * 0.00042;
        if (optical_depth > 8.0) break;
    }
    return exp(-optical_depth);
}

float3 vice_cloud_view_ray(float2 uv) {
    const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    return normalize(
        camera_forward_far.xyz +
        camera_right_tan_half_fov.xyz * (ndc.x * camera_up_aspect.w * camera_right_tan_half_fov.w) +
        camera_up_aspect.xyz * (ndc.y * camera_right_tan_half_fov.w)
    );
}

float3 vice_cloud_scatter(
    float3 ray_direction,
    float ray_start,
    float ray_end,
    out float opacity,
    out float mean_distance
) {
    opacity = 0.0;
    mean_distance = (ray_start + ray_end) * 0.5;
    if (ray_end <= ray_start) return 0.0;

    const uint view_steps = clamp((uint)trace_parameters.x, 8u, 96u);
    const uint light_steps = clamp((uint)trace_parameters.y, 1u, 10u);
    const float step_length = (ray_end - ray_start) / (float)view_steps;
    const float3 sun_direction = normalize(sun_direction_intensity.xyz);
    const float3 sun_color = max(sun_color_turbidity.rgb, 0.0);
    const float sun_intensity = max(sun_direction_intensity.w, 0.0);
    // Phase angle: ray_direction points from the camera toward the sample, and
    // sun_direction points toward the sun, so looking at the sun gives +1.
    // The scattering angle cosine is therefore dot(ray_direction, sun_direction);
    // the previous negated ray made forward scattering and the silver lining
    // peak on the anti-solar side.
    const float cosine_angle = dot(ray_direction, sun_direction);
    const float dual_phase =
        0.78 * vice_cloud_henyey_greenstein(cosine_angle, 0.72) +
        0.22 * vice_cloud_henyey_greenstein(cosine_angle, -0.24);
    const float silver_lining = pow(saturate(cosine_angle), 24.0) * 0.16;
    const float haze = saturate(weather_environment_parameters.y +
        weather_environment_parameters.x / 160.0);
    const float3 mid_position = ray_direction * ((ray_start + ray_end) * 0.5);
    const float3 cloud_up = cloud_planet_parameters.y > 0.5
        ? normalize(mid_position - planet_center_from_camera.xyz)
        : float3(0.0, 1.0, 0.0);
    const float solar_horizon_visibility = smoothstep(-0.10, 0.06, dot(sun_direction, cloud_up));
    const float sun_scale = saturate(sun_intensity / 4.2);
    const float daylight_factor = solar_horizon_visibility * sun_scale;
    const float direct_sun_intensity = sun_intensity * solar_horizon_visibility;
    const float3 moon_direction = normalize(atmosphere_parameters.yzw);
    const float3 moon_color = max(moon_color_ambient.rgb, 0.0);
    const float moon_ambient_intensity = max(moon_color_ambient.w, 0.0);
    const float moon_direct_intensity = max(cloud_planet_parameters.z, 0.0);
    const float moon_horizon_visibility = smoothstep(-0.04, 0.12, dot(moon_direction, cloud_up));
    const float moon_cosine_angle = dot(ray_direction, moon_direction);
    const float moon_phase_cosine = saturate(moon_cosine_angle);
    const float moon_dual_phase =
        0.78 * vice_cloud_henyey_greenstein(moon_cosine_angle, 0.72) +
        0.22 * vice_cloud_henyey_greenstein(moon_cosine_angle, -0.24);
    const float moon_silver_lining = pow(moon_phase_cosine, 24.0) * 0.16;
    const float moon_incident_intensity = cloud_planet_parameters.w > 0.0
        ? cloud_planet_parameters.w : moon_direct_intensity;
    const float moon_light_intensity = max(moon_incident_intensity, moon_direct_intensity) * moon_horizon_visibility;
    // Dominant celestial light for the direct light march. The sun wins while
    // it is above the horizon; otherwise the moon marches with the same
    // dual-lobe phase, silver lining and powder.
    const bool sun_is_direct = direct_sun_intensity > 0.001;
    const bool moon_is_direct = !sun_is_direct && moon_light_intensity > 1.0e-5;
    const float3 night_cloud_ambient = moon_color * (
        moon_ambient_intensity +
        moon_direct_intensity * moon_horizon_visibility * (0.16 + 0.24 * pow(moon_phase_cosine, 4.0))
    ) * (1.0 - daylight_factor);
    const float3 ambient_sky = lerp(
        float3(0.31, 0.39, 0.51), float3(0.43, 0.47, 0.51), haze
    ) * weather_environment_parameters.z * daylight_factor + night_cloud_ambient;
    float3 accumulated = 0.0;
    float transmittance = 1.0;
    float distance_weight = 0.0;
    float weighted_distance = 0.0;
    const float jitter = frac(trace_parameters.w * 0.61803398875);

    [loop] for (uint step_index = 0u; step_index < view_steps; ++step_index) {
        const float distance = ray_start + (step_index + jitter) * step_length;
        const float3 sample_position = ray_direction * distance;
        const float density = vice_cloud_density_at(sample_position);
        if (density <= 0.001) continue;
        const float beer = exp(-density * step_length * 0.00058);
        float3 direct = 0.0;
        if (sun_is_direct || moon_is_direct) {
            const float3 light_direction = sun_is_direct ? sun_direction : moon_direction;
            const float light_transmittance = vice_cloud_light_transmittance(
                sample_position, light_direction, light_steps
            );
            const float powder = 1.0 - exp(-density * step_length * 0.00115);
            const float3 light_radiance = sun_is_direct
                ? sun_color * direct_sun_intensity
                : moon_color * moon_light_intensity;
            const float phase_term = sun_is_direct
                ? dual_phase * 3.0 + silver_lining * 4.0
                : moon_dual_phase * 3.0 + moon_silver_lining * 4.0;
            direct = light_radiance * light_transmittance * phase_term * (0.16 + powder * 2.2);
        }
        const float3 source = ambient_sky * 0.68 + direct;
        const float sample_opacity = 1.0 - beer;
        const float3 aerial_tint = lerp(
            float3(0.91, 0.94, 0.98), float3(0.56, 0.62, 0.69), haze
        );
        accumulated += transmittance * sample_opacity * source * aerial_tint;
        distance_weight += transmittance * sample_opacity * distance;
        weighted_distance += transmittance * sample_opacity;
        transmittance *= beer;
        if (transmittance < 0.012) break;
    }

    opacity = saturate(1.0 - transmittance);
    if (moon_is_direct) {
        // Lunar corona / aureole: diffraction and forward scattering by thin
        // high cloud (cirrus, altostratus) in front of the moon. Low, thick
        // cloud along the view ray hides it through the remaining transmittance.
        float high_thin_cloud = 0.0;
        [unroll] for (uint high_layer = 0u; high_layer < 5u; ++high_layer) {
            const float4 high_parameters = weather_layer_parameters[high_layer];
            const uint high_type = (uint)clamp(weather_layer_shape[high_layer].y, 0.0, 4.0);
            if (high_type == 4u || high_parameters.z >= 4000.0) {
                high_thin_cloud += saturate(high_parameters.x) * saturate(high_parameters.y);
            }
        }
        high_thin_cloud = saturate(high_thin_cloud * 6.0);
        const float moon_separation = acos(clamp(dot(ray_direction, moon_direction), -1.0, 1.0));
        const float aureole = exp(-moon_separation * moon_separation / (2.0 * 0.045 * 0.045));
        const float corona_ring = exp(-pow((moon_separation - 0.045) / 0.018, 2.0));
        const float lunar_corona = (aureole * 0.9 + corona_ring * 0.25) * high_thin_cloud *
            moon_light_intensity * (1.0 - daylight_factor) * transmittance;
        accumulated += moon_color * lunar_corona;
    }
    if (weighted_distance > 0.0001) mean_distance = distance_weight / weighted_distance;
    if (cloud_planet_parameters.y > 0.5) {
        const float camera_altitude = max(vice_cloud_camera_altitude(), 0.0);
        const float3 cloud_position = ray_direction * mean_distance;
        const float point_altitude = max(vice_cloud_altitude_at(cloud_position), 0.0);
        const float3 local_up = normalize(cloud_position - planet_center_from_camera.xyz);
        const float3 camera_up = normalize(-planet_center_from_camera.xyz);
        const float turbidity = clamp((1.0 + 7.0 * saturate(sun_color_turbidity.w)) / 2.0, 0.25, 8.0);
        if (atmosphere_parameters.x > 0.5) {
            const float3 ray = ray_direction;
            const float3 from_camera = vice_cloud_atmosphere_lut_sample(atmosphere_transmittance,
                camera_altitude, dot(ray, camera_up));
            const float3 to_point = vice_cloud_atmosphere_lut_sample(atmosphere_transmittance,
                point_altitude, dot(ray, local_up));
            const float3 air_transmittance = saturate(from_camera / max(to_point, 0.0001));
            const float mean_altitude = max(0.5 * (camera_altitude + point_altitude), 0.0);
            const float rayleigh_density = exp(-mean_altitude / 8500.0);
            const float mie_density = exp(-mean_altitude / 1200.0) * turbidity;
            const float ozone_delta = (mean_altitude - 25000.0) / 15000.0;
            const float ozone_density = exp(-0.5 * ozone_delta * ozone_delta);
            const float3 beta_rayleigh = float3(5.8e-6, 1.35e-5, 3.31e-5) * rayleigh_density;
            const float3 beta_mie = float3(2.1e-5, 2.1e-5, 2.1e-5) * mie_density;
            const float3 beta_ozone = float3(0.72, 1.0, 0.18) * (6.5e-7 * ozone_density);
            const float3 extinction = beta_rayleigh + beta_mie + beta_ozone;
            const float mu = clamp(dot(ray, sun_direction), -1.0, 1.0);
            const float rayleigh_phase = (3.0 / (16.0 * VICE_CLOUD_PI)) * (1.0 + mu * mu);
            const float mie_g = 0.76;
            const float mie_denominator = max(1.0 + mie_g * mie_g - 2.0 * mie_g * mu, 0.0001);
            const float mie_phase = ((1.0 - mie_g * mie_g) / (4.0 * VICE_CLOUD_PI)) /
                pow(mie_denominator, 1.5);
            const float3 single_scattering = (beta_rayleigh * rayleigh_phase +
                beta_mie * mie_phase) / max(extinction, float3(1.0e-8, 1.0e-8, 1.0e-8));
            const float solar_visibility = smoothstep(-0.06, 0.025, dot(sun_direction, local_up));
            const float3 multiple = vice_cloud_atmosphere_lut_sample(atmosphere_multiscatter,
                camera_altitude, dot(sun_direction, camera_up));
            const float3 in_scattering =
                single_scattering * sun_color * sun_intensity *
                    (1.0 - air_transmittance) * solar_visibility +
                multiple * sun_color * (1.0 - air_transmittance) * sun_intensity * solar_visibility;
            const float3 lunar_in_scattering =
                moon_color * moon_ambient_intensity * (1.0 - air_transmittance) * (1.0 - daylight_factor);
            accumulated = accumulated * air_transmittance + (in_scattering + lunar_in_scattering) * opacity;
        } else {
            const float mean_altitude = 0.5 * (camera_altitude + point_altitude);
            const float rayleigh_density = exp(-mean_altitude / 8500.0);
            const float mie_density = exp(-mean_altitude / 1200.0) * turbidity;
            const float ozone_delta = (mean_altitude - 25000.0) / 15000.0;
            const float ozone_density = exp(-0.5 * ozone_delta * ozone_delta);
            const float3 beta_rayleigh = float3(5.8e-6, 1.35e-5, 3.31e-5) * rayleigh_density;
            const float3 beta_mie = float3(2.1e-5, 2.1e-5, 2.1e-5) * mie_density;
            const float3 beta_ozone = float3(0.72, 1.0, 0.18) * (6.5e-7 * ozone_density);
            const float3 extinction = beta_rayleigh + beta_mie + beta_ozone;
            const float3 air_transmittance = exp(-min(extinction * mean_distance, 80.0));
            const float solar_visibility = smoothstep(-0.06, 0.025, dot(sun_direction, local_up));
            const float mu = clamp(dot(ray_direction, sun_direction), -1.0, 1.0);
            const float rayleigh_phase = (3.0 / (16.0 * VICE_CLOUD_PI)) * (1.0 + mu * mu);
            const float mie_g = 0.76;
            const float mie_denominator = max(1.0 + mie_g * mie_g - 2.0 * mie_g * mu, 0.0001);
            const float mie_phase = ((1.0 - mie_g * mie_g) / (4.0 * VICE_CLOUD_PI)) /
                pow(mie_denominator, 1.5);
            const float3 scattering = beta_rayleigh * rayleigh_phase + beta_mie * mie_phase;
            const float3 air_source = sun_color * sun_intensity * scattering /
                max(extinction, float3(1.0e-8, 1.0e-8, 1.0e-8));
            const float3 air_in_scattering = air_source * (1.0 - air_transmittance) *
                solar_visibility * opacity;
            const float3 lunar_in_scattering =
                moon_color * moon_ambient_intensity * (1.0 - air_transmittance) *
                (1.0 - daylight_factor) * opacity;
            accumulated = accumulated * air_transmittance + air_in_scattering + lunar_in_scattering;
        }
    } else {
        const float aerial = exp(-haze * max(ray_end, 0.0) * 0.0000012);
        accumulated *= aerial;
        const float3 aerial_tint_night = lerp(moon_color * moon_ambient_intensity, float3(0.30, 0.37, 0.45), daylight_factor);
        accumulated += aerial_tint_night * haze * (1.0 - aerial) * opacity;
    }
    return max(accumulated, 0.0);
}

[numthreads(8, 8, 1)]
void vice_volumetric_cloud_trace_cs(uint3 id : SV_DispatchThreadID) {
    const uint width = (uint)target_size_jitter.x;
    const uint height = (uint)target_size_jitter.y;
    const uint scale = max((uint)trace_parameters.z, 1u);
    const uint trace_width = (width + scale - 1u) / scale;
    const uint trace_height = (height + scale - 1u) / scale;
    if (id.x >= trace_width || id.y >= trace_height) return;

    const uint2 pixel = min(id.xy * scale + scale / 2u, uint2(width - 1u, height - 1u));
    const float device_depth = camera_depth.Load(int3(pixel, 0));
    float2 uv = (float2(pixel) + 0.5) / float2(width, height);
    uv += target_size_jitter.zw;
    const float3 ray_direction = vice_cloud_view_ray(uv);
    float ray_start = 1.0e30;
    float ray_end = 0.0;
    const float camera_altitude = vice_cloud_camera_altitude();
    {
        [unroll] for (uint layer = 0u; layer < 5u; ++layer) {
            const float4 parameters = weather_layer_parameters[layer];
            if (parameters.x <= 0.0001 || parameters.y <= 0.0001) continue;
            float start = 0.0;
            float end = 0.0;
            if (!vice_cloud_layer_interval(
                parameters.z, parameters.w, camera_altitude, ray_direction, start, end
            )) continue;
            const float safe_start = max(start, 0.0);
            const float safe_end = min(end, 250000.0);
            if (safe_end > safe_start && safe_end > 0.0) {
                ray_start = min(ray_start, safe_start);
                ray_end = max(ray_end, safe_end);
            }
        }
        // March the complete atmospheric segment. Opaque depth is applied
        // later in the full-resolution composite so cloud layers behind and
        // between the camera and terrain are not prematurely clipped.
    }

    float opacity = 0.0;
    float mean_distance = (ray_start + ray_end) * 0.5;
    float3 radiance = 0.0;
    if (ray_start < 1.0e29 && ray_end > ray_start) {
        radiance = vice_cloud_scatter(
            ray_direction, ray_start, ray_end, opacity, mean_distance
        );
    }

    if (history_parameters.x > 0.5 && opacity > 0.001) {
        const float2 current_jitter = target_size_jitter.zw;
        const float2 previous_jitter = history_parameters.zw;
        const float2 motion = motion_vectors.Load(int3(pixel, 0)).xy;
        float2 previous_uv;
        if (device_depth < 0.999999 && dot(motion, motion) > 1.0e-10) {
            previous_uv = uv - motion + previous_jitter - current_jitter;
        } else {
            const float3 point_current = ray_direction * mean_distance;
            const float3 point_previous = point_current - previous_camera_offset.xyz;
            const float previous_view_depth = dot(point_previous, previous_camera_forward.xyz);
            const float previous_tangent = max(previous_camera_right_tan_half_fov.w, 0.0001);
            const float previous_aspect = max(previous_camera_up_aspect.w, 0.0001);
            const float ndc_x = dot(point_previous, previous_camera_right_tan_half_fov.xyz) /
                max(previous_view_depth * previous_tangent * previous_aspect, 0.0001);
            const float ndc_y = dot(point_previous, previous_camera_up_aspect.xyz) /
                max(previous_view_depth * previous_tangent, 0.0001);
            previous_uv = float2(0.5 + 0.5 * ndc_x, 0.5 - 0.5 * ndc_y) + previous_jitter;
        }
        if (all(previous_uv >= 0.0) && all(previous_uv < 1.0)) {
            const uint2 previous_pixel = min(
                uint2(previous_uv * float2(trace_width, trace_height)),
                uint2(trace_width - 1u, trace_height - 1u)
            );
            const float old_depth = cloud_depth_history.Load(int3(previous_pixel, 0));
            const bool depth_match = abs(old_depth - device_depth) <= 0.025 ||
                (old_depth > 0.999 && device_depth > 0.999);
            if (depth_match) {
                const float4 previous = radiance_history.Load(int3(previous_pixel, 0));
                const float history_weight = saturate(history_parameters.y) *
                    (1.0 - saturate(abs(previous.a - opacity) * 2.0));
                radiance = lerp(radiance, previous.rgb, history_weight);
                opacity = lerp(opacity, previous.a, history_weight);
            }
        }
    }

    radiance_out[id.xy] = float4(radiance, opacity);
    cloud_depth_out[id.xy] = device_depth;
    cloud_mean_distance_out[id.xy] = opacity > 0.001 ? mean_distance : 1.0e30;
}

[numthreads(8, 8, 1)]
void vice_volumetric_cloud_upsample_cs(uint3 id : SV_DispatchThreadID) {
    const uint width = (uint)target_size_jitter.x;
    const uint height = (uint)target_size_jitter.y;
    const uint scale = max((uint)trace_parameters.z, 1u);
    const uint trace_width = (width + scale - 1u) / scale;
    const uint trace_height = (height + scale - 1u) / scale;
    if (id.x >= width || id.y >= height) return;

    const float current_depth = camera_depth.Load(int3(id.xy, 0));
    const float2 trace_position = (float2(id.xy) + 0.5) / (float)scale - 0.5;
    const int2 base = int2(floor(trace_position));
    const float2 fraction = frac(trace_position);
    float4 accumulated = 0.0;
    float total_weight = 0.0;
    float best_depth_delta = 1.0e30;
    float4 best = 0.0;
    [unroll] for (int y = 0; y < 2; ++y) {
        [unroll] for (int x = 0; x < 2; ++x) {
            const int2 coordinate = clamp(
                base + int2(x, y), int2(0, 0),
                int2((int)trace_width - 1, (int)trace_height - 1)
            );
            const float sample_depth = cloud_depth_history.Load(int3(coordinate, 0));
            const float depth_delta = abs(sample_depth - current_depth);
            const float bilinear = (x == 0 ? 1.0 - fraction.x : fraction.x) *
                (y == 0 ? 1.0 - fraction.y : fraction.y);
            const float depth_weight = depth_delta < 0.025 ||
                (sample_depth > 0.999 && current_depth > 0.999)
                ? exp(-depth_delta * 80.0) : 0.0001;
            const float weight = bilinear * depth_weight;
            const float4 sample_value = radiance_history.Load(int3(coordinate, 0));
            accumulated += sample_value * weight;
            total_weight += weight;
            if (depth_delta < best_depth_delta) {
                best_depth_delta = depth_delta;
                best = sample_value;
            }
        }
    }
    const float4 result = total_weight > 0.00001 ? accumulated / total_weight : best;
    const int2 distance_pixel = clamp(base, int2(0, 0), int2((int)trace_width - 1, (int)trace_height - 1));
    const float mean_distance = cloud_mean_distance.Load(int3(distance_pixel, 0));
    const float current_view_depth = current_depth < 0.999999
        ? camera_position_near.w * camera_forward_far.w /
            max(camera_forward_far.w - current_depth *
                (camera_forward_far.w - camera_position_near.w), 0.0001)
        : camera_forward_far.w;
    const float2 uv = (float2(id.xy) + 0.5) / float2(width, height) + target_size_jitter.zw;
    const float3 ray = vice_cloud_view_ray(uv);
    const float scene_distance = current_view_depth /
        max(dot(ray, camera_forward_far.xyz), 0.0001);
    const float visibility = current_depth < 0.999999
        ? saturate((scene_distance - mean_distance + 25.0) / 50.0) : 1.0;
    upsampled_clouds_out[id.xy] = float4(result.rgb * visibility, result.a * visibility);
}
)VICE_CLOUD_HLSL";

inline constexpr std::string_view volumetric_cloud_metal_source = R"VICE_CLOUD_METAL(
#include <metal_stdlib>
using namespace metal;

constant float VICE_CLOUD_PI = 3.14159265358979323846f;

struct CloudFrame {
    float4 camera_position_near;
    float4 camera_forward_far;
    float4 camera_right_tan_half_fov;
    float4 camera_up_aspect;
    float4 target_size_jitter;
    float4 trace_parameters;
    float4 history_parameters;
    float4 sun_direction_intensity;
    float4 sun_color_turbidity;
    float4 weather_layer_parameters[5];
    float4 weather_layer_shape[5];
    float4 weather_layer_origin[5];
    float4 weather_environment_parameters;
    float4 previous_camera_offset;
    float4 previous_camera_forward;
    float4 previous_camera_right_tan_half_fov;
    float4 previous_camera_up_aspect;
    float4 cloud_planet_parameters;
    float4 planet_center_from_camera;
    float4 atmosphere_parameters;
    float4 moon_color_ambient;
};

float vice_cloud_hash3(float3 p) {
    p = p - floor(p / 32.0f) * 32.0f;
    float3 q = fract(p * 0.1031f);
    q += dot(q, q.yzx + 33.33f);
    return fract((q.x + q.y) * q.z);
}

float vice_cloud_noise3(float3 p) {
    const float3 cell = floor(p);
    float3 f = fract(p);
    f = f * f * (3.0f - 2.0f * f);
    const float c000 = vice_cloud_hash3(cell + float3(0.0f, 0.0f, 0.0f));
    const float c100 = vice_cloud_hash3(cell + float3(1.0f, 0.0f, 0.0f));
    const float c010 = vice_cloud_hash3(cell + float3(0.0f, 1.0f, 0.0f));
    const float c110 = vice_cloud_hash3(cell + float3(1.0f, 1.0f, 0.0f));
    const float c001 = vice_cloud_hash3(cell + float3(0.0f, 0.0f, 1.0f));
    const float c101 = vice_cloud_hash3(cell + float3(1.0f, 0.0f, 1.0f));
    const float c011 = vice_cloud_hash3(cell + float3(0.0f, 1.0f, 1.0f));
    const float c111 = vice_cloud_hash3(cell + float3(1.0f, 1.0f, 1.0f));
    const float z0 = mix(mix(c000, c100, f.x), mix(c010, c110, f.x), f.y);
    const float z1 = mix(mix(c001, c101, f.x), mix(c011, c111, f.x), f.y);
    return mix(z0, z1, f.z);
}

float vice_cloud_vertical_profile(float height, uint type) {
    const float bottom = smoothstep(0.015f, 0.22f, height);
    const float top = 1.0f - smoothstep(0.76f, 1.0f, height);
    if (type == 0u) return bottom * top * 0.88f + 0.12f * top;
    if (type == 1u) return bottom * top;
    if (type == 2u) return smoothstep(0.04f, 0.30f, height) *
        (1.0f - smoothstep(0.76f, 1.0f, height));
    if (type == 3u) return smoothstep(0.01f, 0.18f, height) *
        (1.0f - smoothstep(0.86f, 1.0f, height));
    return smoothstep(0.0f, 0.32f, height) *
        (1.0f - smoothstep(0.88f, 1.0f, height));
}

// Cloud altitude model. With a planet body, altitude is the radial distance
// from the planet centre (passed camera-relative) minus the planet radius, so
// cloud shells follow the planet and local up is the radial direction. Without
// a planet the flat-world fallback treats global +Y as up, with a curvature
// correction.
float vice_cloud_altitude_at(float3 camera_relative_position, constant CloudFrame& frame) {
    const float radius = max(frame.cloud_planet_parameters.x, 100000.0f);
    if (frame.cloud_planet_parameters.y > 0.5f) {
        return length(camera_relative_position - frame.planet_center_from_camera.xyz) - radius;
    }
    const float curvature_height = dot(
        camera_relative_position.xz, camera_relative_position.xz
    ) / (2.0f * radius);
    return frame.camera_position_near.y + camera_relative_position.y + curvature_height;
}

float vice_cloud_camera_altitude(constant CloudFrame& frame) {
    return vice_cloud_altitude_at(float3(0.0f), frame);
}

// Distances along the view ray (origin at the camera) where the cloud altitude
// equals `altitude`. Writes sorted roots and returns how many are real (0..2).
int vice_cloud_shell_roots(
    float altitude, float3 ray_direction, constant CloudFrame& frame, thread float& first, thread float& second
) {
    const float radius = max(frame.cloud_planet_parameters.x, 100000.0f);
    first = -1.0f;
    second = -1.0f;
    if (frame.cloud_planet_parameters.y > 0.5f) {
        // |t * d - centre|^2 = (radius + altitude)^2
        const float3 centre = frame.planet_center_from_camera.xyz;
        const float shell_radius = radius + altitude;
        const float b = dot(ray_direction, centre);
        const float c = dot(centre, centre) - shell_radius * shell_radius;
        const float discriminant = b * b - c;
        if (discriminant < 0.0f) return 0;
        const float root = sqrt(discriminant);
        first = b - root;
        second = b + root;
        return 2;
    }
    const float curvature = (1.0f - ray_direction.y * ray_direction.y) / (2.0f * radius);
    const float offset = frame.camera_position_near.y - altitude;
    if (curvature < 1.0e-9f) {
        if (abs(ray_direction.y) < 1.0e-6f) return 0;
        first = -offset / ray_direction.y;
        return 1;
    }
    const float discriminant = ray_direction.y * ray_direction.y - 4.0f * curvature * offset;
    if (discriminant < 0.0f) return 0;
    const float root = sqrt(discriminant);
    const float r0 = (-ray_direction.y - root) / (2.0f * curvature);
    const float r1 = (-ray_direction.y + root) / (2.0f * curvature);
    first = min(r0, r1);
    second = max(r0, r1);
    return 2;
}

// Ray interval inside one cloud layer, for rays looking up or down. The layer
// lies between the base and top shells; the planet interior (below the base)
// is excluded by taking the nearest boundary ahead of the camera.
bool vice_cloud_layer_interval(
    float base_altitude,
    float top_altitude,
    float camera_altitude,
    float3 ray_direction, constant CloudFrame& frame,
    thread float& start,
    thread float& end
) {
    float b0, b1, t0, t1;
    const int base_count = vice_cloud_shell_roots(base_altitude, ray_direction, frame, b0, b1);
    const int top_count = vice_cloud_shell_roots(top_altitude, ray_direction, frame, t0, t1);
    start = 0.0f;
    end = -1.0f;
    if (camera_altitude > top_altitude) {
        // Above the layer: enter at the first top crossing ahead.
        float entry = -1.0f;
        if (top_count > 0 && t0 >= 0.0f) entry = t0;
        else if (top_count > 1 && t1 >= 0.0f) entry = t1;
        if (entry < 0.0f) return false;
        start = entry;
    } else if (camera_altitude < base_altitude) {
        // Below the layer: enter at the first base crossing ahead.
        float entry = -1.0f;
        if (base_count > 0 && b0 >= 0.0f) entry = b0;
        else if (base_count > 1 && b1 >= 0.0f) entry = b1;
        if (entry < 0.0f) return false;
        start = entry;
    }
    // Exit at the nearest boundary crossing beyond the entry.
    float exit_distance = 1.0e30f;
    if (base_count > 0 && b0 > start + 0.01f) exit_distance = min(exit_distance, b0);
    if (base_count > 1 && b1 > start + 0.01f) exit_distance = min(exit_distance, b1);
    if (top_count > 0 && t0 > start + 0.01f) exit_distance = min(exit_distance, t0);
    if (top_count > 1 && t1 > start + 0.01f) exit_distance = min(exit_distance, t1);
    if (exit_distance > 1.0e29f) {
        // Flat fallback looking straight up or down from inside the layer.
        if (frame.cloud_planet_parameters.y < 0.5f && abs(ray_direction.y) > 1.0e-6f) {
            const float target = ray_direction.y > 0.0f ? top_altitude : base_altitude;
            exit_distance = (target - camera_altitude) / ray_direction.y;
        } else {
            return false;
        }
    }
    float ground_hit = -1.0f;
    const float planet_radius = max(frame.cloud_planet_parameters.x, 100000.0f);
    if (frame.cloud_planet_parameters.y > 0.5f) {
        const float3 centre = frame.planet_center_from_camera.xyz;
        const float b = dot(ray_direction, centre);
        const float c = dot(centre, centre) - planet_radius * planet_radius;
        if (b > 0.0f) {
            if (c <= 0.0f) {
                ground_hit = 0.0f;
            } else {
                const float discriminant = b * b - c;
                if (discriminant >= 0.0f) ground_hit = max(b - sqrt(discriminant), 0.0f);
            }
        }
    } else if (camera_altitude <= 0.0f) {
        if (ray_direction.y < 0.0f) ground_hit = 0.0f;
    } else {
        float g0, g1;
        const int ground_count = vice_cloud_shell_roots(0.0f, ray_direction, frame, g0, g1);
        if (ground_count > 0 && g0 >= 0.0f) ground_hit = g0;
        else if (ground_count > 1 && g1 >= 0.0f) ground_hit = g1;
    }
    if (ground_hit >= 0.0f) {
        if (start >= ground_hit) return false;
        exit_distance = min(exit_distance, ground_hit);
    }
    end = exit_distance;
    return end > start;
}


float vice_cloud_density_at(float3 camera_relative_position, constant CloudFrame& frame) {
    float total_density = 0.0f;
    const float world_height = vice_cloud_altitude_at(camera_relative_position, frame);
    for (uint layer = 0u; layer < 5u; ++layer) {
        const float4 parameters = frame.weather_layer_parameters[layer];
        const float4 shape = frame.weather_layer_shape[layer];
        const float coverage = clamp(parameters.x, 0.0f, 1.0f);
        const float layer_density = clamp(parameters.y, 0.0f, 1.0f);
        if (coverage <= 0.0001f || layer_density <= 0.0001f ||
            world_height < parameters.z || world_height > parameters.w) continue;
        const float feature = max(shape.x, 50.0f);
        const float normalized_height = clamp(
            (world_height - parameters.z) / max(parameters.w - parameters.z, 1.0f), 0.0f, 1.0f
        );
        const float3 p = (camera_relative_position + frame.weather_layer_origin[layer].xyz) / feature;
        float coverage_mask = 1.0f;
        if (coverage < 0.999f) {
            const float base_shape = vice_cloud_noise3(p * 0.72f + float3(7.1f, 19.3f, 2.7f));
            const float erosion = vice_cloud_noise3(p * 4.2f + float3(11.3f, 47.1f, 29.7f));
            const float shape_value = clamp(base_shape * 0.78f - erosion * 0.22f, 0.0f, 1.0f);
            const float threshold = 1.0f - pow(coverage, 1.6f);
            coverage_mask = smoothstep(threshold - 0.16f, threshold + 0.14f, shape_value);
        }
        const uint type = (uint)clamp(shape.y, 0.0f, 4.0f);
        const float profile = vice_cloud_vertical_profile(normalized_height, type);
        total_density += coverage_mask * profile * layer_density;
    }
    return min(total_density, 2.0f);
}

float3 vice_cloud_atmosphere_lut_sample(
    texture2d<float, access::read> lut, float altitude_m, float zenith_mu
) {
    const float2 size = float2(lut.get_width(), lut.get_height());
    const float2 p = float2(clamp(zenith_mu * 0.5f + 0.5f, 0.0f, 1.0f),
        clamp(altitude_m / 80000.0f, 0.0f, 1.0f)) * (size - 1.0f);
    const uint2 a = uint2(floor(p));
    const uint2 b = min(a + 1U, uint2(lut.get_width() - 1U, lut.get_height() - 1U));
    const float2 f = fract(p);
    return mix(mix(lut.read(a).rgb, lut.read(uint2(b.x, a.y)).rgb, f.x),
        mix(lut.read(uint2(a.x, b.y)).rgb, lut.read(b).rgb, f.x), f.y);
}

float vice_cloud_henyey_greenstein(float cosine_angle, float anisotropy) {
    const float g2 = anisotropy * anisotropy;
    const float denominator = max(1.0f + g2 - 2.0f * anisotropy * cosine_angle, 0.001f);
    return (1.0f - g2) / (4.0f * VICE_CLOUD_PI * pow(denominator, 1.5f));
}

float vice_cloud_light_transmittance(
    float3 position, float3 sun_direction, uint light_steps, constant CloudFrame& frame
) {
    const float3 local_up = frame.cloud_planet_parameters.y > 0.5f
        ? normalize(position - frame.planet_center_from_camera.xyz)
        : float3(0.0f, 1.0f, 0.0f);
    const float solar_elevation = dot(sun_direction, local_up);
    if (solar_elevation <= 0.025f) return 0.35f;
    const float light_distance = 13500.0f / max(solar_elevation, 0.18f);
    const float step_length = light_distance / max((float)light_steps, 1.0f);
    float optical_depth = 0.0f;
    for (uint sample_index = 0u; sample_index < light_steps; ++sample_index) {
        const float distance = (sample_index + 0.5f) * step_length;
        const float density = vice_cloud_density_at(position + sun_direction * distance, frame);
        optical_depth += density * step_length * 0.00042f;
        if (optical_depth > 8.0f) break;
    }
    return exp(-optical_depth);
}

float3 vice_cloud_view_ray(float2 uv, constant CloudFrame& frame) {
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    return normalize(
        frame.camera_forward_far.xyz +
        frame.camera_right_tan_half_fov.xyz *
            (ndc.x * frame.camera_up_aspect.w * frame.camera_right_tan_half_fov.w) +
        frame.camera_up_aspect.xyz * (ndc.y * frame.camera_right_tan_half_fov.w)
    );
}

float3 vice_cloud_scatter(
    float3 ray_direction,
    float ray_start,
    float ray_end,
    constant CloudFrame& frame,
    texture2d<float, access::read> atmosphere_transmittance,
    texture2d<float, access::read> atmosphere_multiscatter,
    thread float& opacity,
    thread float& mean_distance
) {
    opacity = 0.0f;
    mean_distance = (ray_start + ray_end) * 0.5f;
    if (ray_end <= ray_start) return float3(0.0f);

    const uint view_steps = clamp((uint)frame.trace_parameters.x, 8u, 96u);
    const uint light_steps = clamp((uint)frame.trace_parameters.y, 1u, 10u);
    const float step_length = (ray_end - ray_start) / (float)view_steps;
    const float3 sun_direction = normalize(frame.sun_direction_intensity.xyz);
    const float3 sun_color = max(frame.sun_color_turbidity.rgb, float3(0.0f));
    const float sun_intensity = max(frame.sun_direction_intensity.w, 0.0f);
    // Phase angle: ray_direction points from the camera toward the sample, and
    // sun_direction points toward the sun, so looking at the sun gives +1.
    const float cosine_angle = dot(ray_direction, sun_direction);
    const float dual_phase =
        0.78f * vice_cloud_henyey_greenstein(cosine_angle, 0.72f) +
        0.22f * vice_cloud_henyey_greenstein(cosine_angle, -0.24f);
    const float silver_lining = pow(clamp(cosine_angle, 0.0f, 1.0f), 24.0f) * 0.16f;
    const float haze = clamp(frame.weather_environment_parameters.y +
        frame.weather_environment_parameters.x / 160.0f, 0.0f, 1.0f);
    const float3 mid_position = ray_direction * ((ray_start + ray_end) * 0.5f);
    const float3 cloud_up = frame.cloud_planet_parameters.y > 0.5f
        ? normalize(mid_position - frame.planet_center_from_camera.xyz)
        : float3(0.0f, 1.0f, 0.0f);
    const float solar_horizon_visibility = smoothstep(-0.10f, 0.06f, dot(sun_direction, cloud_up));
    const float sun_scale = clamp(sun_intensity / 4.2f, 0.0f, 1.0f);
    const float daylight_factor = solar_horizon_visibility * sun_scale;
    const float direct_sun_intensity = sun_intensity * solar_horizon_visibility;
    const float3 moon_direction = normalize(frame.atmosphere_parameters.yzw);
    const float3 moon_color = max(frame.moon_color_ambient.rgb, float3(0.0f));
    const float moon_ambient_intensity = max(frame.moon_color_ambient.w, 0.0f);
    const float moon_direct_intensity = max(frame.cloud_planet_parameters.z, 0.0f);
    const float moon_horizon_visibility = smoothstep(-0.04f, 0.12f, dot(moon_direction, cloud_up));
    const float moon_cosine_angle = dot(ray_direction, moon_direction);
    const float moon_phase_cosine = clamp(moon_cosine_angle, 0.0f, 1.0f);
    const float moon_dual_phase =
        0.78f * vice_cloud_henyey_greenstein(moon_cosine_angle, 0.72f) +
        0.22f * vice_cloud_henyey_greenstein(moon_cosine_angle, -0.24f);
    const float moon_silver_lining = pow(moon_phase_cosine, 24.0f) * 0.16f;
    const float moon_incident_intensity = frame.cloud_planet_parameters.w > 0.0f
        ? frame.cloud_planet_parameters.w : moon_direct_intensity;
    const float moon_light_intensity = max(moon_incident_intensity, moon_direct_intensity) * moon_horizon_visibility;
    const bool sun_is_direct = direct_sun_intensity > 0.001f;
    const bool moon_is_direct = !sun_is_direct && moon_light_intensity > 1.0e-5f;
    const float3 night_cloud_ambient = moon_color * (
        moon_ambient_intensity +
        moon_direct_intensity * moon_horizon_visibility * (0.16f + 0.24f * pow(moon_phase_cosine, 4.0f))
    ) * (1.0f - daylight_factor);
    const float3 ambient_sky = mix(
        float3(0.31f, 0.39f, 0.51f), float3(0.43f, 0.47f, 0.51f), haze
    ) * frame.weather_environment_parameters.z * daylight_factor + night_cloud_ambient;
    float3 accumulated = float3(0.0f);
    float transmittance = 1.0f;
    float distance_weight = 0.0f;
    float weighted_distance = 0.0f;
    const float jitter = fract(frame.trace_parameters.w * 0.61803398875f);

    for (uint step_index = 0u; step_index < view_steps; ++step_index) {
        const float distance = ray_start + (step_index + jitter) * step_length;
        const float3 sample_position = ray_direction * distance;
        const float density = vice_cloud_density_at(sample_position, frame);
        if (density <= 0.001f) continue;
        const float beer = exp(-density * step_length * 0.00058f);
        float3 direct = float3(0.0f);
        if (sun_is_direct || moon_is_direct) {
            const float3 light_direction = sun_is_direct ? sun_direction : moon_direction;
            const float light_transmittance = vice_cloud_light_transmittance(
                sample_position, light_direction, light_steps, frame
            );
            const float powder = 1.0f - exp(-density * step_length * 0.00115f);
            const float3 light_radiance = sun_is_direct
                ? sun_color * direct_sun_intensity
                : moon_color * moon_light_intensity;
            const float phase_term = sun_is_direct
                ? dual_phase * 3.0f + silver_lining * 4.0f
                : moon_dual_phase * 3.0f + moon_silver_lining * 4.0f;
            direct = light_radiance * light_transmittance * phase_term * (0.16f + powder * 2.2f);
        }
        const float3 source = ambient_sky * 0.68f + direct;
        const float sample_opacity = 1.0f - beer;
        const float3 aerial_tint = mix(
            float3(0.91f, 0.94f, 0.98f), float3(0.56f, 0.62f, 0.69f), haze
        );
        accumulated += transmittance * sample_opacity * source * aerial_tint;
        distance_weight += transmittance * sample_opacity * distance;
        weighted_distance += transmittance * sample_opacity;
        transmittance *= beer;
        if (transmittance < 0.012f) break;
    }

    opacity = clamp(1.0f - transmittance, 0.0f, 1.0f);
    if (moon_is_direct) {
        // Lunar corona / aureole through thin high cloud in front of the moon.
        float high_thin_cloud = 0.0f;
        for (uint high_layer = 0u; high_layer < 5u; ++high_layer) {
            const float4 high_parameters = frame.weather_layer_parameters[high_layer];
            const uint high_type = (uint)clamp(frame.weather_layer_shape[high_layer].y, 0.0f, 4.0f);
            if (high_type == 4u || high_parameters.z >= 4000.0f) {
                high_thin_cloud += clamp(high_parameters.x, 0.0f, 1.0f) * clamp(high_parameters.y, 0.0f, 1.0f);
            }
        }
        high_thin_cloud = clamp(high_thin_cloud * 6.0f, 0.0f, 1.0f);
        const float moon_separation = acos(clamp(dot(ray_direction, moon_direction), -1.0f, 1.0f));
        const float aureole = exp(-moon_separation * moon_separation / (2.0f * 0.045f * 0.045f));
        const float corona_ring = exp(-pow((moon_separation - 0.045f) / 0.018f, 2.0f));
        const float lunar_corona = (aureole * 0.9f + corona_ring * 0.25f) * high_thin_cloud *
            moon_light_intensity * (1.0f - daylight_factor) * transmittance;
        accumulated += moon_color * lunar_corona;
    }
    if (weighted_distance > 0.0001f) mean_distance = distance_weight / weighted_distance;
    if (frame.cloud_planet_parameters.y > 0.5f) {
        const float camera_altitude = max(vice_cloud_camera_altitude(frame), 0.0f);
        const float3 cloud_position = ray_direction * mean_distance;
        const float point_altitude = max(vice_cloud_altitude_at(cloud_position, frame), 0.0f);
        const float3 local_up = normalize(cloud_position - frame.planet_center_from_camera.xyz);
        const float3 camera_up = normalize(-frame.planet_center_from_camera.xyz);
        const float turbidity = clamp((1.0f + 7.0f * clamp(frame.sun_color_turbidity.w, 0.0f, 1.0f)) / 2.0f, 0.25f, 8.0f);
        if (frame.atmosphere_parameters.x > 0.5f) {
            const float3 ray = ray_direction;
            const float3 from_camera = vice_cloud_atmosphere_lut_sample(atmosphere_transmittance,
                camera_altitude, dot(ray, camera_up));
            const float3 to_point = vice_cloud_atmosphere_lut_sample(atmosphere_transmittance,
                point_altitude, dot(ray, local_up));
            const float3 air_transmittance = clamp(from_camera / max(to_point, 0.0001f), 0.0f, 1.0f);
            const float mean_altitude = max(0.5f * (camera_altitude + point_altitude), 0.0f);
            const float rayleigh_density = exp(-mean_altitude / 8500.0f);
            const float mie_density = exp(-mean_altitude / 1200.0f) * turbidity;
            const float ozone_delta = (mean_altitude - 25000.0f) / 15000.0f;
            const float ozone_density = exp(-0.5f * ozone_delta * ozone_delta);
            const float3 beta_rayleigh = float3(5.8e-6f, 1.35e-5f, 3.31e-5f) * rayleigh_density;
            const float3 beta_mie = float3(2.1e-5f) * mie_density;
            const float3 beta_ozone = float3(0.72f, 1.0f, 0.18f) * (6.5e-7f * ozone_density);
            const float3 extinction = beta_rayleigh + beta_mie + beta_ozone;
            const float mu = clamp(dot(ray, sun_direction), -1.0f, 1.0f);
            const float rayleigh_phase = (3.0f / (16.0f * VICE_CLOUD_PI)) * (1.0f + mu * mu);
            const float mie_g = 0.76f;
            const float mie_denominator = max(1.0f + mie_g * mie_g - 2.0f * mie_g * mu, 0.0001f);
            const float mie_phase = ((1.0f - mie_g * mie_g) / (4.0f * VICE_CLOUD_PI)) /
                pow(mie_denominator, 1.5f);
            const float3 single_scattering = (beta_rayleigh * rayleigh_phase +
                beta_mie * mie_phase) / max(extinction, float3(1.0e-8f));
            const float solar_visibility = smoothstep(-0.06f, 0.025f, dot(sun_direction, local_up));
            const float3 multiple = vice_cloud_atmosphere_lut_sample(atmosphere_multiscatter,
                camera_altitude, dot(sun_direction, camera_up));
            const float3 in_scattering =
                single_scattering * sun_color * sun_intensity *
                    (1.0f - air_transmittance) * solar_visibility +
                multiple * sun_color * (1.0f - air_transmittance) * sun_intensity * solar_visibility;
            const float3 lunar_in_scattering =
                moon_color * moon_ambient_intensity * (1.0f - air_transmittance) * (1.0f - daylight_factor);
            accumulated = accumulated * air_transmittance + (in_scattering + lunar_in_scattering) * opacity;
        } else {
            const float mean_altitude = 0.5f * (camera_altitude + point_altitude);
            const float rayleigh_density = exp(-mean_altitude / 8500.0f);
            const float mie_density = exp(-mean_altitude / 1200.0f) * turbidity;
            const float ozone_delta = (mean_altitude - 25000.0f) / 15000.0f;
            const float ozone_density = exp(-0.5f * ozone_delta * ozone_delta);
            const float3 beta_rayleigh = float3(5.8e-6f, 1.35e-5f, 3.31e-5f) * rayleigh_density;
            const float3 beta_mie = float3(2.1e-5f) * mie_density;
            const float3 beta_ozone = float3(0.72f, 1.0f, 0.18f) * (6.5e-7f * ozone_density);
            const float3 extinction = beta_rayleigh + beta_mie + beta_ozone;
            const float3 air_transmittance = exp(-min(extinction * mean_distance, float3(80.0f)));
            const float solar_visibility = smoothstep(-0.06f, 0.025f, dot(sun_direction, local_up));
            const float mu = clamp(dot(ray_direction, sun_direction), -1.0f, 1.0f);
            const float rayleigh_phase = (3.0f / (16.0f * VICE_CLOUD_PI)) * (1.0f + mu * mu);
            const float mie_g = 0.76f;
            const float mie_denominator = max(1.0f + mie_g * mie_g - 2.0f * mie_g * mu, 0.0001f);
            const float mie_phase = ((1.0f - mie_g * mie_g) / (4.0f * VICE_CLOUD_PI)) /
                pow(mie_denominator, 1.5f);
            const float3 scattering = beta_rayleigh * rayleigh_phase + beta_mie * mie_phase;
            const float3 air_source = sun_color * sun_intensity * scattering /
                max(extinction, float3(1.0e-8f));
            const float3 air_in_scattering = air_source * (1.0f - air_transmittance) *
                solar_visibility * opacity;
            const float3 lunar_in_scattering =
                moon_color * moon_ambient_intensity * (1.0f - air_transmittance) *
                (1.0f - daylight_factor) * opacity;
            accumulated = accumulated * air_transmittance + air_in_scattering + lunar_in_scattering;
        }
    } else {
        const float aerial = exp(-haze * max(ray_end, 0.0f) * 0.0000012f);
        accumulated *= aerial;
        const float3 aerial_tint_night = mix(moon_color * moon_ambient_intensity, float3(0.30f, 0.37f, 0.45f), daylight_factor);
        accumulated += aerial_tint_night * haze * (1.0f - aerial) * opacity;
    }
    return max(accumulated, float3(0.0f));
}

kernel void vice_volumetric_cloud_trace_cs(
    constant CloudFrame& frame [[buffer(0)]],
    depth2d<float> camera_depth [[texture(0)]],
    texture2d<float> motion_vectors [[texture(1)]],
    texture2d<float> radiance_history [[texture(2)]],
    texture2d<float> cloud_depth_history [[texture(3)]],
    texture2d<float, access::read> atmosphere_transmittance [[texture(9)]],
    texture2d<float, access::read> atmosphere_multiscatter [[texture(10)]],
    texture2d<float, access::write> radiance_out [[texture(5)]],
    texture2d<float, access::write> cloud_depth_out [[texture(6)]],
    texture2d<float, access::write> cloud_mean_distance_out [[texture(8)]],
    uint2 id [[thread_position_in_grid]]
) {
    const uint width = (uint)frame.target_size_jitter.x;
    const uint height = (uint)frame.target_size_jitter.y;
    const uint scale = max((uint)frame.trace_parameters.z, 1u);
    const uint trace_width = (width + scale - 1u) / scale;
    const uint trace_height = (height + scale - 1u) / scale;
    if (id.x >= trace_width || id.y >= trace_height) return;

    const uint2 pixel = min(id * scale + scale / 2u, uint2(width - 1u, height - 1u));
    const float device_depth = camera_depth.read(pixel);
    float2 uv = (float2(pixel) + 0.5f) / float2(width, height);
    uv += frame.target_size_jitter.zw;
    const float3 ray_direction = vice_cloud_view_ray(uv, frame);
    float ray_start = 1.0e30f;
    float ray_end = 0.0f;
    const float camera_altitude = vice_cloud_camera_altitude(frame);
    {
        for (uint layer = 0u; layer < 5u; ++layer) {
            const float4 parameters = frame.weather_layer_parameters[layer];
            if (parameters.x <= 0.0001f || parameters.y <= 0.0001f) continue;
            float start = 0.0f;
            float end = 0.0f;
            if (!vice_cloud_layer_interval(
                parameters.z, parameters.w, camera_altitude, ray_direction, frame, start, end
            )) continue;
            const float safe_start = max(start, 0.0f);
            const float safe_end = min(end, 250000.0f);
            if (safe_end > safe_start && safe_end > 0.0f) {
                ray_start = min(ray_start, safe_start);
                ray_end = max(ray_end, safe_end);
            }
        }
        // Keep the whole cloud-shell interval. Full-resolution depth-aware
        // upsampling determines whether the cloud lies in front of the receiver.
    }

    float opacity = 0.0f;
    float mean_distance = (ray_start + ray_end) * 0.5f;
    float3 radiance = float3(0.0f);
    if (ray_start < 1.0e29f && ray_end > ray_start) {
        radiance = vice_cloud_scatter(
            ray_direction, ray_start, ray_end, frame,
            atmosphere_transmittance, atmosphere_multiscatter, opacity, mean_distance
        );
    }

    if (frame.history_parameters.x > 0.5f && opacity > 0.001f) {
        const float2 current_jitter = frame.target_size_jitter.zw;
        const float2 previous_jitter = frame.history_parameters.zw;
        const float2 motion = motion_vectors.read(pixel).xy;
        float2 previous_uv;
        if (device_depth < 0.999999f && dot(motion, motion) > 1.0e-10f) {
            previous_uv = uv - motion + previous_jitter - current_jitter;
        } else {
            const float3 point_current = ray_direction * mean_distance;
            const float3 point_previous = point_current - frame.previous_camera_offset.xyz;
            const float previous_view_depth = dot(point_previous, frame.previous_camera_forward.xyz);
            const float previous_tangent = max(frame.previous_camera_right_tan_half_fov.w, 0.0001f);
            const float previous_aspect = max(frame.previous_camera_up_aspect.w, 0.0001f);
            const float ndc_x = dot(point_previous, frame.previous_camera_right_tan_half_fov.xyz) /
                max(previous_view_depth * previous_tangent * previous_aspect, 0.0001f);
            const float ndc_y = dot(point_previous, frame.previous_camera_up_aspect.xyz) /
                max(previous_view_depth * previous_tangent, 0.0001f);
            previous_uv = float2(0.5f + 0.5f * ndc_x, 0.5f - 0.5f * ndc_y) + previous_jitter;
        }
        if (all(previous_uv >= 0.0f) && all(previous_uv < 1.0f)) {
            const uint2 previous_pixel = min(
                uint2(previous_uv * float2(trace_width, trace_height)),
                uint2(trace_width - 1u, trace_height - 1u)
            );
            const float old_depth = cloud_depth_history.read(previous_pixel).x;
            const bool depth_match = abs(old_depth - device_depth) <= 0.025f ||
                (old_depth > 0.999f && device_depth > 0.999f);
            if (depth_match) {
                const float4 previous = radiance_history.read(previous_pixel);
                const float history_weight = clamp(frame.history_parameters.y, 0.0f, 1.0f) *
                    (1.0f - clamp(abs(previous.a - opacity) * 2.0f, 0.0f, 1.0f));
                radiance = mix(radiance, previous.rgb, history_weight);
                opacity = mix(opacity, previous.a, history_weight);
            }
        }
    }

    radiance_out.write(float4(radiance, opacity), id);
    cloud_depth_out.write(device_depth, id);
    cloud_mean_distance_out.write(opacity > 0.001f ? mean_distance : 1.0e30f, id);
}

kernel void vice_volumetric_cloud_upsample_cs(
    constant CloudFrame& frame [[buffer(0)]],
    depth2d<float> camera_depth [[texture(0)]],
    texture2d<float> radiance_history [[texture(2)]],
    texture2d<float> cloud_depth_history [[texture(3)]],
    texture2d<float> cloud_mean_distance [[texture(4)]],
    texture2d<float, access::write> upsampled_clouds_out [[texture(7)]],
    uint2 id [[thread_position_in_grid]]
) {
    const uint width = (uint)frame.target_size_jitter.x;
    const uint height = (uint)frame.target_size_jitter.y;
    const uint scale = max((uint)frame.trace_parameters.z, 1u);
    const uint trace_width = (width + scale - 1u) / scale;
    const uint trace_height = (height + scale - 1u) / scale;
    if (id.x >= width || id.y >= height) return;

    const float current_depth = camera_depth.read(id);
    const float2 trace_position = (float2(id) + 0.5f) / (float)scale - 0.5f;
    const int2 base = int2(floor(trace_position));
    const float2 fraction = fract(trace_position);
    float4 accumulated = float4(0.0f);
    float total_weight = 0.0f;
    float best_depth_delta = 1.0e30f;
    float4 best = float4(0.0f);
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) {
            const int2 coordinate = clamp(
                base + int2(x, y), int2(0), int2((int)trace_width - 1, (int)trace_height - 1)
            );
            const float sample_depth = cloud_depth_history.read(uint2(coordinate)).x;
            const float depth_delta = abs(sample_depth - current_depth);
            const float bilinear = (x == 0 ? 1.0f - fraction.x : fraction.x) *
                (y == 0 ? 1.0f - fraction.y : fraction.y);
            const float depth_weight = depth_delta < 0.025f ||
                (sample_depth > 0.999f && current_depth > 0.999f)
                ? exp(-depth_delta * 80.0f) : 0.0001f;
            const float weight = bilinear * depth_weight;
            const float4 sample_value = radiance_history.read(uint2(coordinate));
            accumulated += sample_value * weight;
            total_weight += weight;
            if (depth_delta < best_depth_delta) {
                best_depth_delta = depth_delta;
                best = sample_value;
            }
        }
    }
    const float4 result = total_weight > 0.00001f ? accumulated / total_weight : best;
    const uint2 distance_pixel = uint2(clamp(base, int2(0), int2((int)trace_width - 1, (int)trace_height - 1)));
    const float mean_distance = cloud_mean_distance.read(distance_pixel).x;
    const float current_view_depth = current_depth < 0.999999f
        ? frame.camera_position_near.w * frame.camera_forward_far.w /
            max(frame.camera_forward_far.w - current_depth *
                (frame.camera_forward_far.w - frame.camera_position_near.w), 0.0001f)
        : frame.camera_forward_far.w;
    const float2 uv = (float2(id) + 0.5f) / float2(width, height) + frame.target_size_jitter.zw;
    const float3 ray = vice_cloud_view_ray(uv, frame);
    const float scene_distance = current_view_depth /
        max(dot(ray, frame.camera_forward_far.xyz), 0.0001f);
    const float visibility = current_depth < 0.999999f
        ? clamp((scene_distance - mean_distance + 25.0f) / 50.0f, 0.0f, 1.0f) : 1.0f;
    upsampled_clouds_out.write(float4(result.rgb * visibility, result.a * visibility), id);
}
)VICE_CLOUD_METAL";

} // namespace vice::runtime::detail
