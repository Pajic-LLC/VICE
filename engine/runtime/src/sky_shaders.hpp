#pragma once

#include <vice/render/rhi.hpp>

#include <array>
#include <string_view>

namespace vice::runtime::detail {

struct SkyConstants {
    float camera_forward_tan_half_fov[4]{};
    float camera_right_aspect[4]{};
    float camera_up_rayleigh[4]{};
    float sun_direction_mie[4]{};
    float sun_color_intensity[4]{};
    float atmosphere_parameters[4]{};
    float ground_albedo[4]{};
    float background_parameters[4]{};
    float celestial_moon_direction_illumination[4]{};
    float celestial_star_transform[4]{};
    float celestial_parameters[4]{};
    float cloud_layer_parameters[4]{};
    float cloud_animation[4]{};
    float cloud_camera_height[4]{};
    float cloud_volume_parameters[4]{};
    // xyz: planet centre relative to the camera, w: planet radius.
    float cloud_planet_center[4]{};
    // x: 1 when a planet body exists, otherwise flat-world global +Y up.
    float cloud_planet_parameters[4]{};
};

static_assert(sizeof(SkyConstants) == 272U);

inline constexpr render::ShaderBindingKey sky_constants_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

inline constexpr render::ShaderBindingKey sky_cloud_volume_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 1,
    .space = 0,
    .array_element = 0,
};

inline constexpr std::array sky_fragment_resources{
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
};

inline constexpr render::ShaderBindingKey sky_background_texture_binding{
    .register_class = render::ShaderRegisterClass::shader_resource, .binding = 0,
};
inline constexpr render::ShaderBindingKey sky_background_sampler_binding{
    .register_class = render::ShaderRegisterClass::sampler, .binding = 0,
};
inline constexpr std::array sky_background_fragment_resources{
    sky_fragment_resources[0],
    sky_fragment_resources[1],
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource, .binding = 0, .count = 1,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::sampler, .binding = 0, .count = 1,
    },
};

inline constexpr std::string_view sky_hlsl_source = R"(
static const float VICE_PI = 3.14159265358979323846;

cbuffer SkyFrame : register(b0, space0) {
    float4 camera_forward_tan_half_fov;
    float4 camera_right_aspect;
    float4 camera_up_rayleigh;
    float4 sun_direction_mie;
    float4 sun_color_intensity;
    float4 atmosphere_parameters;
    float4 ground_albedo;
    float4 background_parameters;
    float4 celestial_moon_direction_illumination;
    float4 celestial_star_transform;
    float4 celestial_parameters;
    float4 cloud_layer_parameters;
    float4 cloud_animation;
    float4 cloud_camera_height;
    float4 cloud_volume_parameters;
    // xyz: planet centre relative to the camera, w: planet radius.
    float4 cloud_planet_center;
    // x: 1 when a planet body exists, otherwise flat-world global +Y up.
    float4 cloud_planet_parameters;
};
Texture2D<float4> sky_panorama : register(t0, space0);
Texture2D<float4> cloud_volume_texture : register(t1, space0);
SamplerState sky_sampler : register(s0, space0);

struct SkyVertexOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

SkyVertexOut vice_runtime_sky_vs(uint vertex_id : SV_VertexID) {
    static const float2 uvs[3] = {
        float2(0.0, 0.0),
        float2(2.0, 0.0),
        float2(0.0, 2.0)
    };
    SkyVertexOut output;
    output.uv = uvs[vertex_id];
    output.position = float4(
        output.uv.x * 2.0 - 1.0,
        1.0 - output.uv.y * 2.0,
        0.0,
        1.0
    );
    return output;
}

float vice_star_hash(float3 value) {
    return frac(sin(dot(value, float3(127.1, 311.7, 74.7))) * 43758.5453);
}

float3 vice_equatorial_star_direction(float3 view_direction) {
    const float sin_latitude = celestial_star_transform.x;
    const float cos_latitude = celestial_star_transform.y;
    const float sin_sidereal = celestial_star_transform.z;
    const float cos_sidereal = celestial_star_transform.w;
    const float east = view_direction.x;
    const float up = view_direction.y;
    const float north = -view_direction.z;
    return normalize(float3(
        -sin_sidereal * east - sin_latitude * cos_sidereal * north +
            cos_latitude * cos_sidereal * up,
         cos_sidereal * east - sin_latitude * sin_sidereal * north +
            cos_latitude * sin_sidereal * up,
         cos_latitude * north + sin_latitude * up
    ));
}

