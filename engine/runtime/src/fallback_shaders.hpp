#pragma once
#include <vice/render/rhi.hpp>
#include <array>
#include <string_view>
namespace vice::runtime::detail {
inline constexpr std::array fallback_fragment_resources{
    render::ShaderResourceBindingDesc{.register_class=render::ShaderRegisterClass::constant_buffer, .binding=0, .space=0, .count=1, .unbounded=false},
    render::ShaderResourceBindingDesc{.register_class=render::ShaderRegisterClass::shader_resource, .binding=3, .space=0, .count=1, .unbounded=false},
    render::ShaderResourceBindingDesc{.register_class=render::ShaderRegisterClass::shader_resource, .binding=4, .space=0, .count=1, .unbounded=false},
    render::ShaderResourceBindingDesc{.register_class=render::ShaderRegisterClass::shader_resource, .binding=5, .space=0, .count=1, .unbounded=false},
    render::ShaderResourceBindingDesc{.register_class=render::ShaderRegisterClass::shader_resource, .binding=6, .space=0, .count=1, .unbounded=false},
    render::ShaderResourceBindingDesc{.register_class=render::ShaderRegisterClass::sampler, .binding=1, .space=0, .count=1, .unbounded=false},
};
inline constexpr auto fallback_environment_fragment_resources = [] {
    std::array<render::ShaderResourceBindingDesc, fallback_fragment_resources.size() + 8> bindings{};
    for (std::size_t i = 0; i < fallback_fragment_resources.size(); ++i) bindings[i] = fallback_fragment_resources[i];
    bindings[fallback_fragment_resources.size()] = {.register_class=render::ShaderRegisterClass::shader_resource,.binding=7,.space=0,.count=1,.unbounded=false};
    bindings[fallback_fragment_resources.size() + 1] = {.register_class=render::ShaderRegisterClass::shader_resource,.binding=8,.space=0,.count=1,.unbounded=false};
    bindings[fallback_fragment_resources.size() + 2] = {.register_class=render::ShaderRegisterClass::shader_resource,.binding=9,.space=0,.count=1,.unbounded=false};
    bindings[fallback_fragment_resources.size() + 3] = {.register_class=render::ShaderRegisterClass::shader_resource,.binding=10,.space=0,.count=1,.unbounded=false};
    bindings[fallback_fragment_resources.size() + 4] = {.register_class=render::ShaderRegisterClass::shader_resource,.binding=11,.space=0,.count=1,.unbounded=false};
    bindings[fallback_fragment_resources.size() + 5] = {.register_class=render::ShaderRegisterClass::shader_resource,.binding=12,.space=0,.count=1,.unbounded=false};
    bindings[fallback_fragment_resources.size() + 6] = {.register_class=render::ShaderRegisterClass::shader_resource,.binding=13,.space=0,.count=1,.unbounded=false};
    bindings.back() = {.register_class=render::ShaderRegisterClass::sampler,.binding=2,.space=0,.count=1,.unbounded=false};
    return bindings;
}();
inline constexpr std::string_view fallback_hlsl_source=R"(
#pragma pack_matrix(column_major)
static const float VICE_PI = 3.14159265358979323846;
static const float VICE_DEFAULT_ROUGHNESS = 0.5;
static const float3 VICE_DEFAULT_F0 = float3(0.04, 0.04, 0.04);
struct Light { float4 position_or_direction; float4 color_intensity; float4 parameters; };
cbuffer SceneFrame : register(b0) {
    column_major float4x4 view_projection;
    float4 camera_position;
    float4 light_metadata;
    Light lights[8];
    column_major float4x4 shadow_matrices[4];
    float4 shadow_metadata;
    float4 shadow_splits;
    float4 camera_forward;
    float4 environment_metadata;
    float4 cloud_shadow_parameters;
    float4 cloud_shadow_animation;
    float4 cloud_shadow_camera;
    float4 weather_layer_parameters[5];
    float4 weather_layer_shape[5];
    float4 weather_layer_origin[5];
    float4 weather_environment_parameters;
    float4 weather_planet_center;
    // xyz: camera global position. Fallback receivers are shaded in global
    // space, so the shader converts them to camera-relative positions.
    float4 weather_camera_global;
};
StructuredBuffer<float4x4> instance_models : register(t1);
StructuredBuffer<uint> compacted_instance_indices : register(t2);
Texture2D<float> shadow0 : register(t3);
Texture2D<float> shadow1 : register(t4);
Texture2D<float> shadow2 : register(t5);
Texture2D<float> shadow3 : register(t6);
SamplerState shadow_sampler : register(s1);
Texture2D<float4> fallback_environment_irradiance : register(t7);
Texture2D<float4> fallback_environment_specular : register(t8);
Texture2D<float4> fallback_environment_brdf : register(t9);
Texture2D<float4> screen_space_reflection_radiance : register(t10);
Texture2D<float4> fallback_atmosphere_transmittance : register(t11);
Texture2D<float4> fallback_atmosphere_multiscatter : register(t12);
Texture2D<float4> fallback_cloud_volume : register(t13);
SamplerState fallback_environment_sampler : register(s2);
struct VertexIn { float3 position : POSITION0; float3 color : COLOR0; float3 normal : NORMAL0; };
struct VertexOut { float4 position : SV_Position; float3 color : COLOR0; float3 normal : TEXCOORD0; float3 world : TEXCOORD1; };
VertexOut vice_runtime_mesh_vs(VertexIn input, uint instance_id : SV_InstanceID) {
    VertexOut output;
    float4x4 m = instance_models[compacted_instance_indices[instance_id]];
    // Cofactor basis gives the inverse transpose up to determinant magnitude.
    float3 a = float3(m[0][0],m[1][0],m[2][0]);
    float3 b = float3(m[0][1],m[1][1],m[2][1]);
    float3 c = float3(m[0][2],m[1][2],m[2][2]);
    float determinant = dot(a,cross(b,c));
    float3 n = input.normal.x*cross(b,c)+input.normal.y*cross(c,a)+input.normal.z*cross(a,b);
    output.normal = normalize(n * (determinant < 0 ? -1.0 : 1.0));
    // Keep the full world float4, matching the production depth shader.
    const float4 world_position = mul(m, float4(input.position, 1.0));
    output.position = mul(view_projection, world_position);
    output.world = world_position.xyz;
    output.color = input.color;
    return output;
}
float shadow_depth(uint cascade, float2 uv) {
    if(cascade==0) return shadow0.SampleLevel(shadow_sampler,uv,0);
    if(cascade==1) return shadow1.SampleLevel(shadow_sampler,uv,0);
    if(cascade==2) return shadow2.SampleLevel(shadow_sampler,uv,0);
    return shadow3.SampleLevel(shadow_sampler,uv,0);
}
float visibility(float3 world, float ndotl, float3 world_normal) {
    if(shadow_metadata.x < 0.5) return 1;
    float depth = dot(world-camera_position.xyz,camera_forward.xyz);
    uint cascade = depth > shadow_splits.x ? (depth > shadow_splits.y ? (depth > shadow_splits.z ? 3 : 2) : 1) : 0;
    if(depth > shadow_splits.w) return 1;
    float4 clip = mul(shadow_matrices[cascade],float4(world,1));
    float3 p = clip.xyz / clip.w;
    float2 uv = float2(p.x*.5+.5,.5-p.y*.5);
    if(any(uv<0)||any(uv>1)||p.z<0||p.z>1) return 1;
    // World-space receiver bias: a fixed normalized bias spans 0.55-3.8 m
    // across the cascade depth ranges and erases shadows of 1-2 m objects.
    const float3 depth_axis = shadow_matrices[cascade][2].xyz;
    const float depth_per_metre = max(length(depth_axis), 0.000001);
    const float3 x_axis = shadow_matrices[cascade][0].xyz;
    const float texel_metres = 2.0 * shadow_metadata.z / max(length(x_axis), 0.000001);
    const float bias = depth_per_metre * max(0.015, 0.75 * texel_metres);
    // Compare each tap on the receiver plane, like the GPU PBR path. Without
    // this the ground's depth slope across the 3x3 kernel exceeds the small
    // world-space bias and lit ground self-shadows on part of the taps.
    const float3 normal = normalize(world_normal);
    const float n_depth = dot(normal, depth_axis / depth_per_metre);
    const float safe_depth = n_depth < 0.0 ? min(n_depth, -0.25) : max(n_depth, 0.25);
    const float3 y_axis = shadow_matrices[cascade][1].xyz;
    const float2 depth_per_uv = (-2.0 * depth_per_metre / safe_depth) *
        float2(dot(normal, x_axis) / max(dot(x_axis, x_axis), 1e-12),
              -dot(normal, y_axis) / max(dot(y_axis, y_axis), 1e-12));
    float result=0;
    for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x) {
        const float2 offset = float2(x,y)*shadow_metadata.z;
        result += p.z + dot(depth_per_uv, offset) - bias <= shadow_depth(cascade,uv+offset) ? 1.0 : 0.0;
    }
    return result/9.0;
}
float2 vice_environment_uv(float3 direction, float rotation_radians) {
    direction = normalize(direction);
    const float longitude = atan2(direction.z, direction.x) + rotation_radians;
    const float latitude = acos(clamp(direction.y, -1.0, 1.0));
    return float2(frac(longitude / (2.0 * VICE_PI) + 0.5), latitude / VICE_PI);
}
float distribution_ggx(float3 normal, float3 half_vector, float alpha) {
    const float normal_half = saturate(dot(normal, half_vector));
    const float cosine_squared = normal_half * normal_half;
    const float denominator = (1.0 - cosine_squared) + (alpha * alpha) * cosine_squared;
    const float peak = alpha / max(denominator, 1e-8);
    return (peak * peak) / VICE_PI;
}
float visibility_smith_ggx(float normal_view, float normal_light, float alpha) {
    const float alpha_squared = alpha * alpha;
    const float view_term = normal_light * sqrt(lerp(normal_view * normal_view, 1.0, alpha_squared));
    const float light_term = normal_view * sqrt(lerp(normal_light * normal_light, 1.0, alpha_squared));
    return 0.5 / max(view_term + light_term, 1e-5);
}
float3 fresnel_schlick(float cosine, float3 f0) {
    return f0 + (1.0 - f0) * pow(1.0 - saturate(cosine), 5.0);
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
    const float2 p = world_xz * max(cloud_shadow_parameters.w, 0.000001);
    const float n0 = vice_cloud_value_noise(p);
    const float n1 = vice_cloud_value_noise(p * 2.0 + float2(19.7, -11.3));
    const float n2 = vice_cloud_value_noise(p * 4.0 + float2(-7.1, 31.9));
    const float density = n0 * 0.58 + n1 * 0.29 + n2 * 0.13;
    const float coverage = pow(saturate(cloud_shadow_parameters.x), 1.6);
    const float threshold = lerp(1.0, 0.0, coverage);
    return smoothstep(threshold - 0.05, threshold + 0.05, density);
}

float vice_weather_cloud_hash3(float3 p) {
    p = p - floor(p / 32.0) * 32.0;
    float3 q = frac(p * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return frac((q.x + q.y) * q.z);
}

float vice_weather_cloud_noise3(float3 p) {
    const float3 cell = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    const float c000 = vice_weather_cloud_hash3(cell);
    const float c100 = vice_weather_cloud_hash3(cell + float3(1.0, 0.0, 0.0));
    const float c010 = vice_weather_cloud_hash3(cell + float3(0.0, 1.0, 0.0));
    const float c110 = vice_weather_cloud_hash3(cell + float3(1.0, 1.0, 0.0));
    const float c001 = vice_weather_cloud_hash3(cell + float3(0.0, 0.0, 1.0));
    const float c101 = vice_weather_cloud_hash3(cell + float3(1.0, 0.0, 1.0));
    const float c011 = vice_weather_cloud_hash3(cell + float3(0.0, 1.0, 1.0));
    const float c111 = vice_weather_cloud_hash3(cell + float3(1.0, 1.0, 1.0));
    return lerp(
        lerp(lerp(c000, c100, f.x), lerp(c010, c110, f.x), f.y),
        lerp(lerp(c001, c101, f.x), lerp(c011, c111, f.x), f.y),
        f.z
    );
}

float vice_weather_cloud_vertical_profile(float height, uint type) {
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

// Altitude of a camera-relative position above the planet surface. With a
// planet body this is radial from the planet centre; otherwise global +Y is up.
float vice_weather_altitude_at(float3 relative_position) {
    const float radius = max(weather_environment_parameters.w, 100000.0);
    if (weather_planet_center.w > 0.5) {
        return length(relative_position - weather_planet_center.xyz) - radius;
    }
    return relative_position.y + cloud_shadow_camera.x +
        dot(relative_position.xz, relative_position.xz) / (2.0 * radius);
}

float3 vice_weather_local_up(float3 relative_position) {
    if (weather_planet_center.w > 0.5) {
        const float3 radial = relative_position - weather_planet_center.xyz;
        const float radial_length = length(radial);
        return radial_length > 0.001 ? radial / radial_length : float3(0.0, 1.0, 0.0);
    }
    return float3(0.0, 1.0, 0.0);
}

// Distances from `origin` (camera-relative) along `direction` where the cloud
// altitude equals `altitude`. Returns sorted roots and their count.
int vice_weather_shell_roots(
    float3 origin, float3 direction, float altitude, out float first, out float second
) {
    const float radius = max(weather_environment_parameters.w, 100000.0);
    first = -1.0;
    second = -1.0;
    if (weather_planet_center.w > 0.5) {
        const float3 centre = weather_planet_center.xyz - origin;
        const float shell_radius = radius + altitude;
        const float b = dot(direction, centre);
        const float c = dot(centre, centre) - shell_radius * shell_radius;
        const float discriminant = b * b - c;
        if (discriminant < 0.0) return 0;
        const float root = sqrt(discriminant);
        first = b - root;
        second = b + root;
        return 2;
    }
    const float curvature = (1.0 - direction.y * direction.y) / (2.0 * radius);
    const float offset = origin.y + cloud_shadow_camera.x - altitude;
    if (curvature < 1.0e-9) {
        if (abs(direction.y) < 1.0e-6) return 0;
        first = -offset / direction.y;
        return 1;
    }
    const float discriminant = direction.y * direction.y - 4.0 * curvature * offset;
    if (discriminant < 0.0) return 0;
    const float root = sqrt(discriminant);
    const float r0 = (-direction.y - root) / (2.0 * curvature);
    const float r1 = (-direction.y + root) / (2.0 * curvature);
    first = min(r0, r1);
    second = max(r0, r1);
    return 2;
}

float vice_weather_cloud_density(float3 relative_position, float receiver_height, uint layer_index) {
    const float4 parameters = weather_layer_parameters[layer_index];
    const float4 shape = weather_layer_shape[layer_index];
    const float coverage = saturate(parameters.x);
    const float density = saturate(parameters.y);
    if (coverage <= 0.0001 || density <= 0.0001 ||
        receiver_height < parameters.z || receiver_height > parameters.w) return 0.0;
    const float normalized_height = saturate(
        (receiver_height - parameters.z) / max(parameters.w - parameters.z, 1.0)
    );
    const float feature = max(shape.x, 50.0);
    const float3 p = (relative_position + weather_layer_origin[layer_index].xyz) / feature;
    float coverage_mask = 1.0;
    if (coverage < 0.999) {
        const float base_shape = vice_weather_cloud_noise3(p * 0.72 + float3(7.1, 19.3, 2.7));
        const float erosion = vice_weather_cloud_noise3(p * 4.2 + float3(11.3, 47.1, 29.7));
        const float shape_value = saturate(base_shape * 0.78 - erosion * 0.22);
        const float threshold = 1.0 - pow(coverage, 1.6);
        coverage_mask = smoothstep(threshold - 0.16, threshold + 0.14, shape_value);
    }
    const float type_profile = vice_weather_cloud_vertical_profile(
        normalized_height, (uint)clamp(shape.y, 0.0, 4.0)
    );
    return coverage_mask * type_profile * density;
}

// Cloud shadow along the sun ray from a camera-relative receiver. Works for
// receivers below, inside or above a layer.
float vice_weather_cloud_shadow_visibility(float3 world_position, float3 sun_direction) {
    const float3 local_up = vice_weather_local_up(world_position);
    if (dot(sun_direction, local_up) <= 0.025) return 1.0;
    const float receiver_height = vice_weather_altitude_at(world_position);
    float optical_depth = 0.0;
    [unroll] for (uint layer = 0u; layer < 5u; ++layer) {
        const float4 parameters = weather_layer_parameters[layer];
        if (parameters.x <= 0.0001 || parameters.y <= 0.0001) continue;
        if (receiver_height >= parameters.w) continue;
        float b0, b1, t0, t1;
        const int base_count = vice_weather_shell_roots(
            world_position, sun_direction, parameters.z, b0, b1
        );
        const int top_count = vice_weather_shell_roots(
            world_position, sun_direction, parameters.w, t0, t1
        );
        float start = 0.0;
        if (receiver_height < parameters.z) {
            start = -1.0;
            if (base_count > 0 && b0 > 0.0) start = b0;
            else if (base_count > 1 && b1 > 0.0) start = b1;
            if (start < 0.0) continue;
        }
        float end = 1.0e30;
        if (base_count > 0 && b0 > start + 0.01) end = min(end, b0);
        if (base_count > 1 && b1 > start + 0.01) end = min(end, b1);
        if (top_count > 0 && t0 > start + 0.01) end = min(end, t0);
        if (top_count > 1 && t1 > start + 0.01) end = min(end, t1);
        if (end > 1.0e29 || end <= start) continue;
        const float layer_length = end - start;
        // Two samples per layer keep thick layers stable.
        [unroll] for (int tap = 0; tap < 2; ++tap) {
            const float distance = start + layer_length * (tap == 0 ? 0.3 : 0.7);
            const float3 sample_position = world_position + sun_direction * distance;
            optical_depth += vice_weather_cloud_density(
                sample_position, vice_weather_altitude_at(sample_position), layer
            ) * layer_length * 0.00045;
        }
        if (optical_depth > 12.0) break;
    }
    return exp(-min(optical_depth, 80.0));
}

float vice_cloud_shadow_visibility(float3 world_position, float3 sun_direction) {
    if (cloud_shadow_camera.z >= 0.5) {
        return vice_weather_cloud_shadow_visibility(world_position, sun_direction);
    }
    if (cloud_shadow_camera.y < 0.5 || cloud_shadow_parameters.y <= 0.001) return 1.0;
    const float3 local_up = vice_weather_local_up(world_position);
    if (dot(sun_direction, local_up) <= 0.04) return 1.0;
    const float receiver_height = vice_weather_altitude_at(world_position);
    const float cloud_height = cloud_shadow_parameters.z;
    if (receiver_height >= cloud_height) return 1.0;
    float ray_distance = (cloud_height - receiver_height) / sun_direction.y;
    if (weather_planet_center.w > 0.5) {
        float s0, s1;
        const int hits = vice_weather_shell_roots(
            world_position, sun_direction, cloud_height, s0, s1
        );
        ray_distance = -1.0;
        if (hits > 0 && s0 > 0.0) ray_distance = s0;
        else if (hits > 1 && s1 > 0.0) ray_distance = s1;
    }
    if (ray_distance <= 0.0 || ray_distance > 180000.0) return 1.0;
    const float2 cloud_xz = world_position.xz + cloud_shadow_animation.zw +
        sun_direction.xz * ray_distance + cloud_shadow_animation.xy;
    const float density = vice_cloud_density(cloud_xz);
    return saturate(1.0 - density * saturate(cloud_shadow_parameters.y));
}

float3 vice_fallback_atmosphere_lut_sample(
    Texture2D<float4> lut, float altitude_m, float zenith_mu
) {
    uint width, height;
    lut.GetDimensions(width, height);
    const float2 p = float2(saturate(zenith_mu * 0.5 + 0.5), saturate(altitude_m / 80000.0)) *
        float2(max(width, 1u) - 1u, max(height, 1u) - 1u);
    const int2 a = int2(floor(p));
    const int2 b = min(a + 1, int2(max((int)width - 1, 0), max((int)height - 1, 0)));
    const float2 f = frac(p);
    return lerp(lerp(lut.Load(int3(a, 0)).rgb, lut.Load(int3(b.x, a.y, 0)).rgb, f.x),
        lerp(lut.Load(int3(a.x, b.y, 0)).rgb, lut.Load(int3(b, 0)).rgb, f.x), f.y);
}

float4 vice_runtime_mesh_fs(VertexOut input) : SV_Target0 {
    float3 n=normalize(input.normal);
    float3 v=normalize(camera_position.xyz-input.world);
    float3 albedo=input.color;
    float roughness=VICE_DEFAULT_ROUGHNESS;
    float metallic=0.0;
    float3 f0=VICE_DEFAULT_F0;
    float normal_view=saturate(dot(n,v));
    float3 direct_diffuse=0;
    float3 direct_specular=0;
    float directional_visibility=1;
    for(uint i=0;i<(uint)light_metadata.x;++i) {
        float3 l=-lights[i].position_or_direction.xyz;
        float attenuation=1;
        if(lights[i].position_or_direction.w > .5) {
            l=lights[i].position_or_direction.xyz-input.world;
            float d2=max(dot(l,l),.01);
            float range=max(lights[i].parameters.x,.001);
            float window=saturate(1.0-d2/(range*range));
            attenuation=window*window/d2;
        }
        float3 light_dir=normalize(l);
        float ndotl=saturate(dot(n,light_dir));
        float shadow=(shadow_metadata.x>.5 && i==(uint)shadow_metadata.y) ? visibility(input.world,ndotl,input.normal) : 1;
        if(shadow_metadata.x>.5 && i==(uint)shadow_metadata.y) directional_visibility=shadow;
        if(lights[i].position_or_direction.w < .5) {
            shadow *= vice_cloud_shadow_visibility(
                input.world - weather_camera_global.xyz, normalize(-lights[i].position_or_direction.xyz));
        }
        if(ndotl<=0 || attenuation<=0) continue;
        float3 radiance=lights[i].color_intensity.rgb * lights[i].color_intensity.a * attenuation;
        float3 h=normalize(v+light_dir);
        float clamped_roughness=clamp(roughness,0.04,1.0);
        float alpha=clamped_roughness*clamped_roughness;
        float3 fresnel=fresnel_schlick(saturate(dot(h,v)), f0);
        float3 specular=distribution_ggx(n,h,alpha)*visibility_smith_ggx(normal_view,ndotl,alpha)*fresnel;
        float3 kd=(1.0-fresnel)*(1.0-metallic);
        direct_diffuse += kd*albedo*radiance*ndotl*shadow/VICE_PI;
        direct_specular += specular*radiance*ndotl*shadow;
    }
    float3 irradiance=fallback_environment_irradiance.SampleLevel(
        fallback_environment_sampler, vice_environment_uv(n, environment_metadata.y), 0).rgb *
        (environment_metadata.x / VICE_PI);
    float3 kd_env=(1.0-f0)*(1.0-metallic);
    float3 diffuse_environment=kd_env*albedo*irradiance*environment_metadata.w;
    float3 reflection=reflect(-v,n);
    float3 prefiltered=fallback_environment_specular.SampleLevel(
        fallback_environment_sampler, vice_environment_uv(reflection, environment_metadata.y),
        saturate(roughness)*environment_metadata.z).rgb * environment_metadata.x;
    float2 brdf=fallback_environment_brdf.SampleLevel(
        fallback_environment_sampler, float2(saturate(normal_view), saturate(roughness)), 0).rg;
    float3 specular_environment=prefiltered*(f0*brdf.x+brdf.y)*environment_metadata.w;
    const float4 ssr = screen_space_reflection_radiance.Load(int3(int2(input.position.xy), 0));
    const float ssr_fade = 1.0 - smoothstep(0.28, 0.48, roughness);
    if (ssr.a > 0.0 && ssr_fade > 0.0) {
        specular_environment = lerp(specular_environment, max(ssr.rgb, 0.0) * (f0 * brdf.x + brdf.y) * environment_metadata.w, saturate(ssr.a) * ssr_fade);
    }
    uint view=uint(light_metadata.w);
    if(view==1) return float4(albedo,1);
    if(view==2) return float4(n,1);
    if(view==3) return float4(roughness,metallic,1,1);
    if(view==4) return float4(direct_diffuse,1);
    if(view==5) return float4(direct_specular,1);
    if(view==6) return float4(directional_visibility,directional_visibility,directional_visibility,1);
    if(view==7||view==13) return float4(0,0,0,1);
    if(view==8||view==12) return float4(diffuse_environment,1);
    if(view==9) return float4(1,1,1,1);
    if(view==10) return float4(specular_environment,1);
    if(view==11) return float4(input.position.zzz,1);
    float3 surface = direct_diffuse+direct_specular+diffuse_environment+specular_environment;
    const float3 camera_relative = input.world - camera_position.xyz;
    const float distance_to_camera = length(camera_relative);
    const float density = max(light_metadata.y, 0.0);
    if (density > 0.0 && distance_to_camera > 0.0001 &&
        weather_planet_center.w < 0.5) {
        const float falloff = max(light_metadata.z, 0.0);
        float optical = density * distance_to_camera;
        if (falloff > 0.000001) {
            const float scaled = falloff * (input.world.y - camera_position.y);
            optical = abs(scaled) < 0.0001
                ? density * exp(-falloff * camera_position.y) * distance_to_camera
                : density * exp(-falloff * camera_position.y) * (1.0 - exp(-scaled)) / scaled * distance_to_camera;
        }
        const float transmittance = exp(-optical);
        const float3 view_direction = normalize(camera_relative);
        float3 sun_direction = float3(0.431934, 0.863868, 0.259161);
        float3 sun_color = float3(1.0, 0.952381, 0.880952);
        float sun_intensity = 0.0;
        for (uint i = 0; i < (uint)light_metadata.x; ++i) {
            if (lights[i].position_or_direction.w < 0.5) {
                sun_direction = normalize(-lights[i].position_or_direction.xyz);
                sun_color = max(lights[i].color_intensity.rgb, 0.0);
                sun_intensity = max(lights[i].color_intensity.a, 0.0);
                break;
            }
        }
        const float mu = saturate(dot(view_direction, sun_direction));
        const float mie = pow(mu, 8.0);
        const float3 aerial = sun_color * sun_intensity * (0.035 + 0.055 * mie) * float3(0.72, 0.80, 0.95);
        surface = surface * transmittance + aerial * (1.0 - transmittance);
    }
    if (weather_planet_center.w > 0.5 && distance_to_camera > 0.0001) {
        const float radius = max(weather_environment_parameters.w, 100000.0);
        const float camera_altitude = max(length(weather_planet_center.xyz) - radius, 0.0);
        const float3 point_from_centre = camera_relative - weather_planet_center.xyz;
        const float point_altitude = max(length(point_from_centre) - radius, 0.0);
        const float3 ray = normalize(camera_relative);
        const float3 camera_up = normalize(-weather_planet_center.xyz);
        const float3 local_up = normalize(point_from_centre);
        const float turbidity = clamp((1.0 + 7.0 * saturate(weather_environment_parameters.y)) / 2.0, 0.25, 8.0);
        float3 sun_direction = float3(0.431934, 0.863868, 0.259161);
        float3 sun_color = float3(1.0, 0.952381, 0.880952);
        float sun_intensity = 0.0;
        for (uint i = 0; i < (uint)light_metadata.x; ++i) {
            if (lights[i].position_or_direction.w < 0.5) {
                sun_direction = normalize(-lights[i].position_or_direction.xyz);
                sun_color = max(lights[i].color_intensity.rgb, 0.0);
                sun_intensity = max(lights[i].color_intensity.a, 0.0);
                break;
            }
        }
        if (cloud_shadow_camera.w >= 0.5) {
            const float3 from_camera = vice_fallback_atmosphere_lut_sample(
                fallback_atmosphere_transmittance, camera_altitude, dot(ray, camera_up));
            const float3 to_point = vice_fallback_atmosphere_lut_sample(
                fallback_atmosphere_transmittance, point_altitude, dot(ray, local_up));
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
            const float rayleigh_phase = (3.0 / (16.0 * VICE_PI)) * (1.0 + mu * mu);
            const float mie_g = 0.76;
            const float mie_denominator = max(1.0 + mie_g * mie_g - 2.0 * mie_g * mu, 0.0001);
            const float mie_phase = ((1.0 - mie_g * mie_g) / (4.0 * VICE_PI)) /
                pow(mie_denominator, 1.5);
            const float3 single_scattering = (beta_rayleigh * rayleigh_phase +
                beta_mie * mie_phase) / max(extinction, float3(1.0e-8, 1.0e-8, 1.0e-8));
            const float solar_visibility = smoothstep(-0.06, 0.025, dot(sun_direction, local_up));
            const float3 multiple = vice_fallback_atmosphere_lut_sample(
                fallback_atmosphere_multiscatter, camera_altitude, dot(sun_direction, camera_up));
            const float3 in_scattering =
                single_scattering * sun_color * sun_intensity *
                    (1.0 - air_transmittance) * solar_visibility +
                multiple * sun_color * (1.0 - air_transmittance) * sun_intensity * solar_visibility;
            surface = surface * air_transmittance + in_scattering;
        } else {
            // Low tier remains analytic and does not allocate or sample LUTs.
            const float mean_altitude = max(0.5 * (camera_altitude + point_altitude), 0.0);
            const float rayleigh_density = exp(-mean_altitude / 8500.0);
            const float mie_density = exp(-mean_altitude / 1200.0) * turbidity;
            const float ozone_delta = (mean_altitude - 25000.0) / 15000.0;
            const float ozone_density = exp(-0.5 * ozone_delta * ozone_delta);
            const float3 beta_rayleigh = float3(5.8e-6, 1.35e-5, 3.31e-5) * rayleigh_density;
            const float3 beta_mie = float3(2.1e-5, 2.1e-5, 2.1e-5) * mie_density;
            const float3 beta_ozone = float3(0.72, 1.0, 0.18) * (6.5e-7 * ozone_density);
            const float3 extinction = beta_rayleigh + beta_mie + beta_ozone;
            const float3 air_transmittance = exp(-min(extinction * distance_to_camera, 80.0));
            const float mu = clamp(dot(ray, sun_direction), -1.0, 1.0);
            const float rayleigh_phase = (3.0 / (16.0 * VICE_PI)) * (1.0 + mu * mu);
            const float mie_g = 0.76;
            const float mie_denominator = max(1.0 + mie_g * mie_g - 2.0 * mie_g * mu, 0.0001);
            const float mie_phase = ((1.0 - mie_g * mie_g) / (4.0 * VICE_PI)) /
                pow(mie_denominator, 1.5);
            const float3 scattering = beta_rayleigh * rayleigh_phase + beta_mie * mie_phase;
            const float3 source = sun_color * sun_intensity * scattering /
                max(extinction, float3(1.0e-8, 1.0e-8, 1.0e-8));
            const float solar_visibility = smoothstep(-0.06, 0.025, dot(sun_direction, local_up));
            surface = surface * air_transmittance +
                source * (1.0 - air_transmittance) * solar_visibility;
        }
    }
    if (cloud_shadow_camera.z >= 0.5) {
        uint cloud_width = 1u;
        uint cloud_height = 1u;
        fallback_cloud_volume.GetDimensions(cloud_width, cloud_height);
        const int2 cloud_pixel = clamp(int2(input.position.xy), int2(0, 0),
            int2(max((int)cloud_width - 1, 0), max((int)cloud_height - 1, 0)));
        const float4 cloud = fallback_cloud_volume.Load(int3(cloud_pixel, 0));
        surface = max(cloud.rgb, 0.0) + surface * (1.0 - saturate(cloud.a));
    }
    return float4(surface,1);
}
)";
inline constexpr std::string_view fallback_metal_source=R"(#include <metal_stdlib>
using namespace metal;
constant float VICE_PI = 3.14159265358979323846f;
constant float VICE_DEFAULT_ROUGHNESS = 0.5f;
constant float3 VICE_DEFAULT_F0 = float3(0.04f);
struct Light { float4 position_or_direction; float4 color_intensity; float4 parameters; };
struct SceneFrame {
    float4x4 view_projection;
    float4 camera_position;
    float4 light_metadata;
    Light lights[8];
    float4x4 shadow_matrices[4];
    float4 shadow_metadata;
    float4 shadow_splits;
    float4 camera_forward;
    float4 environment_metadata;
    float4 cloud_shadow_parameters;
    float4 cloud_shadow_animation;
    float4 cloud_shadow_camera;
    float4 weather_layer_parameters[5];
    float4 weather_layer_shape[5];
    float4 weather_layer_origin[5];
    float4 weather_environment_parameters;
    float4 weather_planet_center;
    // xyz: camera global position. Fallback receivers are shaded in global
    // space, so the shader converts them to camera-relative positions.
    float4 weather_camera_global;
};
struct VertexIn { float3 position [[attribute(11)]]; float3 color [[attribute(12)]]; float3 normal [[attribute(13)]]; };
struct VertexOut { float4 position [[position]]; float3 color; float3 normal; float3 world; };
vertex VertexOut vice_runtime_mesh_vs(VertexIn input [[stage_in]],constant SceneFrame& frame [[buffer(0)]],device const float4x4* instance_models [[buffer(1)]],device const uint* compacted_instance_indices [[buffer(2)]],uint instance_id [[instance_id]]) {
    VertexOut output;
    float4x4 m=instance_models[compacted_instance_indices[instance_id]];
    // Inverse-transpose normal transform; also correct mirrored instances.
    float3 a=m[0].xyz,b=m[1].xyz,c=m[2].xyz;
    float determinant=dot(a,cross(b,c));
    float3 n=input.normal.x*cross(b,c)+input.normal.y*cross(c,a)+input.normal.z*cross(a,b);
    output.normal=normalize(n*(determinant<0 ? -1.0 : 1.0));
    // Keep this operation order identical to the production depth prepass.
    const float4 world_position = instance_models[compacted_instance_indices[instance_id]] * float4(input.position, 1.0);
    output.position = frame.view_projection * world_position;
    output.world = world_position.xyz;
    output.color=input.color;
    return output;
}
float shadow_depth(uint cascade,float2 uv,depth2d<float> s0,depth2d<float> s1,depth2d<float> s2,depth2d<float> s3,sampler samp) {
    if(cascade==0) return s0.sample(samp,uv,level(0));
    if(cascade==1) return s1.sample(samp,uv,level(0));
    if(cascade==2) return s2.sample(samp,uv,level(0));
    return s3.sample(samp,uv,level(0));
}
float visibility(float3 world,float ndotl,float3 world_normal,constant SceneFrame& f,depth2d<float> s0,depth2d<float> s1,depth2d<float> s2,depth2d<float> s3,sampler samp) {
    if(f.shadow_metadata.x<.5) return 1;
    float depth=dot(world-f.camera_position.xyz,f.camera_forward.xyz);
    uint cascade=depth>f.shadow_splits.x ? (depth>f.shadow_splits.y ? (depth>f.shadow_splits.z ? 3 : 2) : 1) : 0;
    if(depth>f.shadow_splits.w) return 1;
    float4 clip=f.shadow_matrices[cascade]*float4(world,1);
    float3 p=clip.xyz/clip.w;
    float2 uv=float2(p.x*.5+.5,.5-p.y*.5);
    if(any(uv<0)||any(uv>1)||p.z<0||p.z>1) return 1;
    // World-space receiver bias (see the HLSL path). Metal matrices index
    // columns, so rows are gathered component-wise.
    float4x4 sm=f.shadow_matrices[cascade];
    const float3 depth_axis=float3(sm[0].z,sm[1].z,sm[2].z);
    const float depth_per_metre=max(length(depth_axis),0.000001f);
    const float3 x_axis=float3(sm[0].x,sm[1].x,sm[2].x);
    const float texel_metres=2.0f*f.shadow_metadata.z/max(length(x_axis),0.000001f);
    const float bias=depth_per_metre*max(0.015f,0.75f*texel_metres);
    // Receiver-plane comparison (see the HLSL path).
    const float3 normal=normalize(world_normal);
    const float n_depth=dot(normal,depth_axis/depth_per_metre);
    const float safe_depth=n_depth<0.0f ? min(n_depth,-0.25f) : max(n_depth,0.25f);
    const float3 y_axis=float3(sm[0].y,sm[1].y,sm[2].y);
    const float2 depth_per_uv=(-2.0f*depth_per_metre/safe_depth)*
        float2(dot(normal,x_axis)/max(dot(x_axis,x_axis),1e-12f),
              -dot(normal,y_axis)/max(dot(y_axis,y_axis),1e-12f));
    float result=0;
    for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x) {
        const float2 offset=float2(x,y)*f.shadow_metadata.z;
        result += p.z+dot(depth_per_uv,offset)-bias<=shadow_depth(cascade,uv+offset,s0,s1,s2,s3,samp) ? 1.0f : 0.0f;
    }
    return result/9.0;
}
float2 vice_environment_uv(float3 direction, float rotation_radians) {
    direction = normalize(direction);
    const float longitude = atan2(direction.z, direction.x) + rotation_radians;
    const float latitude = acos(clamp(direction.y, -1.0f, 1.0f));
    return float2(fract(longitude / (2.0f * VICE_PI) + 0.5f), latitude / VICE_PI);
}
float distribution_ggx(float3 normal, float3 half_vector, float alpha) {
    const float normal_half = saturate(dot(normal, half_vector));
    const float cosine_squared = normal_half * normal_half;
    const float denominator = (1.0f - cosine_squared) + (alpha * alpha) * cosine_squared;
    const float peak = alpha / max(denominator, 1e-8f);
    return (peak * peak) / VICE_PI;
}
float visibility_smith_ggx(float normal_view, float normal_light, float alpha) {
    const float alpha_squared = alpha * alpha;
    const float view_term = normal_light * sqrt(mix(normal_view * normal_view, 1.0f, alpha_squared));
    const float light_term = normal_view * sqrt(mix(normal_light * normal_light, 1.0f, alpha_squared));
    return 0.5f / max(view_term + light_term, 1e-5f);
}
float3 fresnel_schlick(float cosine, float3 f0) {
    return f0 + (1.0f - f0) * pow(1.0f - saturate(cosine), 5.0f);
}
float vice_cloud_hash(float2 p, constant SceneFrame& f) {
    p = p - floor(p / 32.0f) * 32.0f;
    return fract(sin(dot(p, float2(127.1f, 311.7f))) * 43758.5453f);
}