float3 vice_procedural_stars(float3 view_direction) {
    const float3 equatorial = vice_equatorial_star_direction(view_direction);
    const float3 cell = floor(equatorial * 220.0);
    const float3 local = frac(equatorial * 220.0);
    const float3 random_position = float3(
        vice_star_hash(cell + 17.0),
        vice_star_hash(cell + 43.0),
        vice_star_hash(cell + 91.0)
    );
    const float selected = step(0.994, vice_star_hash(cell + 131.0));
    const float distance_to_star = length(local - random_position);
    const float star_disc = 1.0 - smoothstep(0.04, 0.19, distance_to_star);
    const float magnitude = lerp(0.18, 1.35, vice_star_hash(cell + 197.0));
    return float3(0.72, 0.82, 1.0) * star_disc * selected * magnitude;
}

float3 vice_moon_radiance(float3 view_direction) {
    const float3 moon_direction = normalize(celestial_moon_direction_illumination.xyz);
    const float radius = max(celestial_parameters.x, 0.0001);
    const float alignment = dot(view_direction, moon_direction);
    const float moon_mask = smoothstep(cos(radius), cos(radius * 0.94), alignment);
    if (moon_mask <= 0.0001 || celestial_moon_direction_illumination.w <= 0.0001) {
        return 0.0;
    }

    const float3 reference = abs(moon_direction.y) < 0.99
        ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    const float3 tangent = normalize(cross(reference, moon_direction));
    const float3 bitangent = normalize(cross(moon_direction, tangent));
    const float2 disc_position = float2(
        dot(view_direction, tangent),
        dot(view_direction, bitangent)
    ) / radius;
    const float surface_radius_squared = dot(disc_position, disc_position);
    const float3 surface_normal = normalize(
        -moon_direction * sqrt(max(1.0 - surface_radius_squared, 0.0)) +
        tangent * disc_position.x + bitangent * disc_position.y
    );
    const float3 sun_direction = normalize(sun_direction_mie.xyz);
    const float direct_illumination = saturate(dot(surface_normal, sun_direction));
    const float phase = saturate(celestial_moon_direction_illumination.w);
    const float radiance = moon_mask * (0.0015 + 0.075 * direct_illumination) *
        (0.35 + 0.65 * phase);
    return float3(0.72, 0.75, 0.79) * radiance;
}

float vice_cloud_hash(float2 p) {
    p = p - floor(p / 32.0) * 32.0;
    return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
}