float vice_cloud_value_noise(float2 p, constant SceneFrame& f) {
    const float2 cell = floor(p);
    float2 fr = fract(p);
    fr = fr * fr * (3.0f - 2.0f * fr);
    const float a = vice_cloud_hash(cell, f);
    const float b = vice_cloud_hash(cell + float2(1.0f, 0.0f), f);
    const float c = vice_cloud_hash(cell + float2(0.0f, 1.0f), f);
    const float d = vice_cloud_hash(cell + float2(1.0f, 1.0f), f);
    return mix(mix(a, b, fr.x), mix(c, d, fr.x), fr.y);
}

float vice_cloud_density(float2 world_xz, constant SceneFrame& f) {
    const float2 p = world_xz * max(f.cloud_shadow_parameters.w, 0.000001f);
    const float n0 = vice_cloud_value_noise(p, f);
    const float n1 = vice_cloud_value_noise(p * 2.0f + float2(19.7f, -11.3f), f);
    const float n2 = vice_cloud_value_noise(p * 4.0f + float2(-7.1f, 31.9f), f);
    const float density = n0 * 0.58f + n1 * 0.29f + n2 * 0.13f;
    const float coverage = pow(clamp(f.cloud_shadow_parameters.x, 0.0f, 1.0f), 1.6f);
    const float threshold = mix(1.0f, 0.0f, coverage);
    return smoothstep(threshold - 0.05f, threshold + 0.05f, density);
}

float vice_weather_cloud_hash3(float3 p, constant SceneFrame& f) {
    p = p - floor(p / 32.0f) * 32.0f;
    float3 q = fract(p * 0.1031f);
    q += dot(q, q.yzx + 33.33f);
    return fract((q.x + q.y) * q.z);
}

float vice_weather_cloud_noise3(float3 p, constant SceneFrame& f) {
    const float3 cell = floor(p);
    float3 fr = fract(p);
    fr = fr * fr * (3.0f - 2.0f * fr);
    const float c000 = vice_weather_cloud_hash3(cell, f);
    const float c100 = vice_weather_cloud_hash3(cell + float3(1.0f, 0.0f, 0.0f), f);
    const float c010 = vice_weather_cloud_hash3(cell + float3(0.0f, 1.0f, 0.0f), f);
    const float c110 = vice_weather_cloud_hash3(cell + float3(1.0f, 1.0f, 0.0f), f);
    const float c001 = vice_weather_cloud_hash3(cell + float3(0.0f, 0.0f, 1.0f), f);
    const float c101 = vice_weather_cloud_hash3(cell + float3(1.0f, 0.0f, 1.0f), f);
    const float c011 = vice_weather_cloud_hash3(cell + float3(0.0f, 1.0f, 1.0f), f);
    const float c111 = vice_weather_cloud_hash3(cell + float3(1.0f, 1.0f, 1.0f), f);
    return mix(
        mix(mix(c000, c100, fr.x), mix(c010, c110, fr.x), fr.y),
        mix(mix(c001, c101, fr.x), mix(c011, c111, fr.x), fr.y),
        fr.z
    );
}