float vice_cloud_value_noise(float2 p) {
    const float2 cell = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    const float a = vice_cloud_hash(cell);
    const float b = vice_cloud_hash(cell + float2(1.0, 0.0));
    const float c = vice_cloud_hash(cell + float2(0.0, 1.0));
    const float d = vice_cloud_hash(cell + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float vice_cloud_density(float2 world_xz) {
    const float2 p = world_xz * max(cloud_layer_parameters.w, 0.000001);
    const float n0 = vice_cloud_value_noise(p);
    const float n1 = vice_cloud_value_noise(p * 2.0 + float2(19.7, -11.3));
    const float n2 = vice_cloud_value_noise(p * 4.0 + float2(-7.1, 31.9));
    const float density = n0 * 0.58 + n1 * 0.29 + n2 * 0.13;
    const float coverage = pow(saturate(cloud_layer_parameters.x), 1.6);
    const float threshold = lerp(1.0, 0.0, coverage);
    return smoothstep(threshold - 0.05, threshold + 0.05, density);
}

// Distance from the camera along a view ray to the analytic cloud shell.
// Returns a negative value when the ray misses the shell ahead of the camera.
float vice_cloud_shell_hit(float3 view_direction) {
    const float cloud_height = cloud_layer_parameters.z;
    if (cloud_planet_parameters.x > 0.5) {
        const float radius = max(cloud_planet_center.w, 100000.0);
        const float3 centre = cloud_planet_center.xyz;
        const float shell_radius = radius + cloud_height;
        const float camera_radius = length(centre);
        const float b = dot(view_direction, centre);
        const float c = dot(centre, centre) - shell_radius * shell_radius;
        const float discriminant = b * b - c;
        if (discriminant < 0.0) return -1.0;
        const float root = sqrt(discriminant);
        if (camera_radius < shell_radius) {
            // Below the shell, rays pointing down into the planet miss it.
            if (dot(view_direction, -centre) <= 0.0f) return -1.0f;
            return b + root;
        }
        const float near_root = b - root;
        return near_root > 0.0 ? near_root : -1.0;
    }
    const float camera_height = cloud_camera_height.x;
    if (camera_height >= cloud_height || view_direction.y <= 0.035) return -1.0;
    return (cloud_height - camera_height) / view_direction.y;
}

float3 vice_apply_cloud_layer(float3 radiance, float3 view_direction) {
    if (cloud_layer_parameters.y <= 0.001) return radiance;
    const float distance_to_layer = vice_cloud_shell_hit(view_direction);
    if (distance_to_layer <= 0.0 || distance_to_layer > 180000.0) return radiance;
    const float2 camera_xz = cloud_animation.zw;
    const float2 sample_xz = camera_xz + view_direction.xz * distance_to_layer +
        cloud_animation.xy;
    const float density = vice_cloud_density(sample_xz);
    const float opacity = saturate(density * cloud_layer_parameters.y);
    const float sun_height = saturate(sun_direction_mie.y * 1.5 + 0.12);
    const float3 cloud_color = lerp(float3(0.22, 0.24, 0.28), float3(0.94, 0.95, 0.97), sun_height);
    return lerp(radiance, cloud_color, opacity);
}

float3 vice_sky_radiance(float3 view_direction) {
    view_direction = normalize(view_direction);
    const float3 sun_direction = normalize(sun_direction_mie.xyz);
    const float3 sun_color = max(sun_color_intensity.rgb, 0.0);
    const float sun_intensity = max(sun_color_intensity.w, 0.0);
    const float rayleigh_strength = max(camera_up_rayleigh.w, 0.0);
    const float mie_strength = max(sun_direction_mie.w, 0.0);
    const float g = clamp(atmosphere_parameters.x, 0.0, 0.98);
    const float sun_radius = max(atmosphere_parameters.y, 0.0001);
    const float horizon_falloff = max(atmosphere_parameters.w, 0.01);

    const float mu = clamp(dot(view_direction, sun_direction), -1.0, 1.0);
    const float rayleigh_phase = (3.0 / (16.0 * VICE_PI)) * (1.0 + mu * mu);
    const float mie_denominator = max(1.0 + g * g - 2.0 * g * mu, 0.0001);
    const float mie_phase = ((1.0 - g * g) / (4.0 * VICE_PI)) /
        pow(mie_denominator, 1.5);

    const float altitude = max(view_direction.y, 0.0);
    const float air_mass = 1.0 / max(0.10 + altitude * 0.90, 0.10);
    const float3 beta_rayleigh = float3(0.0058, 0.0135, 0.0331) * rayleigh_strength;
    const float3 beta_mie = float3(0.021, 0.021, 0.021) * mie_strength;
    const float3 extinction = exp(-(beta_rayleigh + beta_mie) * air_mass * 1.35);
    const float3 phase_scatter =
        beta_rayleigh * rayleigh_phase + beta_mie * mie_phase;
    const float atmosphere_density = saturate(background_parameters.z);
    const float horizon_dip_sine = max(background_parameters.w, 0.0);
    const float solar_horizon_visibility = smoothstep(
        -0.12, 0.04, sun_direction.y + horizon_dip_sine
    );
    float3 sky = sun_color * sun_intensity * phase_scatter * air_mass * 24.0;
    sky *= (0.35 + 0.65 * (1.0 - extinction)) * atmosphere_density * solar_horizon_visibility;

    const float horizon = exp(-altitude / horizon_falloff);
    sky += sun_color * sun_intensity * horizon * float3(0.018, 0.011, 0.006) *
        atmosphere_density * solar_horizon_visibility;

    const float disk_inner = cos(sun_radius * 0.55);
    const float disk_outer = cos(sun_radius * 2.2);
    const float sun_disk = smoothstep(disk_outer, disk_inner, mu);
    sky += sun_color * sun_intensity * sun_disk * 7.5;

    const float sun_height = saturate(sun_direction.y * 0.5 + 0.5);
    const float3 ground = max(ground_albedo.rgb, 0.0) *
        sun_color * (0.12 + sun_intensity * 0.07 * sun_height) * solar_horizon_visibility;
    const float sky_weight = smoothstep(
        -horizon_dip_sine - 0.08,
        -horizon_dip_sine + 0.025,
        view_direction.y
    );
    float3 radiance = lerp(ground, sky, sky_weight);
    radiance += vice_moon_radiance(view_direction) * sky_weight;
    if (celestial_parameters.y > 0.001) {
        radiance += vice_procedural_stars(view_direction) *
            saturate(celestial_parameters.y) * sky_weight;
    }
    radiance = vice_apply_cloud_layer(radiance, view_direction);
    return max(radiance, 0.0);
}

float3 vice_sky_view_direction(SkyVertexOut input) {
    const float2 centered = float2(input.uv.x * 2.0 - 1.0, 1.0 - input.uv.y * 2.0);
    const float tan_half_fov = camera_forward_tan_half_fov.w;
    const float aspect = camera_right_aspect.w;
    return normalize(
        camera_forward_tan_half_fov.xyz +
        camera_right_aspect.xyz * (centered.x * aspect * tan_half_fov) +
        camera_up_rayleigh.xyz * (centered.y * tan_half_fov)
    );
}

float3 vice_sky_composite_cloud_volume(float3 radiance, float2 pixel_position) {
    if (cloud_volume_parameters.x < 0.5) return radiance;
    const float4 cloud = cloud_volume_texture.Load(int3(int2(pixel_position), 0));
    return radiance * (1.0 - saturate(cloud.a)) + max(cloud.rgb, 0.0);
}

float4 vice_runtime_sky_fs(SkyVertexOut input) : SV_Target0 {
    const float3 radiance = vice_sky_radiance(vice_sky_view_direction(input));
    return float4(vice_sky_composite_cloud_volume(radiance, input.position.xy), 1.0);
}

float4 vice_runtime_panorama_fs(SkyVertexOut input) : SV_Target0 {
    const float3 direction = vice_sky_view_direction(input);
    const float longitude = atan2(direction.z, direction.x) + background_parameters.x;
    const float latitude = acos(clamp(direction.y, -1.0, 1.0));
    const float2 uv = float2(frac(longitude / (2.0 * VICE_PI) + 0.5), latitude / VICE_PI);
    const float3 radiance = sky_panorama.SampleLevel(sky_sampler, uv, 0.0).rgb * background_parameters.y;
    return float4(vice_sky_composite_cloud_volume(radiance, input.position.xy), 1.0);
}
)";

inline constexpr std::string_view sky_metal_source = R"(
#include <metal_stdlib>
using namespace metal;

constant float VICE_PI = 3.14159265358979323846;

struct SkyFrame {
    float4 camera_forward_tan_half_fov;
    float4 camera_right_aspect;
    float4 camera_up_rayleigh;
    float4 sun_direction_mie;
    float4 sun_color_intensity;
    float4 atmosphere_parameters;
    float4 ground_albedo;
    float4 background_parameters;
    float4 celestial_moon_direction_illumination;
    float4 celestial_star_transform;
    float4 celestial_parameters;
    float4 cloud_layer_parameters;
    float4 cloud_animation;
    float4 cloud_camera_height;
    float4 cloud_volume_parameters;
    // xyz: planet centre relative to the camera, w: planet radius.
    float4 cloud_planet_center;
    // x: 1 when a planet body exists, otherwise flat-world global +Y up.
    float4 cloud_planet_parameters;
};

struct SkyVertexOut {
    float4 position [[position]];
    float2 uv;
};

vertex SkyVertexOut vice_runtime_sky_vs(uint vertex_id [[vertex_id]]) {
    constexpr float2 uvs[3] = {
        float2(0.0, 0.0),
        float2(2.0, 0.0),
        float2(0.0, 2.0)
    };
    SkyVertexOut output;
    output.uv = uvs[vertex_id];
    output.position = float4(
        output.uv.x * 2.0 - 1.0,
        1.0 - output.uv.y * 2.0,
        0.0,
        1.0
    );
    return output;
}

float vice_star_hash(float3 value) {
    return fract(sin(dot(value, float3(127.1f, 311.7f, 74.7f))) * 43758.5453f);
}

float3 vice_equatorial_star_direction(float3 view_direction, constant SkyFrame& frame) {
    const float sin_latitude = frame.celestial_star_transform.x;
    const float cos_latitude = frame.celestial_star_transform.y;
    const float sin_sidereal = frame.celestial_star_transform.z;
    const float cos_sidereal = frame.celestial_star_transform.w;
    const float east = view_direction.x;
    const float up = view_direction.y;
    const float north = -view_direction.z;
    return normalize(float3(
        -sin_sidereal * east - sin_latitude * cos_sidereal * north +
            cos_latitude * cos_sidereal * up,
         cos_sidereal * east - sin_latitude * sin_sidereal * north +
            cos_latitude * sin_sidereal * up,
         cos_latitude * north + sin_latitude * up
    ));
}

float3 vice_procedural_stars(float3 view_direction, constant SkyFrame& frame) {
    const float3 equatorial = vice_equatorial_star_direction(view_direction, frame);
    const float3 cell = floor(equatorial * 220.0f);
    const float3 local = fract(equatorial * 220.0f);
    const float3 random_position = float3(
        vice_star_hash(cell + 17.0f),
        vice_star_hash(cell + 43.0f),
        vice_star_hash(cell + 91.0f)
    );
    const float selected = step(0.994f, vice_star_hash(cell + 131.0f));
    const float distance_to_star = length(local - random_position);
    const float star_disc = 1.0f - smoothstep(0.04f, 0.19f, distance_to_star);
    const float magnitude = mix(0.18f, 1.35f, vice_star_hash(cell + 197.0f));
    return float3(0.72f, 0.82f, 1.0f) * star_disc * selected * magnitude;
}

float3 vice_moon_radiance(float3 view_direction, constant SkyFrame& frame) {
    const float3 moon_direction = normalize(frame.celestial_moon_direction_illumination.xyz);
    const float radius = max(frame.celestial_parameters.x, 0.0001f);
    const float alignment = dot(view_direction, moon_direction);
    const float moon_mask = smoothstep(cos(radius), cos(radius * 0.94f), alignment);
    if (moon_mask <= 0.0001f || frame.celestial_moon_direction_illumination.w <= 0.0001f) {
        return float3(0.0f);
    }

    const float3 reference = abs(moon_direction.y) < 0.99f
        ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
    const float3 tangent = normalize(cross(reference, moon_direction));
    const float3 bitangent = normalize(cross(moon_direction, tangent));
    const float2 disc_position = float2(
        dot(view_direction, tangent),
        dot(view_direction, bitangent)
    ) / radius;
    const float surface_radius_squared = dot(disc_position, disc_position);
    const float3 surface_normal = normalize(
        -moon_direction * sqrt(max(1.0f - surface_radius_squared, 0.0f)) +
        tangent * disc_position.x + bitangent * disc_position.y
    );
    const float3 sun_direction = normalize(frame.sun_direction_mie.xyz);
    const float direct_illumination = clamp(dot(surface_normal, sun_direction), 0.0f, 1.0f);
    const float phase = clamp(frame.celestial_moon_direction_illumination.w, 0.0f, 1.0f);
    const float radiance = moon_mask * (0.0015f + 0.075f * direct_illumination) *
        (0.35f + 0.65f * phase);
    return float3(0.72f, 0.75f, 0.79f) * radiance;
}

float vice_cloud_hash(float2 p) {
    p = p - floor(p / 32.0f) * 32.0f;
    return fract(sin(dot(p, float2(127.1f, 311.7f))) * 43758.5453f);
}

float vice_cloud_value_noise(float2 p) {
    const float2 cell = floor(p);
    float2 f = fract(p);
    f = f * f * (3.0f - 2.0f * f);
    const float a = vice_cloud_hash(cell);
    const float b = vice_cloud_hash(cell + float2(1.0f, 0.0f));
    const float c = vice_cloud_hash(cell + float2(0.0f, 1.0f));
    const float d = vice_cloud_hash(cell + float2(1.0f, 1.0f));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float vice_cloud_density(float2 world_xz, constant SkyFrame& frame) {
    const float2 p = world_xz * max(frame.cloud_layer_parameters.w, 0.000001f);
    const float n0 = vice_cloud_value_noise(p);
    const float n1 = vice_cloud_value_noise(p * 2.0f + float2(19.7f, -11.3f));
    const float n2 = vice_cloud_value_noise(p * 4.0f + float2(-7.1f, 31.9f));
    const float density = n0 * 0.58f + n1 * 0.29f + n2 * 0.13f;
    const float coverage = pow(clamp(frame.cloud_layer_parameters.x, 0.0f, 1.0f), 1.6f);
    const float threshold = mix(1.0f, 0.0f, coverage);
    return smoothstep(threshold - 0.05f, threshold + 0.05f, density);
}

// Distance from the camera along a view ray to the analytic cloud shell.
// Returns a negative value when the ray misses the shell ahead of the camera.
float vice_cloud_shell_hit(float3 view_direction, constant SkyFrame& frame) {
    const float cloud_height = frame.cloud_layer_parameters.z;
    if (frame.cloud_planet_parameters.x > 0.5) {
        const float radius = max(frame.cloud_planet_center.w, 100000.0);
        const float3 centre = frame.cloud_planet_center.xyz;
        const float shell_radius = radius + cloud_height;
        const float camera_radius = length(centre);
        const float b = dot(view_direction, centre);
        const float c = dot(centre, centre) - shell_radius * shell_radius;
        const float discriminant = b * b - c;
        if (discriminant < 0.0) return -1.0;
        const float root = sqrt(discriminant);
        if (camera_radius < shell_radius) {
            // Below the shell, rays pointing down into the planet miss it.
            if (dot(view_direction, -centre) <= 0.0f) return -1.0f;
            return b + root;
        }
        const float near_root = b - root;
        return near_root > 0.0 ? near_root : -1.0;
    }
    const float camera_height = frame.cloud_camera_height.x;
    if (camera_height >= cloud_height || view_direction.y <= 0.035) return -1.0;
    return (cloud_height - camera_height) / view_direction.y;
}

float3 vice_apply_cloud_layer(float3 radiance, float3 view_direction, constant SkyFrame& frame) {
    if (frame.cloud_layer_parameters.y <= 0.001f) return radiance;
    const float distance_to_layer = vice_cloud_shell_hit(view_direction, frame);
    if (distance_to_layer <= 0.0f || distance_to_layer > 180000.0f) return radiance;
    const float2 camera_xz = frame.cloud_animation.zw;
    const float2 sample_xz = camera_xz + view_direction.xz * distance_to_layer +
        frame.cloud_animation.xy;
    const float density = vice_cloud_density(sample_xz, frame);
    const float opacity = clamp(density * frame.cloud_layer_parameters.y, 0.0f, 1.0f);
    const float sun_height = clamp(frame.sun_direction_mie.y * 1.5f + 0.12f, 0.0f, 1.0f);
    const float3 cloud_color = mix(
        float3(0.22f, 0.24f, 0.28f), float3(0.94f, 0.95f, 0.97f), sun_height
    );
    return mix(radiance, cloud_color, opacity);
}

float3 vice_sky_radiance(float3 view_direction, constant SkyFrame& frame) {
    view_direction = normalize(view_direction);
    const float3 sun_direction = normalize(frame.sun_direction_mie.xyz);
    const float3 sun_color = max(frame.sun_color_intensity.rgb, float3(0.0));
    const float sun_intensity = max(frame.sun_color_intensity.w, 0.0f);
    const float rayleigh_strength = max(frame.camera_up_rayleigh.w, 0.0f);
    const float mie_strength = max(frame.sun_direction_mie.w, 0.0f);
    const float g = clamp(frame.atmosphere_parameters.x, 0.0f, 0.98f);
    const float sun_radius = max(frame.atmosphere_parameters.y, 0.0001f);
    const float horizon_falloff = max(frame.atmosphere_parameters.w, 0.01f);

    const float mu = clamp(dot(view_direction, sun_direction), -1.0f, 1.0f);
    const float rayleigh_phase = (3.0f / (16.0f * VICE_PI)) * (1.0f + mu * mu);
    const float mie_denominator = max(1.0f + g * g - 2.0f * g * mu, 0.0001f);
    const float mie_phase = ((1.0f - g * g) / (4.0f * VICE_PI)) /
        pow(mie_denominator, 1.5f);

    const float altitude = max(view_direction.y, 0.0f);
    const float air_mass = 1.0f / max(0.10f + altitude * 0.90f, 0.10f);
    const float3 beta_rayleigh = float3(0.0058f, 0.0135f, 0.0331f) * rayleigh_strength;
    const float3 beta_mie = float3(0.021f) * mie_strength;
    const float3 extinction = exp(-(beta_rayleigh + beta_mie) * air_mass * 1.35f);
    const float3 phase_scatter = beta_rayleigh * rayleigh_phase + beta_mie * mie_phase;
    const float atmosphere_density = clamp(frame.background_parameters.z, 0.0f, 1.0f);
    const float horizon_dip_sine = max(frame.background_parameters.w, 0.0f);
    const float solar_horizon_visibility = smoothstep(
        -0.12f, 0.04f, sun_direction.y + horizon_dip_sine
    );
    float3 sky = sun_color * sun_intensity * phase_scatter * air_mass * 24.0f;
    sky *= (0.35f + 0.65f * (1.0f - extinction)) * atmosphere_density * solar_horizon_visibility;

    const float horizon = exp(-altitude / horizon_falloff);
    sky += sun_color * sun_intensity * horizon * float3(0.018f, 0.011f, 0.006f) *
        atmosphere_density * solar_horizon_visibility;

    const float disk_inner = cos(sun_radius * 0.55f);
    const float disk_outer = cos(sun_radius * 2.2f);
    const float sun_disk = smoothstep(disk_outer, disk_inner, mu);
    sky += sun_color * sun_intensity * sun_disk * 7.5f;

    const float sun_height = clamp(sun_direction.y * 0.5f + 0.5f, 0.0f, 1.0f);
    const float3 ground = max(frame.ground_albedo.rgb, float3(0.0f)) *
        sun_color * (0.12f + sun_intensity * 0.07f * sun_height) * solar_horizon_visibility;
    const float sky_weight = smoothstep(
        -horizon_dip_sine - 0.08f,
        -horizon_dip_sine + 0.025f,
        view_direction.y
    );
    float3 radiance = mix(ground, sky, sky_weight);
    radiance += vice_moon_radiance(view_direction, frame) * sky_weight;
    if (frame.celestial_parameters.y > 0.001f) {
        radiance += vice_procedural_stars(view_direction, frame) *
            clamp(frame.celestial_parameters.y, 0.0f, 1.0f) * sky_weight;
    }
    radiance = vice_apply_cloud_layer(radiance, view_direction, frame);
    return max(radiance, float3(0.0f));
}

float3 vice_sky_view_direction(SkyVertexOut input, constant SkyFrame& frame) {
    const float2 centered = float2(input.uv.x * 2.0f - 1.0f, 1.0f - input.uv.y * 2.0f);
    const float tan_half_fov = frame.camera_forward_tan_half_fov.w;
    const float aspect = frame.camera_right_aspect.w;
    return normalize(
        frame.camera_forward_tan_half_fov.xyz +
        frame.camera_right_aspect.xyz * (centered.x * aspect * tan_half_fov) +
        frame.camera_up_rayleigh.xyz * (centered.y * tan_half_fov)
    );
}

float3 vice_sky_composite_cloud_volume(
    float3 radiance, float2 pixel_position,
    constant SkyFrame& frame, texture2d<float> cloud_volume_texture
) {
    if (frame.cloud_volume_parameters.x < 0.5f) return radiance;
    const float4 cloud = cloud_volume_texture.read(uint2(pixel_position));
    return radiance * (1.0f - clamp(cloud.a, 0.0f, 1.0f)) + max(cloud.rgb, float3(0.0f));
}

fragment float4 vice_runtime_sky_fs(
    SkyVertexOut input [[stage_in]],
    constant SkyFrame& frame [[buffer(0)]],
    texture2d<float> cloud_volume_texture [[texture(1)]]) {
    const float3 radiance = vice_sky_radiance(vice_sky_view_direction(input, frame), frame);
    return float4(vice_sky_composite_cloud_volume(
        radiance, input.position.xy, frame, cloud_volume_texture
    ), 1.0f);
}

fragment float4 vice_runtime_panorama_fs(
    SkyVertexOut input [[stage_in]],
    constant SkyFrame& frame [[buffer(0)]],
    texture2d<float> sky_panorama [[texture(0)]],
    texture2d<float> cloud_volume_texture [[texture(1)]],
    sampler sky_sampler [[sampler(0)]]) {
    const float3 direction = vice_sky_view_direction(input, frame);
    const float longitude = atan2(direction.z, direction.x) + frame.background_parameters.x;
    const float latitude = acos(clamp(direction.y, -1.0f, 1.0f));
    const float2 uv = float2(fract(longitude / (2.0f * VICE_PI) + .5f), latitude / VICE_PI);
    const float3 radiance =
        sky_panorama.sample(sky_sampler, uv, level(0.0f)).rgb * frame.background_parameters.y;
    return float4(vice_sky_composite_cloud_volume(
        radiance, input.position.xy, frame, cloud_volume_texture
    ), 1.0f);
}
)";

} // namespace vice::runtime::detail