float vice_weather_cloud_vertical_profile(float height, uint type, constant SceneFrame& f) {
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

// Altitude of a camera-relative position above the planet surface. With a
// planet body this is radial from the planet centre; otherwise global +Y is up.
float vice_weather_altitude_at(float3 relative_position, constant SceneFrame& f) {
    const float radius = max(f.weather_environment_parameters.w, 100000.0f);
    if (f.weather_planet_center.w > 0.5f) {
        return length(relative_position - f.weather_planet_center.xyz) - radius;
    }
    return relative_position.y + f.cloud_shadow_camera.x +
        dot(relative_position.xz, relative_position.xz) / (2.0f * radius);
}

float3 vice_weather_local_up(float3 relative_position, constant SceneFrame& f) {
    if (f.weather_planet_center.w > 0.5f) {
        const float3 radial = relative_position - f.weather_planet_center.xyz;
        const float radial_length = length(radial);
        return radial_length > 0.001f ? radial / radial_length : float3(0.0f, 1.0f, 0.0f);
    }
    return float3(0.0f, 1.0f, 0.0f);
}

// Distances from `origin` (camera-relative) along `direction` where the cloud
// altitude equals `altitude`. Returns sorted roots and their count.
int vice_weather_shell_roots(
    float3 origin, float3 direction, float altitude, thread float& first, thread float& second,
    constant SceneFrame& f) {
    const float radius = max(f.weather_environment_parameters.w, 100000.0f);
    first = -1.0f;
    second = -1.0f;
    if (f.weather_planet_center.w > 0.5f) {
        const float3 centre = f.weather_planet_center.xyz - origin;
        const float shell_radius = radius + altitude;
        const float b = dot(direction, centre);
        const float c = dot(centre, centre) - shell_radius * shell_radius;
        const float discriminant = b * b - c;
        if (discriminant < 0.0f) return 0;
        const float root = sqrt(discriminant);
        first = b - root;
        second = b + root;
        return 2;
    }
    const float curvature = (1.0f - direction.y * direction.y) / (2.0f * radius);
    const float offset = origin.y + f.cloud_shadow_camera.x - altitude;
    if (curvature < 1.0e-9f) {
        if (abs(direction.y) < 1.0e-6f) return 0;
        first = -offset / direction.y;
        return 1;
    }
    const float discriminant = direction.y * direction.y - 4.0f * curvature * offset;
    if (discriminant < 0.0f) return 0;
    const float root = sqrt(discriminant);
    const float r0 = (-direction.y - root) / (2.0f * curvature);
    const float r1 = (-direction.y + root) / (2.0f * curvature);
    first = min(r0, r1);
    second = max(r0, r1);
    return 2;
}

float vice_weather_cloud_density(float3 relative_position, float receiver_height, uint layer_index, constant SceneFrame& f) {
    const float4 parameters = f.weather_layer_parameters[layer_index];
    const float4 shape = f.weather_layer_shape[layer_index];
    const float coverage = clamp(parameters.x, 0.0f, 1.0f);
    const float density = clamp(parameters.y, 0.0f, 1.0f);
    if (coverage <= 0.0001f || density <= 0.0001f ||
        receiver_height < parameters.z || receiver_height > parameters.w) return 0.0f;
    const float normalized_height = clamp(
        (receiver_height - parameters.z) / max(parameters.w - parameters.z, 1.0f)
    , 0.0f, 1.0f);
    const float feature = max(shape.x, 50.0f);
    const float3 p = (relative_position + f.weather_layer_origin[layer_index].xyz) / feature;
    float coverage_mask = 1.0f;
    if (coverage < 0.999f) {
        const float base_shape = vice_weather_cloud_noise3(p * 0.72f + float3(7.1f, 19.3f, 2.7f), f);
        const float erosion = vice_weather_cloud_noise3(p * 4.2f + float3(11.3f, 47.1f, 29.7f), f);
        const float shape_value = clamp(base_shape * 0.78f - erosion * 0.22f, 0.0f, 1.0f);
        const float threshold = 1.0f - pow(coverage, 1.6f);
        coverage_mask = smoothstep(threshold - 0.16f, threshold + 0.14f, shape_value);
    }
    const float type_profile = vice_weather_cloud_vertical_profile(
        normalized_height, (uint)clamp(shape.y, 0.0f, 4.0f)
    , f);
    return coverage_mask * type_profile * density;
}

// Cloud shadow along the sun ray from a camera-relative receiver. Works for
// receivers below, inside or above a layer.
float vice_weather_cloud_shadow_visibility(float3 world_position, float3 sun_direction, constant SceneFrame& f) {
    const float3 local_up = vice_weather_local_up(world_position, f);
    if (dot(sun_direction, local_up) <= 0.025f) return 1.0f;
    const float receiver_height = vice_weather_altitude_at(world_position, f);
    float optical_depth = 0.0f;
    for (uint layer = 0u; layer < 5u; ++layer) {
        const float4 parameters = f.weather_layer_parameters[layer];
        if (parameters.x <= 0.0001f || parameters.y <= 0.0001f) continue;
        if (receiver_height >= parameters.w) continue;
        float b0, b1, t0, t1;
        const int base_count = vice_weather_shell_roots(
            world_position, sun_direction, parameters.z, b0, b1
        , f);
        const int top_count = vice_weather_shell_roots(
            world_position, sun_direction, parameters.w, t0, t1
        , f);
        float start = 0.0f;
        if (receiver_height < parameters.z) {
            start = -1.0f;
            if (base_count > 0 && b0 > 0.0f) start = b0;
            else if (base_count > 1 && b1 > 0.0f) start = b1;
            if (start < 0.0f) continue;
        }
        float end = 1.0e30f;
        if (base_count > 0 && b0 > start + 0.01f) end = min(end, b0);
        if (base_count > 1 && b1 > start + 0.01f) end = min(end, b1);
        if (top_count > 0 && t0 > start + 0.01f) end = min(end, t0);
        if (top_count > 1 && t1 > start + 0.01f) end = min(end, t1);
        if (end > 1.0e29f || end <= start) continue;
        const float layer_length = end - start;
        // Two samples per layer keep thick layers stable.
        for (int tap = 0; tap < 2; ++tap) {
            const float distance = start + layer_length * (tap == 0 ? 0.3f : 0.7f);
            const float3 sample_position = world_position + sun_direction * distance;
            optical_depth += vice_weather_cloud_density(
                sample_position, vice_weather_altitude_at(sample_position, f), layer
            , f) * layer_length * 0.00045f;
        }
        if (optical_depth > 12.0f) break;
    }
    return exp(-min(optical_depth, 80.0f));
}

float vice_cloud_shadow_visibility(float3 world_position, float3 sun_direction, constant SceneFrame& f) {
    if (f.cloud_shadow_camera.z >= 0.5f) {
        return vice_weather_cloud_shadow_visibility(world_position, sun_direction, f);
    }
    if (f.cloud_shadow_camera.y < 0.5f || f.cloud_shadow_parameters.y <= 0.001f) return 1.0f;
    const float3 local_up = vice_weather_local_up(world_position, f);
    if (dot(sun_direction, local_up) <= 0.04f) return 1.0f;
    const float receiver_height = vice_weather_altitude_at(world_position, f);
    const float cloud_height = f.cloud_shadow_parameters.z;
    if (receiver_height >= cloud_height) return 1.0f;
    float ray_distance = (cloud_height - receiver_height) / sun_direction.y;
    if (f.weather_planet_center.w > 0.5f) {
        float s0, s1;
        const int hits = vice_weather_shell_roots(
            world_position, sun_direction, cloud_height, s0, s1
        , f);
        ray_distance = -1.0f;
        if (hits > 0 && s0 > 0.0f) ray_distance = s0;
        else if (hits > 1 && s1 > 0.0f) ray_distance = s1;
    }
    if (ray_distance <= 0.0f || ray_distance > 180000.0f) return 1.0f;
    const float2 cloud_xz = world_position.xz + f.cloud_shadow_animation.zw +
        sun_direction.xz * ray_distance + f.cloud_shadow_animation.xy;
    const float density = vice_cloud_density(cloud_xz, f);
    return clamp(1.0f - density * clamp(f.cloud_shadow_parameters.y, 0.0f, 1.0f), 0.0f, 1.0f);
}

float3 vice_fallback_atmosphere_lut_sample(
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

fragment float4 vice_runtime_mesh_fs(VertexOut input [[stage_in]],constant SceneFrame& f [[buffer(0)]],depth2d<float> s0 [[texture(3)]],depth2d<float> s1 [[texture(4)]],depth2d<float> s2 [[texture(5)]],depth2d<float> s3 [[texture(6)]],sampler samp [[sampler(1)]], texture2d<float> env_irradiance [[texture(7)]], texture2d<float> env_specular [[texture(8)]], texture2d<float> env_brdf [[texture(9)]], texture2d<float> ssr_radiance [[texture(10)]], texture2d<float, access::read> atmosphere_transmittance [[texture(11)]], texture2d<float, access::read> atmosphere_multiscatter [[texture(12)]], texture2d<float, access::read> cloud_volume [[texture(13)]], sampler env_sampler [[sampler(2)]]) {
    float3 n=normalize(input.normal);
    float3 v=normalize(f.camera_position.xyz-input.world);
    float3 albedo=input.color;
    float roughness=VICE_DEFAULT_ROUGHNESS;
    float metallic=0.0f;
    float3 f0=VICE_DEFAULT_F0;
    float normal_view=saturate(dot(n,v));
    float3 direct_diffuse=0;
    float3 direct_specular=0;
    float directional_visibility=1;
    for(uint i=0;i<uint(f.light_metadata.x);++i) {
        float3 l=-f.lights[i].position_or_direction.xyz;
        float attenuation=1;
        if(f.lights[i].position_or_direction.w>.5) {
            l=f.lights[i].position_or_direction.xyz-input.world;
            float d2=max(dot(l,l),.01);
            float range=max(f.lights[i].parameters.x,.001);
            float window=clamp(1-d2/(range*range),0.0,1.0);
            attenuation=window*window/d2;
        }
        float3 light_dir=normalize(l);
        float ndotl=clamp(dot(n,light_dir),0.0,1.0);
        float shadow=(f.shadow_metadata.x>.5 && i==uint(f.shadow_metadata.y)) ? visibility(input.world,ndotl,input.normal,f,s0,s1,s2,s3,samp) : 1;
        if(f.shadow_metadata.x>.5 && i==uint(f.shadow_metadata.y)) directional_visibility=shadow;
        if(f.lights[i].position_or_direction.w < .5f) {
            shadow *= vice_cloud_shadow_visibility(
                input.world - f.weather_camera_global.xyz, normalize(-f.lights[i].position_or_direction.xyz), f);
        }
        if(ndotl<=0 || attenuation<=0) continue;
        float3 radiance=f.lights[i].color_intensity.rgb*f.lights[i].color_intensity.a*attenuation;
        float3 h=normalize(v+light_dir);
        float clamped_roughness=clamp(roughness,0.04f,1.0f);
        float alpha=clamped_roughness*clamped_roughness;
        float3 fresnel=fresnel_schlick(saturate(dot(h,v)), f0);
        float3 specular=distribution_ggx(n,h,alpha)*visibility_smith_ggx(normal_view,ndotl,alpha)*fresnel;
        float3 kd=(1.0f-fresnel)*(1.0f-metallic);
        direct_diffuse += kd*albedo*radiance*ndotl*shadow/VICE_PI;
        direct_specular += specular*radiance*ndotl*shadow;
    }
    float3 irradiance=env_irradiance.sample(env_sampler, vice_environment_uv(n, f.environment_metadata.y), level(0.0f)).rgb *
        (f.environment_metadata.x / VICE_PI);
    float3 kd_env=(1.0f-f0)*(1.0f-metallic);
    float3 diffuse_environment=kd_env*albedo*irradiance*f.environment_metadata.w;
    float3 reflection=reflect(-v,n);
    float3 prefiltered=env_specular.sample(env_sampler, vice_environment_uv(reflection, f.environment_metadata.y),
        level(saturate(roughness)*f.environment_metadata.z)).rgb * f.environment_metadata.x;
    float2 brdf=env_brdf.sample(env_sampler, float2(saturate(normal_view), saturate(roughness)), level(0.0f)).rg;
    float3 specular_environment=prefiltered*(f0*brdf.x+brdf.y)*f.environment_metadata.w;
    const float4 ssr = ssr_radiance.read(uint2(input.position.xy));
    const float ssr_fade = 1.0f - smoothstep(0.28f, 0.48f, roughness);
    if (ssr.a > 0.0f && ssr_fade > 0.0f) {
        specular_environment = mix(specular_environment, max(ssr.rgb, 0.0f) * (f0 * brdf.x + brdf.y) * f.environment_metadata.w, saturate(ssr.a) * ssr_fade);
    }
    uint view=uint(f.light_metadata.w);
    if(view==1) return float4(albedo,1);
    if(view==2) return float4(n,1);
    if(view==3) return float4(roughness,metallic,1,1);
    if(view==4) return float4(direct_diffuse,1);
    if(view==5) return float4(direct_specular,1);
    if(view==6) return float4(directional_visibility,directional_visibility,directional_visibility,1);
    if(view==7||view==13) return float4(0,0,0,1);
    if(view==8||view==12) return float4(diffuse_environment,1);
    if(view==9) return float4(1,1,1,1);
    if(view==10) return float4(specular_environment,1);
    if(view==11) return float4(input.position.zzz,1);
    float3 surface = direct_diffuse+direct_specular+diffuse_environment+specular_environment;
    const float3 camera_relative = input.world - f.camera_position.xyz;
    const float distance_to_camera = length(camera_relative);
    const float density = max(f.light_metadata.y, 0.0f);
    if (density > 0.0f && distance_to_camera > 0.0001f &&
        f.weather_planet_center.w < 0.5f) {
        const float falloff = max(f.light_metadata.z, 0.0f);
        float optical = density * distance_to_camera;
        if (falloff > 0.000001f) {
            const float scaled = falloff * (input.world.y - f.camera_position.y);
            optical = abs(scaled) < 0.0001f
                ? density * exp(-falloff * f.camera_position.y) * distance_to_camera
                : density * exp(-falloff * f.camera_position.y) * (1.0f - exp(-scaled)) / scaled * distance_to_camera;
        }
        const float transmittance = exp(-optical);
        const float3 view_direction = normalize(camera_relative);
        float3 sun_direction = float3(0.431934f, 0.863868f, 0.259161f);
        float3 sun_color = float3(1.0f, 0.952381f, 0.880952f);
        float sun_intensity = 0.0f;
        for (uint i = 0; i < uint(f.light_metadata.x); ++i) {
            if (f.lights[i].position_or_direction.w < 0.5f) {
                sun_direction = normalize(-f.lights[i].position_or_direction.xyz);
                sun_color = max(f.lights[i].color_intensity.rgb, float3(0.0f));
                sun_intensity = max(f.lights[i].color_intensity.a, 0.0f);
                break;
            }
        }
        const float mu = saturate(dot(view_direction, sun_direction));
        const float mie = pow(mu, 8.0f);
        const float3 aerial = sun_color * sun_intensity * (0.035f + 0.055f * mie) * float3(0.72f, 0.80f, 0.95f);
        surface = surface * transmittance + aerial * (1.0f - transmittance);
    }
    if (f.weather_planet_center.w > 0.5f && distance_to_camera > 0.0001f) {
        const float radius = max(f.weather_environment_parameters.w, 100000.0f);
        const float camera_altitude = max(length(f.weather_planet_center.xyz) - radius, 0.0f);
        const float3 point_from_centre = camera_relative - f.weather_planet_center.xyz;
        const float point_altitude = max(length(point_from_centre) - radius, 0.0f);
        const float3 ray = normalize(camera_relative);
        const float3 camera_up = normalize(-f.weather_planet_center.xyz);
        const float3 local_up = normalize(point_from_centre);
        const float turbidity = clamp((1.0f + 7.0f * clamp(f.weather_environment_parameters.y, 0.0f, 1.0f)) / 2.0f, 0.25f, 8.0f);
        float3 sun_direction = float3(0.431934f, 0.863868f, 0.259161f);
        float3 sun_color = float3(1.0f, 0.952381f, 0.880952f);
        float sun_intensity = 0.0f;
        for (uint i = 0; i < uint(f.light_metadata.x); ++i) {
            if (f.lights[i].position_or_direction.w < 0.5f) {
                sun_direction = normalize(-f.lights[i].position_or_direction.xyz);
                sun_color = max(f.lights[i].color_intensity.rgb, float3(0.0f));
                sun_intensity = max(f.lights[i].color_intensity.a, 0.0f);
                break;
            }
        }
        if (f.cloud_shadow_camera.w >= 0.5f) {
            const float3 from_camera = vice_fallback_atmosphere_lut_sample(
                atmosphere_transmittance, camera_altitude, dot(ray, camera_up));
            const float3 to_point = vice_fallback_atmosphere_lut_sample(
                atmosphere_transmittance, point_altitude, dot(ray, local_up));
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
            const float rayleigh_phase = (3.0f / (16.0f * VICE_PI)) * (1.0f + mu * mu);
            const float mie_g = 0.76f;
            const float mie_denominator = max(1.0f + mie_g * mie_g - 2.0f * mie_g * mu, 0.0001f);
            const float mie_phase = ((1.0f - mie_g * mie_g) / (4.0f * VICE_PI)) /
                pow(mie_denominator, 1.5f);
            const float3 single_scattering = (beta_rayleigh * rayleigh_phase +
                beta_mie * mie_phase) / max(extinction, float3(1.0e-8f));
            const float solar_visibility = smoothstep(-0.06f, 0.025f, dot(sun_direction, local_up));
            const float3 multiple = vice_fallback_atmosphere_lut_sample(
                atmosphere_multiscatter, camera_altitude, dot(sun_direction, camera_up));
            const float3 in_scattering =
                single_scattering * sun_color * sun_intensity *
                    (1.0f - air_transmittance) * solar_visibility +
                multiple * sun_color * (1.0f - air_transmittance) * sun_intensity * solar_visibility;
            surface = surface * air_transmittance + in_scattering;
        } else {
            // Low tier remains analytic and does not allocate or sample LUTs.
            const float mean_altitude = max(0.5f * (camera_altitude + point_altitude), 0.0f);
            const float rayleigh_density = exp(-mean_altitude / 8500.0f);
            const float mie_density = exp(-mean_altitude / 1200.0f) * turbidity;
            const float ozone_delta = (mean_altitude - 25000.0f) / 15000.0f;
            const float ozone_density = exp(-0.5f * ozone_delta * ozone_delta);
            const float3 beta_rayleigh = float3(5.8e-6f, 1.35e-5f, 3.31e-5f) * rayleigh_density;
            const float3 beta_mie = float3(2.1e-5f) * mie_density;
            const float3 beta_ozone = float3(0.72f, 1.0f, 0.18f) * (6.5e-7f * ozone_density);
            const float3 extinction = beta_rayleigh + beta_mie + beta_ozone;
            const float3 air_transmittance = exp(-min(extinction * distance_to_camera, float3(80.0f)));
            const float mu = clamp(dot(ray, sun_direction), -1.0f, 1.0f);
            const float rayleigh_phase = (3.0f / (16.0f * VICE_PI)) * (1.0f + mu * mu);
            const float mie_g = 0.76f;
            const float mie_denominator = max(1.0f + mie_g * mie_g - 2.0f * mie_g * mu, 0.0001f);
            const float mie_phase = ((1.0f - mie_g * mie_g) / (4.0f * VICE_PI)) /
                pow(mie_denominator, 1.5f);
            const float3 scattering = beta_rayleigh * rayleigh_phase + beta_mie * mie_phase;
            const float3 source = sun_color * sun_intensity * scattering /
                max(extinction, float3(1.0e-8f));
            const float solar_visibility = smoothstep(-0.06f, 0.025f, dot(sun_direction, local_up));
            surface = surface * air_transmittance +
                source * (1.0f - air_transmittance) * solar_visibility;
        }
    }
    if (f.cloud_shadow_camera.z >= 0.5f) {
        const uint2 cloud_pixel = min(uint2(input.position.xy),
            uint2(max(cloud_volume.get_width(), 1U) - 1U, max(cloud_volume.get_height(), 1U) - 1U));
        const float4 cloud = cloud_volume.read(cloud_pixel);
        surface = max(cloud.rgb, float3(0.0f)) + surface * (1.0f - clamp(cloud.a, 0.0f, 1.0f));
    }
    return float4(surface,1);
}
)";
}
