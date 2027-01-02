#include <vice/runtime/planetary_terrain_renderer.hpp>

#include <vice/render/constant_ring.hpp>
#include <vice/runtime/planetary_atmosphere.hpp>

#include <algorithm>
#include <bit>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace vice::runtime {
namespace {

constexpr std::uint64_t constant_stride = 256U;
constexpr render::ShaderBindingKey terrain_frame_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0U,
    .space = 0U,
    .array_element = 0U,
};

inline constexpr std::array terrain_shader_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0U,
        .space = 0U,
        .count = 1U,
        .unbounded = false,
    },
};
inline constexpr std::array terrain_fragment_shader_resources{
    terrain_shader_resources[0],
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 1U, .space = 0U, .count = 1U, .unbounded = false,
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
        .binding = 6U, .space = 0U, .count = 1U, .unbounded = false,
    },
};

struct PlanetaryTerrainFrameConstants {
    math::Mat4 clip_from_body{};
    math::Mat4 camera_from_body{};
    float base_color_roughness[4]{};
    float sun_direction_intensity[4]{};
    float sun_color_ambient[4]{};
};

// Separate weather/cloud constant buffer bound at b1 (Metal buffer 1).
struct PlanetaryTerrainWeatherConstants {
    float cloud_shadow_parameters[4]{};
    float cloud_shadow_animation[4]{};
    float cloud_shadow_camera[4]{};
    float weather_layer_parameters[runtime_weather_layer_count][4]{};
    float weather_layer_shape[runtime_weather_layer_count][4]{};
    float weather_layer_origin[runtime_weather_layer_count][4]{};
    float weather_environment_parameters[4]{};
    float weather_planet_center[4]{};
    float camera_to_world_rows[3][4]{};
    math::Mat4 sun_shadow_view_projection[4]{};
    float sun_shadow_cascade_splits[4]{};
    float sun_shadow_metadata[4]{};
    float sun_shadow_quality_parameters[4]{};
    float sky_irradiance[4]{};
    float surface_state_parameters[4]{};
};
static_assert(sizeof(PlanetaryTerrainWeatherConstants) == 704U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, cloud_shadow_parameters) == 0U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, cloud_shadow_animation) == 16U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, cloud_shadow_camera) == 32U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, weather_layer_parameters) == 48U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, weather_layer_shape) == 128U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, weather_layer_origin) == 208U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, weather_environment_parameters) == 288U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, weather_planet_center) == 304U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, camera_to_world_rows) == 320U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, sun_shadow_view_projection) == 368U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, sun_shadow_cascade_splits) == 624U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, sun_shadow_metadata) == 640U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, sun_shadow_quality_parameters) == 656U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, sky_irradiance) == 672U);
static_assert(offsetof(PlanetaryTerrainWeatherConstants, surface_state_parameters) == 688U);
static_assert(sizeof(PlanetaryTerrainWeatherConstants) <= 3U * constant_stride);

constexpr render::ShaderBindingKey terrain_weather_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 1U, .space = 0U, .array_element = 0U,
};
constexpr render::ShaderBindingKey terrain_atmosphere_transmittance_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 0U, .space = 0U, .array_element = 0U,
};
constexpr render::ShaderBindingKey terrain_atmosphere_multiscatter_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 1U, .space = 0U, .array_element = 0U,
};
constexpr std::array terrain_shadow_bindings{
    render::ShaderBindingKey{.register_class=render::ShaderRegisterClass::shader_resource,.binding=2U,.space=0U,.array_element=0U},
    render::ShaderBindingKey{.register_class=render::ShaderRegisterClass::shader_resource,.binding=3U,.space=0U,.array_element=0U},
    render::ShaderBindingKey{.register_class=render::ShaderRegisterClass::shader_resource,.binding=4U,.space=0U,.array_element=0U},
    render::ShaderBindingKey{.register_class=render::ShaderRegisterClass::shader_resource,.binding=5U,.space=0U,.array_element=0U},
};
constexpr render::ShaderBindingKey terrain_cloud_volume_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 6U, .space = 0U, .array_element = 0U,
};

struct PlanetaryTerrainMotionConstants {
    math::Mat4 current_clip_from_body{};
    math::Mat4 previous_clip_from_body{};
};

static_assert(sizeof(math::Mat4) == 64U);
static_assert(sizeof(PlanetaryTerrainFrameConstants) == 176U);
static_assert(offsetof(PlanetaryTerrainFrameConstants, clip_from_body) == 0U);
static_assert(offsetof(PlanetaryTerrainFrameConstants, camera_from_body) == 64U);
static_assert(offsetof(PlanetaryTerrainFrameConstants, base_color_roughness) == 128U);
static_assert(offsetof(PlanetaryTerrainFrameConstants, sun_direction_intensity) == 144U);
static_assert(offsetof(PlanetaryTerrainFrameConstants, sun_color_ambient) == 160U);
static_assert(sizeof(PlanetaryTerrainFrameConstants) <= constant_stride);
static_assert(sizeof(PlanetaryTerrainMotionConstants) == 128U);
static_assert(offsetof(PlanetaryTerrainMotionConstants, current_clip_from_body) == 0U);
static_assert(offsetof(PlanetaryTerrainMotionConstants, previous_clip_from_body) == 64U);
static_assert(sizeof(PlanetaryTerrainMotionConstants) <= constant_stride);

[[nodiscard]] std::uint16_t float_to_half(const float value) noexcept {
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    const std::uint32_t sign = (bits >> 16U) & 0x8000U;
    const int exponent = static_cast<int>((bits >> 23U) & 0xffU) - 127 + 15;
    const std::uint32_t mantissa = bits & 0x7fffffU;
    if (exponent <= 0) {
        if (exponent < -10) return static_cast<std::uint16_t>(sign);
        const std::uint32_t shifted = (mantissa | 0x800000U) >> (1 - exponent);
        return static_cast<std::uint16_t>(sign | ((shifted + 0x1000U) >> 13U));
    }
    if (exponent >= 31) return static_cast<std::uint16_t>(sign | 0x7c00U);
    return static_cast<std::uint16_t>(sign |
        (static_cast<std::uint32_t>(exponent) << 10U) |
        ((mantissa + 0x1000U) >> 13U));
}

[[nodiscard]] std::unique_ptr<render::Texture> create_atmosphere_lut_texture(
    render::Device& device, const std::uint32_t width, const std::uint32_t height,
    const char* const name
) {
    render::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = render::TextureFormat::rgba16_float;
    desc.usage = render::TextureUsage::sampled | render::TextureUsage::copy_destination;
    desc.debug_name = name;
    return device.create_texture(desc);
}

constexpr std::string_view terrain_hlsl_source = R"(
static const float VICE_TERRAIN_PI = 3.14159265358979323846;

cbuffer PlanetaryTerrainFrame : register(b0, space0) {
    float4x4 clip_from_body;
    float4x4 camera_from_body;
    float4 base_color_roughness;
    float4 sun_direction_intensity;
    float4 sun_color_ambient;
};

struct PlanetaryTerrainVertexIn {
    float3 position : POSITION0;
    float3 normal : NORMAL0;
    float2 uv : TEXCOORD0;
};

struct PlanetaryTerrainVertexOut {
    float4 position : SV_Position;
    float3 camera_position : TEXCOORD0;
    float3 camera_normal : TEXCOORD1;
    float2 uv : TEXCOORD2;
};

PlanetaryTerrainVertexOut vice_planetary_terrain_vs(PlanetaryTerrainVertexIn input) {
    PlanetaryTerrainVertexOut output;
    const float4 local_position = float4(input.position, 1.0);
    const float4 camera_position = mul(camera_from_body, local_position);
    output.position = mul(clip_from_body, local_position);
    output.camera_position = camera_position.xyz;
    output.camera_normal = normalize(mul((float3x3)camera_from_body, input.normal));
    output.uv = input.uv;
    return output;
}


// Weather/cloud shadow constants, separate from the per-tile frame at b0.
cbuffer PlanetaryTerrainWeather : register(b1, space0) {
    float4 cloud_shadow_parameters;
    float4 cloud_shadow_animation;
    float4 cloud_shadow_camera;
    float4 weather_layer_parameters[5];
    float4 weather_layer_shape[5];
    float4 weather_layer_origin[5];
    float4 weather_environment_parameters;
    float4 weather_planet_center;
    float4 camera_to_world_row0;
    float4 camera_to_world_row1;
    float4 camera_to_world_row2;
    float4x4 sun_shadow_view_projection[4];
    float4 sun_shadow_cascade_splits;
    float4 sun_shadow_metadata;
    float4 sun_shadow_quality_parameters;
    float4 sky_irradiance;
    float4 surface_state_parameters;
};
Texture2D<float4> atmosphere_transmittance : register(t0, space0);
Texture2D<float4> atmosphere_multiscatter : register(t1, space0);
Texture2D<float> terrain_sun_shadow_map0 : register(t2, space0);
Texture2D<float> terrain_sun_shadow_map1 : register(t3, space0);
Texture2D<float> terrain_sun_shadow_map2 : register(t4, space0);
Texture2D<float> terrain_sun_shadow_map3 : register(t5, space0);
Texture2D<float4> terrain_cloud_volume : register(t6, space0);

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

float3 vice_terrain_fresnel(float cosine) {
    const float grazing = pow(saturate(1.0 - cosine), 5.0);
    return float3(0.04, 0.04, 0.04) + (1.0 - float3(0.04, 0.04, 0.04)) * grazing;
}

float3 vice_terrain_lut_sample(Texture2D<float4> lut, float altitude_m, float zenith_mu) {
    uint width, height;
    lut.GetDimensions(width, height);
    const float2 p = float2(saturate(zenith_mu * 0.5 + 0.5),
        saturate(altitude_m / 80000.0)) * float2(width - 1, height - 1);
    const uint2 a = (uint2)floor(p);
    const uint2 b = min(a + 1U, uint2(width - 1U, height - 1U));
    const float2 f = frac(p);
    const float3 lo = lerp(lut.Load(int3(a, 0)).rgb,
        lut.Load(int3(uint2(b.x, a.y), 0)).rgb, f.x);
    const float3 hi = lerp(lut.Load(int3(uint2(a.x, b.y), 0)).rgb,
        lut.Load(int3(b, 0)).rgb, f.x);
    return lerp(lo, hi, f.y);
}

float vice_terrain_shadow_depth(uint cascade, int2 pixel) {
    if (cascade == 0U) return terrain_sun_shadow_map0.Load(int3(pixel, 0));
    if (cascade == 1U) return terrain_sun_shadow_map1.Load(int3(pixel, 0));
    if (cascade == 2U) return terrain_sun_shadow_map2.Load(int3(pixel, 0));
    return terrain_sun_shadow_map3.Load(int3(pixel, 0));
}
void vice_terrain_shadow_dimensions(uint cascade, out uint width, out uint height) {
    if (cascade == 0U) terrain_sun_shadow_map0.GetDimensions(width, height);
    else if (cascade == 1U) terrain_sun_shadow_map1.GetDimensions(width, height);
    else if (cascade == 2U) terrain_sun_shadow_map2.GetDimensions(width, height);
    else terrain_sun_shadow_map3.GetDimensions(width, height);
}

float vice_terrain_contact_shadow(float3 world_position, float view_depth) {
    if (sun_shadow_metadata.x < 0.5 || view_depth > sun_shadow_cascade_splits.w) return 1.0;
    const uint cascade = view_depth <= sun_shadow_cascade_splits.x ? 0U :
        (view_depth <= sun_shadow_cascade_splits.y ? 1U :
        (view_depth <= sun_shadow_cascade_splits.z ? 2U : 3U));
    const float4 clip = mul(sun_shadow_view_projection[cascade], float4(world_position, 1.0));
    if (abs(clip.w) < 1.0e-6) return 1.0;
    const float3 projected = clip.xyz / clip.w;
    if (projected.z < 0.0 || projected.z > 1.0) return 1.0;
    const float2 uv = float2(projected.x * 0.5 + 0.5, projected.y * -0.5 + 0.5);
    if (any(uv <= 0.0) || any(uv >= 1.0)) return 1.0;
    uint width, height;
    vice_terrain_shadow_dimensions(cascade, width, height);
    const float texel = 1.0 / max((float)width, 1.0);
    // World-space receiver bias instead of a fixed normalized depth bias.
    const float3 terrain_depth_axis = sun_shadow_view_projection[cascade][2].xyz;
    const float terrain_depth_per_metre = max(length(terrain_depth_axis), 0.00001);
    const float terrain_texel_metres = 2.0 * texel / max(length(sun_shadow_view_projection[cascade][0].xyz), 0.00001);
    const float bias = terrain_depth_per_metre * max(0.015, 0.75 * terrain_texel_metres);
    const uint blocker_samples = (uint)clamp(round(sun_shadow_quality_parameters.z), 4.0, 12.0);
    const float search_radius = max(sun_shadow_metadata.z, 0.5) * texel;
    float blocker_sum = 0.0;
    uint blocker_count = 0U;
    [loop] for (uint i = 0U; i < blocker_samples; ++i) {
        const float angle = (i + 0.5) * 2.39996323;
        const float radius = sqrt((i + 0.5) / blocker_samples) * search_radius;
        const float2 tap = clamp(uv + float2(cos(angle), sin(angle)) * radius,
            texel * 0.5, 1.0 - texel * 0.5);
        const int2 pixel = (int2)clamp(tap * float2(width, height),
            float2(0.0, 0.0), float2(width - 1, height - 1));
        const float depth = vice_terrain_shadow_depth(cascade, pixel);
        if (projected.z - bias > depth) { blocker_sum += depth; ++blocker_count; }
    }
    if (blocker_count == 0U) return 1.0;
    const float blocker_depth = blocker_sum / blocker_count;
    const float blocker_distance = max(projected.z - blocker_depth, 0.0);
    const float penumbra_texels = clamp(blocker_distance *
        tan(clamp(sun_shadow_metadata.y, 0.00001, 0.2)) * 100.0,
        0.25, max(sun_shadow_metadata.w, 0.25));
    const uint filter_samples = (uint)clamp(round(sun_shadow_quality_parameters.w), 4.0, 16.0);
    float visibility = 0.0;
    [loop] for (uint i = 0U; i < filter_samples; ++i) {
        const float angle = (i + 0.5) * 2.39996323;
        const float radius = sqrt((i + 0.5) / filter_samples) * penumbra_texels * texel;
        const float2 tap = clamp(uv + float2(cos(angle), sin(angle)) * radius,
            texel * 0.5, 1.0 - texel * 0.5);
        const int2 pixel = (int2)clamp(tap * float2(width, height),
            float2(0.0, 0.0), float2(width - 1, height - 1));
        visibility += projected.z - bias <= vice_terrain_shadow_depth(cascade, pixel) ? 1.0 : 0.0;
    }
    return visibility / max((float)filter_samples, 1.0);
}

float4 vice_planetary_terrain_fs(PlanetaryTerrainVertexOut input) : SV_Target0 {
    const float3 normal = normalize(input.camera_normal);
    const float3 view_direction = normalize(-input.camera_position);
    const float3 light_direction = normalize(sun_direction_intensity.xyz);
    const float3 half_direction = normalize(view_direction + light_direction);
    const float3 world_position = float3(
        dot(camera_to_world_row0.xyz, input.camera_position),
        dot(camera_to_world_row1.xyz, input.camera_position),
        dot(camera_to_world_row2.xyz, input.camera_position));
    const float3 world_normal = normalize(float3(
        dot(camera_to_world_row0.xyz, normal),
        dot(camera_to_world_row1.xyz, normal),
        dot(camera_to_world_row2.xyz, normal)));
    const bool spherical = weather_planet_center.w > 0.5;
    const float3 radial = world_position - weather_planet_center.xyz;
    const float planet_radius = max(weather_environment_parameters.w, 100000.0);
    const float terrain_height = spherical ? length(radial) - planet_radius
        : world_position.y + cloud_shadow_camera.x;
    const float3 local_up = spherical ? normalize(radial) : float3(0.0, 1.0, 0.0);
    const float slope = saturate(dot(world_normal, local_up));
    const float rock = saturate(1.0 - smoothstep(0.54, 0.88, slope));
    const float snow = smoothstep(3800.0, 6200.0, terrain_height) * smoothstep(0.66, 0.92, slope);
    const float sand = (1.0 - smoothstep(40.0, 520.0, terrain_height)) * smoothstep(0.62, 0.94, slope);
    const float grass = max(1.0 - rock - snow - sand, 0.0);
    const float total = max(rock + snow + sand + grass, 0.001);
    const float3 tint = max(base_color_roughness.rgb, 0.0) / float3(0.32, 0.34, 0.30);
    const float3 biome_albedo = tint * (
        float3(0.24, 0.23, 0.20) * (rock / total) +
        float3(0.68, 0.59, 0.40) * (sand / total) +
        float3(0.20, 0.29, 0.14) * (grass / total) +
        float3(0.78, 0.83, 0.88) * (snow / total));
    const float soil_moisture = saturate(surface_state_parameters.x);
    const float canopy_wetness = saturate(surface_state_parameters.y);
    const float persistent_snow = saturate(surface_state_parameters.z);
    const float surface_ice = saturate(surface_state_parameters.w);
    const float wetness = saturate(soil_moisture * 0.72 + canopy_wetness * 0.28);
    const float snow_surface = saturate(persistent_snow * (1.0 - rock) *
        smoothstep(0.22, 0.82, slope));
    const float ice_surface = saturate(surface_ice * smoothstep(0.22, 0.82, slope));
    const float exposed_ground = (1.0 - snow_surface) * (1.0 - ice_surface);
    const float3 wet_albedo = biome_albedo *
        (1.0 - 0.28 * wetness * exposed_ground);
    const float3 snow_albedo = tint * float3(0.82, 0.87, 0.92);
    const float3 ice_albedo = tint * float3(0.69, 0.78, 0.86);
    const float3 albedo = lerp(lerp(wet_albedo, snow_albedo, snow_surface * 0.82),
        ice_albedo, ice_surface * 0.68);
    float roughness = clamp(base_color_roughness.w *
        (rock * 1.03 + sand * 0.92 + grass * 1.02 + snow * 1.08), 0.045, 1.0);
    roughness = lerp(roughness, min(0.98, roughness * 1.12), snow_surface * 0.75);
    roughness = lerp(roughness, max(0.10, roughness * 0.38), wetness * exposed_ground);
    roughness = lerp(roughness, 0.12, ice_surface * 0.85);
    const float alpha = roughness * roughness;
    const float alpha2 = alpha * alpha;
    const float ndl = saturate(dot(normal, light_direction));
    const float ndv = max(saturate(dot(normal, view_direction)), 0.001);
    const float ndh = saturate(dot(normal, half_direction));
    const float vdh = saturate(dot(view_direction, half_direction));
    const float denominator = ndh * ndh * (alpha2 - 1.0) + 1.0;
    const float distribution = alpha2 / max(VICE_TERRAIN_PI * denominator * denominator, 0.0001);
    const float k = (roughness + 1.0) * (roughness + 1.0) * 0.125;
    const float gv = ndv / max(ndv * (1.0 - k) + k, 0.001);
    const float gl = ndl / max(ndl * (1.0 - k) + k, 0.001);
    const float3 fresnel = vice_terrain_fresnel(vdh);
    const float3 specular = distribution * gv * gl * fresnel / max(4.0 * ndv * max(ndl, 0.001), 0.001);
    const float3 diffuse = (1.0 - fresnel) * albedo / VICE_TERRAIN_PI;
    const float3 world_light = normalize(float3(
        dot(camera_to_world_row0.xyz, light_direction),
        dot(camera_to_world_row1.xyz, light_direction),
        dot(camera_to_world_row2.xyz, light_direction)));
    const float cloud_shadow = vice_cloud_shadow_visibility(world_position, world_light);
    const float sun_shadow = vice_terrain_contact_shadow(world_position, max(-input.camera_position.z, 0.0));
    const float normalized_turbidity = saturate(weather_environment_parameters.y);
    const float mie_turbidity_scale = clamp((1.0 + 7.0 * normalized_turbidity) / 2.0, 0.25, 8.0);
    const float3 solar_transmittance = (spherical && sky_irradiance.w < 0.5)
        ? vice_terrain_lut_sample(atmosphere_transmittance, terrain_height,
            dot(world_light, local_up))
        : float3(1.0, 1.0, 1.0);
    const float3 direct = (diffuse + specular) * max(sun_color_ambient.rgb, 0.0) *
        solar_transmittance * max(sun_direction_intensity.w, 0.0) *
        ndl * cloud_shadow * sun_shadow;
    const float hemisphere = saturate(dot(local_up, world_light) * 0.5 + 0.5);
    const float3 ambient_irradiance = max(sky_irradiance.rgb, 0.0) *
        lerp(0.65, 1.20, hemisphere);
    const float3 ambient = albedo * max(sun_color_ambient.w, 0.0) * ambient_irradiance;

    float3 transmittance = 1.0;
    float3 in_scattering = 0.0;
    if (spherical && sky_irradiance.w < 0.5) {
        const float camera_altitude = max(length(weather_planet_center.xyz) - planet_radius, 0.0);
        const float3 camera_up = normalize(-weather_planet_center.xyz);
        const float3 ray = normalize(world_position);
        const float camera_mu = dot(ray, camera_up);
        const float point_mu = dot(ray, local_up);
        const float3 from_camera = vice_terrain_lut_sample(atmosphere_transmittance, camera_altitude, camera_mu);
        const float3 to_point = vice_terrain_lut_sample(atmosphere_transmittance, terrain_height, point_mu);
        transmittance = saturate(from_camera / max(to_point, 0.0001));
        const float mean_altitude = max(0.5 * (camera_altitude + terrain_height), 0.0);
        const float rayleigh_density = exp(-mean_altitude / 8500.0);
        const float mie_density = exp(-mean_altitude / 1200.0) * mie_turbidity_scale;
        const float ozone_delta = (mean_altitude - 25000.0) / 15000.0;
        const float ozone_density = exp(-0.5 * ozone_delta * ozone_delta);
        const float3 beta_rayleigh = float3(5.8e-6, 1.35e-5, 3.31e-5) * rayleigh_density;
        const float3 beta_mie = float3(2.1e-5, 2.1e-5, 2.1e-5) * mie_density;
        const float3 beta_ozone = float3(0.72, 1.0, 0.18) * (6.5e-7 * ozone_density);
        const float3 extinction = beta_rayleigh + beta_mie + beta_ozone;
        const float mu = clamp(dot(ray, world_light), -1.0, 1.0);
        const float rayleigh_phase = (3.0 / (16.0 * VICE_TERRAIN_PI)) * (1.0 + mu * mu);
        const float mie_g = 0.76;
        const float mie_denominator = max(1.0 + mie_g * mie_g - 2.0 * mie_g * mu, 0.0001);
        const float mie_phase = ((1.0 - mie_g * mie_g) / (4.0 * VICE_TERRAIN_PI)) /
            pow(mie_denominator, 1.5);
        const float3 single_scattering = (beta_rayleigh * rayleigh_phase +
            beta_mie * mie_phase) / max(extinction, float3(1.0e-8, 1.0e-8, 1.0e-8));
        const float solar_visibility = smoothstep(-0.06, 0.025, dot(world_light, local_up));
        const float3 direct_sky = single_scattering * max(sun_color_ambient.rgb, 0.0) *
            max(sun_direction_intensity.w, 0.0) * (1.0 - transmittance) * solar_visibility;
        const float3 multiple = vice_terrain_lut_sample(atmosphere_multiscatter, camera_altitude,
            dot(world_light, camera_up));
        in_scattering = direct_sky + multiple * max(sun_color_ambient.rgb, 0.0) *
            (1.0 - transmittance) * max(sun_direction_intensity.w, 0.0) * solar_visibility;
    } else {
        const float camera_altitude = spherical
            ? max(length(weather_planet_center.xyz) - planet_radius, 0.0)
            : max(terrain_height, 0.0);
        const float rayleigh_density = exp(-camera_altitude / 8500.0);
        const float mie_density = exp(-camera_altitude / 1200.0) * mie_turbidity_scale;
        const float ozone_delta = (camera_altitude - 25000.0) / 15000.0;
        const float ozone_density = exp(-0.5 * ozone_delta * ozone_delta);
        const float extinction = 5.8e-6 * rayleigh_density +
            2.1e-5 * mie_density + 6.5e-7 * ozone_density;
        const float optical_depth = min(length(input.camera_position) * extinction, 80.0);
        transmittance = exp(-optical_depth);
        in_scattering = max(sky_irradiance.rgb, 0.0) *
            (1.0 - transmittance) * 0.35 * max(sun_direction_intensity.w, 0.0);
    }
    const float3 terrain_radiance = max((direct + ambient) * transmittance + in_scattering, 0.0);
    uint cloud_width = 1u;
    uint cloud_height = 1u;
    terrain_cloud_volume.GetDimensions(cloud_width, cloud_height);
    const int2 cloud_pixel = clamp(
        int2(input.position.xy), int2(0, 0),
        int2(max((int)cloud_width - 1, 0), max((int)cloud_height - 1, 0))
    );
    const float4 cloud = terrain_cloud_volume.Load(int3(cloud_pixel, 0));
    return float4(max(cloud.rgb + terrain_radiance * (1.0 - saturate(cloud.a)), 0.0), 1.0);
}
)";

constexpr std::string_view terrain_metal_source = R"(
#include <metal_stdlib>
using namespace metal;

constant float VICE_TERRAIN_PI = 3.14159265358979323846f;

struct PlanetaryTerrainFrame {
    float4x4 clip_from_body;
    float4x4 camera_from_body;
    float4 base_color_roughness;
    float4 sun_direction_intensity;
    float4 sun_color_ambient;
};

// The Metal backend binds vertex attributes at the Metal Shader Converter
// attribute base (11, see metal_shader_converter_vertex_attribute_base in
// engine/render/src/metal/rhi.mm) plus the layout shader_location, so these
// must be 11 + planetary_terrain_vertex_layout() shader_location (0, 1, 2).
struct PlanetaryTerrainVertexIn {
    float3 position [[attribute(11)]];
    float3 normal [[attribute(12)]];
    float2 uv [[attribute(13)]];
};

struct PlanetaryTerrainVertexOut {
    float4 position [[position]];
    float3 camera_position;
    float3 camera_normal;
    float2 uv;
};

vertex PlanetaryTerrainVertexOut vice_planetary_terrain_vs(
    PlanetaryTerrainVertexIn input [[stage_in]],
    constant PlanetaryTerrainFrame& frame [[buffer(0)]]
) {
    PlanetaryTerrainVertexOut output;
    const float4 local_position = float4(input.position, 1.0f);
    const float4 camera_position = frame.camera_from_body * local_position;
    output.position = frame.clip_from_body * local_position;
    output.camera_position = camera_position.xyz;
    // Metal has no float4x4 to float3x3 conversion constructor; build the
    // upper-left 3x3 from the first three columns explicitly.
    const float3x3 camera_from_body_rotation = float3x3(
        frame.camera_from_body[0].xyz,
        frame.camera_from_body[1].xyz,
        frame.camera_from_body[2].xyz);
    output.camera_normal = normalize(camera_from_body_rotation * input.normal);
    output.uv = input.uv;
    return output;
}


struct PlanetaryTerrainWeather {
    float4 cloud_shadow_parameters;
    float4 cloud_shadow_animation;
    float4 cloud_shadow_camera;
    float4 weather_layer_parameters[5];
    float4 weather_layer_shape[5];
    float4 weather_layer_origin[5];
    float4 weather_environment_parameters;
    float4 weather_planet_center;
    float4 camera_to_world_row0;
    float4 camera_to_world_row1;
    float4 camera_to_world_row2;
    float4x4 sun_shadow_view_projection[4];
    float4 sun_shadow_cascade_splits;
    float4 sun_shadow_metadata;
    float4 sun_shadow_quality_parameters;
    float4 sky_irradiance;
    float4 surface_state_parameters;
};

float vice_cloud_hash(float2 p, constant PlanetaryTerrainWeather& f) {
    p = p - floor(p / 32.0f) * 32.0f;
    return fract(sin(dot(p, float2(127.1f, 311.7f))) * 43758.5453f);
}

float vice_cloud_value_noise(float2 p, constant PlanetaryTerrainWeather& f) {
    const float2 cell = floor(p);
    float2 fr = fract(p);
    fr = fr * fr * (3.0f - 2.0f * fr);
    const float a = vice_cloud_hash(cell, f);
    const float b = vice_cloud_hash(cell + float2(1.0f, 0.0f), f);
    const float c = vice_cloud_hash(cell + float2(0.0f, 1.0f), f);
    const float d = vice_cloud_hash(cell + float2(1.0f, 1.0f), f);
    return mix(mix(a, b, fr.x), mix(c, d, fr.x), fr.y);
}

float vice_cloud_density(float2 world_xz, constant PlanetaryTerrainWeather& f) {
    const float2 p = world_xz * max(f.cloud_shadow_parameters.w, 0.000001f);
    const float n0 = vice_cloud_value_noise(p, f);
    const float n1 = vice_cloud_value_noise(p * 2.0f + float2(19.7f, -11.3f), f);
    const float n2 = vice_cloud_value_noise(p * 4.0f + float2(-7.1f, 31.9f), f);
    const float density = n0 * 0.58f + n1 * 0.29f + n2 * 0.13f;
    const float coverage = pow(clamp(f.cloud_shadow_parameters.x, 0.0f, 1.0f), 1.6f);
    const float threshold = mix(1.0f, 0.0f, coverage);
    return smoothstep(threshold - 0.05f, threshold + 0.05f, density);
}

float vice_weather_cloud_hash3(float3 p, constant PlanetaryTerrainWeather& f) {
    p = p - floor(p / 32.0f) * 32.0f;
    float3 q = fract(p * 0.1031f);
    q += dot(q, q.yzx + 33.33f);
    return fract((q.x + q.y) * q.z);
}

float vice_weather_cloud_noise3(float3 p, constant PlanetaryTerrainWeather& f) {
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

float vice_weather_cloud_vertical_profile(float height, uint type, constant PlanetaryTerrainWeather& f) {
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
float vice_weather_altitude_at(float3 relative_position, constant PlanetaryTerrainWeather& f) {
    const float radius = max(f.weather_environment_parameters.w, 100000.0f);
    if (f.weather_planet_center.w > 0.5f) {
        return length(relative_position - f.weather_planet_center.xyz) - radius;
    }
    return relative_position.y + f.cloud_shadow_camera.x +
        dot(relative_position.xz, relative_position.xz) / (2.0f * radius);
}

float3 vice_weather_local_up(float3 relative_position, constant PlanetaryTerrainWeather& f) {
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
    constant PlanetaryTerrainWeather& f) {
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

float vice_weather_cloud_density(float3 relative_position, float receiver_height, uint layer_index, constant PlanetaryTerrainWeather& f) {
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
float vice_weather_cloud_shadow_visibility(float3 world_position, float3 sun_direction, constant PlanetaryTerrainWeather& f) {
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

float vice_cloud_shadow_visibility(float3 world_position, float3 sun_direction, constant PlanetaryTerrainWeather& f) {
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

float3 vice_terrain_fresnel(float cosine) {
    const float grazing = pow(clamp(1.0f - cosine, 0.0f, 1.0f), 5.0f);
    return float3(0.04f) + float3(0.96f) * grazing;
}

float3 vice_terrain_lut_sample(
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
float vice_terrain_shadow_depth(
    uint cascade, uint2 pixel,
    depth2d<float> s0, depth2d<float> s1,
    depth2d<float> s2, depth2d<float> s3
) {
    if (cascade == 0U) return s0.read(pixel);
    if (cascade == 1U) return s1.read(pixel);
    if (cascade == 2U) return s2.read(pixel);
    return s3.read(pixel);
}
float vice_terrain_contact_shadow(
    float3 world_position, float view_depth, constant PlanetaryTerrainWeather& weather,
    depth2d<float> s0, depth2d<float> s1,
    depth2d<float> s2, depth2d<float> s3
) {
    if (weather.sun_shadow_metadata.x < 0.5f || view_depth > weather.sun_shadow_cascade_splits.w) return 1.0f;
    const uint cascade = view_depth <= weather.sun_shadow_cascade_splits.x ? 0U :
        (view_depth <= weather.sun_shadow_cascade_splits.y ? 1U :
        (view_depth <= weather.sun_shadow_cascade_splits.z ? 2U : 3U));
    const float4 clip = weather.sun_shadow_view_projection[cascade] * float4(world_position, 1.0f);
    if (abs(clip.w) < 1.0e-6f) return 1.0f;
    const float3 projected = clip.xyz / clip.w;
    if (projected.z < 0.0f || projected.z > 1.0f) return 1.0f;
    const float2 uv = float2(projected.x * 0.5f + 0.5f, projected.y * -0.5f + 0.5f);
    if (any(uv <= 0.0f) || any(uv >= 1.0f)) return 1.0f;
    uint width = s0.get_width(), height = s0.get_height();
    if (cascade == 1U) { width = s1.get_width(); height = s1.get_height(); }
    if (cascade == 2U) { width = s2.get_width(); height = s2.get_height(); }
    if (cascade == 3U) { width = s3.get_width(); height = s3.get_height(); }
    const float texel = 1.0f / max(float(width), 1.0f);
    // World-space receiver bias (Metal matrices index columns).
    float4x4 terrain_shadow_matrix = weather.sun_shadow_view_projection[cascade];
    const float3 terrain_depth_axis = float3(terrain_shadow_matrix[0].z, terrain_shadow_matrix[1].z, terrain_shadow_matrix[2].z);
    const float terrain_depth_per_metre = max(length(terrain_depth_axis), 0.00001f);
    const float3 terrain_x_axis = float3(terrain_shadow_matrix[0].x, terrain_shadow_matrix[1].x, terrain_shadow_matrix[2].x);
    const float terrain_texel_metres = 2.0f * texel / max(length(terrain_x_axis), 0.00001f);
    const float bias = terrain_depth_per_metre * max(0.015f, 0.75f * terrain_texel_metres);
    const uint blockers_to_sample = uint(clamp(round(weather.sun_shadow_quality_parameters.z), 4.0f, 12.0f));
    const float search_radius = max(weather.sun_shadow_metadata.z, 0.5f) * texel;
    float blocker_sum = 0.0f;
    uint blockers = 0U;
    for (uint i = 0U; i < blockers_to_sample; ++i) {
        const float angle = (float(i) + 0.5f) * 2.39996323f;
        const float radius = sqrt((float(i) + 0.5f) / float(blockers_to_sample)) * search_radius;
        const float2 tap = clamp(uv + float2(cos(angle), sin(angle)) * radius,
            texel * 0.5f, 1.0f - texel * 0.5f);
        const uint2 pixel = uint2(clamp(tap * float2(width, height),
            float2(0.0f), float2(width - 1U, height - 1U)));
        const float depth = vice_terrain_shadow_depth(cascade, pixel, s0, s1, s2, s3);
        if (projected.z - bias > depth) { blocker_sum += depth; ++blockers; }
    }
    if (blockers == 0U) return 1.0f;
    const float blocker_distance = max(projected.z - blocker_sum / float(blockers), 0.0f);
    const float penumbra = clamp(blocker_distance *
        tan(clamp(weather.sun_shadow_metadata.y, 0.00001f, 0.2f)) * 100.0f,
        0.25f, max(weather.sun_shadow_metadata.w, 0.25f));
    const uint samples = uint(clamp(round(weather.sun_shadow_quality_parameters.w), 4.0f, 16.0f));
    float visibility = 0.0f;
    for (uint i = 0U; i < samples; ++i) {
        const float angle = (float(i) + 0.5f) * 2.39996323f;
        const float radius = sqrt((float(i) + 0.5f) / float(samples)) * penumbra * texel;
        const float2 tap = clamp(uv + float2(cos(angle), sin(angle)) * radius,
            texel * 0.5f, 1.0f - texel * 0.5f);
        const uint2 pixel = uint2(clamp(tap * float2(width, height),
            float2(0.0f), float2(width - 1U, height - 1U)));
        visibility += projected.z - bias <= vice_terrain_shadow_depth(cascade, pixel, s0, s1, s2, s3) ? 1.0f : 0.0f;
    }
    return visibility / max(float(samples), 1.0f);
}

fragment float4 vice_planetary_terrain_fs(
    PlanetaryTerrainVertexOut input [[stage_in]],
    constant PlanetaryTerrainFrame& frame [[buffer(0)]],
    constant PlanetaryTerrainWeather& weather [[buffer(1)]],
    texture2d<float, access::read> atmosphere_transmittance [[texture(0)]],
    texture2d<float, access::read> atmosphere_multiscatter [[texture(1)]],
    depth2d<float> shadow0 [[texture(2)]],
    depth2d<float> shadow1 [[texture(3)]],
    depth2d<float> shadow2 [[texture(4)]],
    depth2d<float> shadow3 [[texture(5)]],
    texture2d<float, access::read> cloud_volume [[texture(6)]]
) {
    const float3 normal = normalize(input.camera_normal);
    const float3 view_direction = normalize(-input.camera_position);
    const float3 light_direction = normalize(frame.sun_direction_intensity.xyz);
    const float3 half_direction = normalize(view_direction + light_direction);
    const float3 world_position = float3(
        dot(weather.camera_to_world_row0.xyz, input.camera_position),
        dot(weather.camera_to_world_row1.xyz, input.camera_position),
        dot(weather.camera_to_world_row2.xyz, input.camera_position));
    const float3 world_normal = normalize(float3(
        dot(weather.camera_to_world_row0.xyz, normal),
        dot(weather.camera_to_world_row1.xyz, normal),
        dot(weather.camera_to_world_row2.xyz, normal)));
    const bool spherical = weather.weather_planet_center.w > 0.5f;
    const float3 radial = world_position - weather.weather_planet_center.xyz;
    const float planet_radius = max(weather.weather_environment_parameters.w, 100000.0f);
    const float terrain_height = spherical ? length(radial) - planet_radius
        : world_position.y + weather.cloud_shadow_camera.x;
    const float3 local_up = spherical ? normalize(radial) : float3(0.0f, 1.0f, 0.0f);
    const float slope = clamp(dot(world_normal, local_up), 0.0f, 1.0f);
    const float rock = clamp(1.0f - smoothstep(0.54f, 0.88f, slope), 0.0f, 1.0f);
    const float snow = smoothstep(3800.0f, 6200.0f, terrain_height) * smoothstep(0.66f, 0.92f, slope);
    const float sand = (1.0f - smoothstep(40.0f, 520.0f, terrain_height)) * smoothstep(0.62f, 0.94f, slope);
    const float grass = max(1.0f - rock - snow - sand, 0.0f);
    const float total = max(rock + snow + sand + grass, 0.001f);
    const float3 tint = max(frame.base_color_roughness.rgb, float3(0.0f)) / float3(0.32f, 0.34f, 0.30f);
    const float3 biome_albedo = tint * (
        float3(0.24f, 0.23f, 0.20f) * (rock / total) +
        float3(0.68f, 0.59f, 0.40f) * (sand / total) +
        float3(0.20f, 0.29f, 0.14f) * (grass / total) +
        float3(0.78f, 0.83f, 0.88f) * (snow / total));
    const float soil_moisture = clamp(weather.surface_state_parameters.x, 0.0f, 1.0f);
    const float canopy_wetness = clamp(weather.surface_state_parameters.y, 0.0f, 1.0f);
    const float persistent_snow = clamp(weather.surface_state_parameters.z, 0.0f, 1.0f);
    const float surface_ice = clamp(weather.surface_state_parameters.w, 0.0f, 1.0f);
    const float wetness = clamp(soil_moisture * 0.72f + canopy_wetness * 0.28f, 0.0f, 1.0f);
    const float snow_surface = clamp(persistent_snow * (1.0f - rock) *
        smoothstep(0.22f, 0.82f, slope), 0.0f, 1.0f);
    const float ice_surface = clamp(surface_ice * smoothstep(0.22f, 0.82f, slope), 0.0f, 1.0f);
    const float exposed_ground = (1.0f - snow_surface) * (1.0f - ice_surface);
    const float3 wet_albedo = biome_albedo *
        (1.0f - 0.28f * wetness * exposed_ground);
    const float3 snow_albedo = tint * float3(0.82f, 0.87f, 0.92f);
    const float3 ice_albedo = tint * float3(0.69f, 0.78f, 0.86f);
    const float3 albedo = mix(mix(wet_albedo, snow_albedo, snow_surface * 0.82f),
        ice_albedo, ice_surface * 0.68f);
    float roughness = clamp(frame.base_color_roughness.w *
        (rock * 1.03f + sand * 0.92f + grass * 1.02f + snow * 1.08f), 0.045f, 1.0f);
    roughness = mix(roughness, min(0.98f, roughness * 1.12f), snow_surface * 0.75f);
    roughness = mix(roughness, max(0.10f, roughness * 0.38f), wetness * exposed_ground);
    roughness = mix(roughness, 0.12f, ice_surface * 0.85f);
    const float alpha = roughness * roughness;
    const float alpha2 = alpha * alpha;
    const float ndl = clamp(dot(normal, light_direction), 0.0f, 1.0f);
    const float ndv = max(clamp(dot(normal, view_direction), 0.0f, 1.0f), 0.001f);
    const float ndh = clamp(dot(normal, half_direction), 0.0f, 1.0f);
    const float vdh = clamp(dot(view_direction, half_direction), 0.0f, 1.0f);
    const float denominator = ndh * ndh * (alpha2 - 1.0f) + 1.0f;
    const float distribution = alpha2 / max(VICE_TERRAIN_PI * denominator * denominator, 0.0001f);
    const float k = (roughness + 1.0f) * (roughness + 1.0f) * 0.125f;
    const float gv = ndv / max(ndv * (1.0f - k) + k, 0.001f);
    const float gl = ndl / max(ndl * (1.0f - k) + k, 0.001f);
    const float3 fresnel = vice_terrain_fresnel(vdh);
    const float3 specular = distribution * gv * gl * fresnel / max(4.0f * ndv * max(ndl, 0.001f), 0.001f);
    const float3 diffuse = (1.0f - fresnel) * albedo / VICE_TERRAIN_PI;
    const float3 world_light = normalize(float3(
        dot(weather.camera_to_world_row0.xyz, light_direction),
        dot(weather.camera_to_world_row1.xyz, light_direction),
        dot(weather.camera_to_world_row2.xyz, light_direction)));
    const float cloud_shadow = vice_cloud_shadow_visibility(world_position, world_light, weather);
    const float sun_shadow = vice_terrain_contact_shadow(world_position, max(-input.camera_position.z, 0.0f),
        weather, shadow0, shadow1, shadow2, shadow3);
    const float normalized_turbidity = clamp(weather.weather_environment_parameters.y, 0.0f, 1.0f);
    const float mie_turbidity_scale = clamp((1.0f + 7.0f * normalized_turbidity) / 2.0f, 0.25f, 8.0f);
    const float3 solar_transmittance = (spherical && weather.sky_irradiance.w < 0.5f)
        ? vice_terrain_lut_sample(atmosphere_transmittance, terrain_height,
            dot(world_light, local_up))
        : float3(1.0f);
    const float3 direct = (diffuse + specular) * max(frame.sun_color_ambient.rgb, float3(0.0f)) *
        solar_transmittance * max(frame.sun_direction_intensity.w, 0.0f) *
        ndl * cloud_shadow * sun_shadow;
    const float hemisphere = clamp(dot(local_up, world_light) * 0.5f + 0.5f, 0.0f, 1.0f);
    const float3 ambient = albedo * max(frame.sun_color_ambient.w, 0.0f) *
        max(weather.sky_irradiance.rgb, float3(0.0f)) * mix(0.65f, 1.20f, hemisphere);
    float3 transmittance = 1.0f;
    float3 in_scattering = 0.0f;
    if (spherical && weather.sky_irradiance.w < 0.5f) {
        const float camera_altitude = max(length(weather.weather_planet_center.xyz) - planet_radius, 0.0f);
        const float3 camera_up = normalize(-weather.weather_planet_center.xyz);
        const float3 ray = normalize(world_position);
        const float camera_mu = dot(ray, camera_up);
        const float point_mu = dot(ray, local_up);
        const float3 from_camera = vice_terrain_lut_sample(atmosphere_transmittance, camera_altitude, camera_mu);
        const float3 to_point = vice_terrain_lut_sample(atmosphere_transmittance, terrain_height, point_mu);
        transmittance = clamp(from_camera / max(to_point, 0.0001f), 0.0f, 1.0f);
        const float mean_altitude = max(0.5f * (camera_altitude + terrain_height), 0.0f);
        const float rayleigh_density = exp(-mean_altitude / 8500.0f);
        const float mie_density = exp(-mean_altitude / 1200.0f) * mie_turbidity_scale;
        const float ozone_delta = (mean_altitude - 25000.0f) / 15000.0f;
        const float ozone_density = exp(-0.5f * ozone_delta * ozone_delta);
        const float3 beta_rayleigh = float3(5.8e-6f, 1.35e-5f, 3.31e-5f) * rayleigh_density;
        const float3 beta_mie = float3(2.1e-5f) * mie_density;
        const float3 beta_ozone = float3(0.72f, 1.0f, 0.18f) * (6.5e-7f * ozone_density);
        const float3 extinction = beta_rayleigh + beta_mie + beta_ozone;
        const float mu = clamp(dot(ray, world_light), -1.0f, 1.0f);
        const float rayleigh_phase = (3.0f / (16.0f * VICE_TERRAIN_PI)) * (1.0f + mu * mu);
        const float mie_g = 0.76f;
        const float mie_denominator = max(1.0f + mie_g * mie_g - 2.0f * mie_g * mu, 0.0001f);
        const float mie_phase = ((1.0f - mie_g * mie_g) / (4.0f * VICE_TERRAIN_PI)) /
            pow(mie_denominator, 1.5f);
        const float3 single_scattering = (beta_rayleigh * rayleigh_phase +
            beta_mie * mie_phase) / max(extinction, float3(1.0e-8f));
        const float solar_visibility = smoothstep(-0.06f, 0.025f, dot(world_light, local_up));
        const float3 direct_sky = single_scattering * max(frame.sun_color_ambient.rgb, float3(0.0f)) *
            max(frame.sun_direction_intensity.w, 0.0f) * (1.0f - transmittance) * solar_visibility;
        const float3 multiple = vice_terrain_lut_sample(atmosphere_multiscatter, camera_altitude,
            dot(world_light, camera_up));
        in_scattering = direct_sky + multiple * max(frame.sun_color_ambient.rgb, float3(0.0f)) *
            (1.0f - transmittance) * max(frame.sun_direction_intensity.w, 0.0f) * solar_visibility;
    } else {
        const float camera_altitude = spherical
            ? max(length(weather.weather_planet_center.xyz) - planet_radius, 0.0f)
            : max(terrain_height, 0.0f);
        const float rayleigh_density = exp(-camera_altitude / 8500.0f);
        const float mie_density = exp(-camera_altitude / 1200.0f) * mie_turbidity_scale;
        const float ozone_delta = (camera_altitude - 25000.0f) / 15000.0f;
        const float ozone_density = exp(-0.5f * ozone_delta * ozone_delta);
        const float extinction = 5.8e-6f * rayleigh_density +
            2.1e-5f * mie_density + 6.5e-7f * ozone_density;
        const float optical_depth = min(length(input.camera_position) * extinction, 80.0f);
        transmittance = exp(-optical_depth);
        in_scattering = max(weather.sky_irradiance.rgb, float3(0.0f)) *
            (1.0f - transmittance) * 0.35f * max(frame.sun_direction_intensity.w, 0.0f);
    }
    const float3 terrain_radiance = max((direct + ambient) * transmittance + in_scattering, float3(0.0f));
    const uint2 cloud_pixel = min(
        uint2(input.position.xy),
        uint2(max(cloud_volume.get_width(), 1U) - 1U, max(cloud_volume.get_height(), 1U) - 1U)
    );
    const float4 cloud = cloud_volume.read(cloud_pixel);
    return float4(max(cloud.rgb + terrain_radiance * (1.0f - clamp(cloud.a, 0.0f, 1.0f)), float3(0.0f)), 1.0f);
}
)";

constexpr std::string_view terrain_motion_hlsl_source = R"(
cbuffer PlanetaryTerrainMotionFrame : register(b0, space0) {
    float4x4 current_clip_from_body;
    float4x4 previous_clip_from_body;
};

struct PlanetaryTerrainMotionVertexIn {
    float3 position : POSITION0;
    float3 normal : NORMAL0;
    float2 uv : TEXCOORD0;
};

struct PlanetaryTerrainMotionVertexOut {
    float4 position : SV_Position;
    float4 current_clip : TEXCOORD0;
    float4 previous_clip : TEXCOORD1;
};

PlanetaryTerrainMotionVertexOut vice_planetary_terrain_motion_vs(
    PlanetaryTerrainMotionVertexIn input
) {
    PlanetaryTerrainMotionVertexOut output;
    const float4 local_position = float4(input.position, 1.0);
    output.current_clip = mul(current_clip_from_body, local_position);
    output.previous_clip = mul(previous_clip_from_body, local_position);
    output.position = output.current_clip;
    output.position.z -= 1.1920928955e-7 * output.position.w;
    return output;
}

float4 vice_planetary_terrain_motion_fs(
    PlanetaryTerrainMotionVertexOut input
) : SV_Target0 {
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

constexpr std::string_view terrain_motion_metal_source = R"(
#include <metal_stdlib>
using namespace metal;

struct PlanetaryTerrainMotionFrame {
    float4x4 current_clip_from_body;
    float4x4 previous_clip_from_body;
};

// Attribute indices follow the Metal Shader Converter attribute base (11)
// plus the layout shader_location, matching PlanetaryTerrainVertexIn.
struct PlanetaryTerrainMotionVertexIn {
    float3 position [[attribute(11)]];
    float3 normal [[attribute(12)]];
    float2 uv [[attribute(13)]];
};

struct PlanetaryTerrainMotionVertexOut {
    float4 position [[position]];
    float4 current_clip;
    float4 previous_clip;
};

vertex PlanetaryTerrainMotionVertexOut vice_planetary_terrain_motion_vs(
    PlanetaryTerrainMotionVertexIn input [[stage_in]],
    constant PlanetaryTerrainMotionFrame& frame [[buffer(0)]]
) {
    PlanetaryTerrainMotionVertexOut output;
    const float4 local_position = float4(input.position, 1.0f);
    output.current_clip = frame.current_clip_from_body * local_position;
    output.previous_clip = frame.previous_clip_from_body * local_position;
    output.position = output.current_clip;
    output.position.z -= 1.1920928955e-7f * output.position.w;
    return output;
}

fragment float4 vice_planetary_terrain_motion_fs(
    PlanetaryTerrainMotionVertexOut input [[stage_in]]
) {
    const float current_w = abs(input.current_clip.w) > 0.000001f
        ? input.current_clip.w
        : (input.current_clip.w < 0.0f ? -0.000001f : 0.000001f);
    const float previous_w = abs(input.previous_clip.w) > 0.000001f
        ? input.previous_clip.w
        : (input.previous_clip.w < 0.0f ? -0.000001f : 0.000001f);
    const float2 current_ndc = input.current_clip.xy / current_w;
    const float2 previous_ndc = input.previous_clip.xy / previous_w;
    const float2 velocity = (current_ndc - previous_ndc) * float2(0.5f, -0.5f);
    return float4(velocity, input.previous_clip.w, 1.0f);
}
)";

void set_diagnostics(std::string* const diagnostics, std::string message) {
    if (diagnostics != nullptr) *diagnostics = std::move(message);
}

[[nodiscard]] bool finite(const math::Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] bool finite(const math::Mat4& value) noexcept {
    return std::all_of(value.values.begin(), value.values.end(),
        [](const float component) { return std::isfinite(component); });
}

[[nodiscard]] bool finite(const world::GlobalPosition value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] bool valid_rotation_matrix(const math::Mat4& value) noexcept {
    constexpr float tolerance = 2.0e-3F;
    if (!finite(value) ||
        std::abs(value(3U, 0U)) > tolerance ||
        std::abs(value(3U, 1U)) > tolerance ||
        std::abs(value(3U, 2U)) > tolerance ||
        std::abs(value(0U, 3U)) > tolerance ||
        std::abs(value(1U, 3U)) > tolerance ||
        std::abs(value(2U, 3U)) > tolerance ||
        std::abs(value(3U, 3U) - 1.0F) > tolerance) {
        return false;
    }
    for (std::size_t left = 0U; left < 3U; ++left) {
        for (std::size_t right = 0U; right < 3U; ++right) {
            float dot = 0.0F;
            for (std::size_t axis = 0U; axis < 3U; ++axis) {
                dot += value(axis, left) * value(axis, right);
            }
            const float expected = left == right ? 1.0F : 0.0F;
            if (std::abs(dot - expected) > tolerance) return false;
        }
    }
    const float determinant =
        value(0U, 0U) * (value(1U, 1U) * value(2U, 2U) - value(1U, 2U) * value(2U, 1U)) -
        value(0U, 1U) * (value(1U, 0U) * value(2U, 2U) - value(1U, 2U) * value(2U, 0U)) +
        value(0U, 2U) * (value(1U, 0U) * value(2U, 1U) - value(1U, 1U) * value(2U, 0U));
    return std::abs(determinant - 1.0F) <= tolerance;
}

[[nodiscard]] std::optional<math::Quat> to_math_quaternion(
    const world::PlanetaryQuaternion value
) noexcept {
    math::Quat result{
        static_cast<float>(value.x),
        static_cast<float>(value.y),
        static_cast<float>(value.z),
        static_cast<float>(value.w),
    };
    if (!std::isfinite(result.x) || !std::isfinite(result.y) ||
        !std::isfinite(result.z) || !std::isfinite(result.w)) {
        return std::nullopt;
    }
    const float length_squared = result.x * result.x + result.y * result.y +
        result.z * result.z + result.w * result.w;
    if (!std::isfinite(length_squared) || length_squared <= 1.0e-8F) {
        return std::nullopt;
    }
    const float inverse_length = 1.0F / std::sqrt(length_squared);
    result.x *= inverse_length;
    result.y *= inverse_length;
    result.z *= inverse_length;
    result.w *= inverse_length;
    return result;
}

[[nodiscard]] bool valid_material(const PlanetaryTerrainMaterial& material) noexcept {
    return finite(material.base_color) &&
        material.base_color.x >= 0.0F && material.base_color.x <= 1.0F &&
        material.base_color.y >= 0.0F && material.base_color.y <= 1.0F &&
        material.base_color.z >= 0.0F && material.base_color.z <= 1.0F &&
        std::isfinite(material.roughness) &&
        material.roughness >= 0.045F && material.roughness <= 1.0F &&
        finite(material.sun_direction_camera) &&
        math::dot(material.sun_direction_camera, material.sun_direction_camera) > 1.0e-8F &&
        std::isfinite(material.sun_intensity) && material.sun_intensity >= 0.0F &&
        finite(material.sun_color) &&
        material.sun_color.x >= 0.0F && material.sun_color.y >= 0.0F &&
        material.sun_color.z >= 0.0F &&
        std::isfinite(material.ambient_intensity) && material.ambient_intensity >= 0.0F;
}

[[nodiscard]] bool make_terrain_transforms(
    const PlanetaryTerrainGpuTile& tile,
    const world::PlanetaryBodyDesc& body,
    const world::PlanetaryBodyPose& pose,
    const PlanetaryTerrainCameraFrame& camera,
    const double maximum_anchor_distance_m,
    math::Mat4& camera_from_body,
    math::Mat4& clip_from_body,
    std::string& diagnostics
) {
    if (!world::planetary_body_desc_valid(body) ||
        pose.body_id != body.id || pose.center != body.center ||
        !world::planetary_quaternion_valid(pose.body_to_global) ||
        !world::finite(camera.camera_position) || !finite(camera.clip_from_camera) ||
        !valid_rotation_matrix(camera.world_to_camera_rotation)) {
        diagnostics = "Invalid body pose or camera frame for planetary terrain transform.";
        return false;
    }
    const auto rotation = to_math_quaternion(pose.body_to_global);
    if (!rotation) {
        diagnostics = "Planetary body orientation cannot be represented by the terrain renderer.";
        return false;
    }
    const auto anchor_global = world::body_fixed_to_global(
        body, pose, tile.body_fixed_anchor()
    );
    const auto anchor_relative = anchor_global
        ? world::to_local_position(*anchor_global, camera.camera_position)
        : std::nullopt;
    if (!anchor_global || !anchor_relative) {
        diagnostics = "Could not rebase the planetary terrain tile anchor to the camera.";
        return false;
    }
    const double distance = std::hypot(
        std::hypot(static_cast<double>(anchor_relative->x),
                   static_cast<double>(anchor_relative->y)),
        static_cast<double>(anchor_relative->z)
    );
    if (!std::isfinite(distance) || distance > maximum_anchor_distance_m) {
        diagnostics = "Planetary terrain tile anchor exceeds the camera-relative precision budget.";
        return false;
    }
    const math::Vec3 anchor_world_relative{
        anchor_relative->x, anchor_relative->y, anchor_relative->z
    };
    camera_from_body = math::multiply(
        camera.world_to_camera_rotation,
        math::multiply(
            math::translation(anchor_world_relative),
            math::rotation(*rotation)
        )
    );
    clip_from_body = math::multiply(camera.clip_from_camera, camera_from_body);
    if (!finite(camera_from_body) || !finite(clip_from_body)) {
        diagnostics = "Planetary terrain camera transform overflowed float precision.";
        return false;
    }
    return true;
}

[[nodiscard]] bool terrain_tile_is_ancestor(
    const world::PlanetaryTerrainTileId& ancestor,
    const world::PlanetaryTerrainTileId& descendant
) noexcept {
    if (ancestor.body != descendant.body || ancestor.face != descendant.face ||
        ancestor.level > descendant.level) {
        return false;
    }
    const auto shift = static_cast<std::uint8_t>(descendant.level - ancestor.level);
    return (descendant.x >> shift) == ancestor.x &&
        (descendant.y >> shift) == ancestor.y;
}

[[nodiscard]] std::size_t count_uncovered_tiles(
    const std::span<const world::PlanetaryTerrainTileId> requested,
    const std::vector<const PlanetaryTerrainGpuTile*>& resolved
) noexcept {
    std::size_t missing = 0U;
    for (const auto& tile : requested) {
        const bool covered = std::any_of(
            resolved.begin(), resolved.end(),
            [&](const PlanetaryTerrainGpuTile* gpu_tile) {
                return gpu_tile != nullptr && terrain_tile_is_ancestor(gpu_tile->tile(), tile);
            }
        );
        if (!covered) ++missing;
    }
    return missing;
}

} // namespace

namespace {

[[nodiscard]] bool ensure_atmosphere_luts(
    render::Device& device, float radius_m, float turbidity, RenderQualityTier tier,
    std::unique_ptr<render::Texture>& trans_texture,
    std::unique_ptr<render::Texture>& multi_texture,
    float& cached_radius, float& cached_turbidity, RenderQualityTier& cached_tier,
    std::string* diagnostics
) {
    radius_m = std::max(radius_m, 100'000.0f);
    turbidity = std::clamp(turbidity, 0.1f, 8.0f);
    if (trans_texture && multi_texture && std::abs(cached_radius - radius_m) < 0.5f &&
        std::abs(cached_turbidity - turbidity) < 0.001f && cached_tier == tier) return true;
    PlanetaryAtmosphereProfile profile;
    profile.planet_radius_m = radius_m;
    profile.turbidity = turbidity;
    profile.mie_strength = 0.35f; // turbidity is applied once by the LUT integrator.
    PlanetaryAtmosphereLutData lut;
    if (!build_planetary_atmosphere_luts(profile, lut, tier, diagnostics)) return false;
    auto trans = create_atmosphere_lut_texture(device,
        lut.transmittance_width, lut.transmittance_height,
        "VICE planetary atmosphere transmittance");
    auto multi = create_atmosphere_lut_texture(device,
        lut.multiscatter_width, lut.multiscatter_height,
        "VICE planetary atmosphere multiple scattering");
    if (!trans || !multi) {
        if (diagnostics) *diagnostics = "Could not allocate planetary atmosphere LUTs.";
        return false;
    }
    const auto encode = [](const auto& texels) {
        std::vector<std::uint16_t> pixels(texels.size() * 4U);
        for (std::size_t i = 0U; i < texels.size(); ++i)
            for (std::size_t c = 0U; c < 4U; ++c)
                pixels[i * 4U + c] = float_to_half(texels[i][c]);
        return pixels;
    };
    const auto trans_pixels = encode(lut.transmittance);
    const auto multi_pixels = encode(lut.multiscatter);
    if (!trans->write_2d(std::as_bytes(std::span{trans_pixels}),
            lut.transmittance_width * 4U * sizeof(std::uint16_t), 0U) ||
        !multi->write_2d(std::as_bytes(std::span{multi_pixels}),
            lut.multiscatter_width * 4U * sizeof(std::uint16_t), 0U)) {
        if (diagnostics) *diagnostics = "Could not upload planetary atmosphere LUTs.";
        return false;
    }
    trans_texture = std::move(trans);
    multi_texture = std::move(multi);
    cached_radius = radius_m;
    cached_turbidity = turbidity;
    cached_tier = tier;
    if (diagnostics) diagnostics->clear();
    return true;
}
} // namespace

void PlanetaryAtmosphereGpuCache::reset() noexcept {
    for (auto& texture : transmittance_) texture.reset();
    for (auto& texture : multiscatter_) texture.reset();
    radius_m_.fill(0.0F);
    turbidity_.fill(0.0F);
    tier_.fill(RenderQualityTier::low);
}

bool PlanetaryAtmosphereGpuCache::update(
    render::Device& device,
    const float planet_radius_m,
    const float normalized_turbidity,
    const RenderQualityTier tier,
    const bool spherical,
    std::string* const diagnostics
) {
    const std::uint32_t slot = render::frame_upload_slot();
    if (slot >= render::max_frames_in_flight) {
        if (diagnostics) *diagnostics = "Planetary atmosphere upload slot is outside the in-flight ring.";
        return false;
    }
    if (device_ != nullptr && device_ != &device) reset();
    device_ = &device;

    if (!spherical || planetary_atmosphere_tier_plan(tier).analytic_only) {
        // Only release the active ring slot. Other slots may still be in flight;
        // they are reclaimed when those slots are safely reused on subsequent frames.
        transmittance_[slot].reset();
        multiscatter_[slot].reset();
        radius_m_[slot] = 0.0F;
        turbidity_[slot] = 0.0F;
        tier_[slot] = tier;
        if (diagnostics) diagnostics->clear();
        return true;
    }

    const float radius = std::max(planet_radius_m, 100'000.0F);
    const float turbidity = 1.0F + 7.0F * std::clamp(normalized_turbidity, 0.0F, 1.0F);
    const bool rebuild = !transmittance_[slot] || !multiscatter_[slot] ||
        std::abs(radius_m_[slot] - radius) >= 0.5F ||
        std::abs(turbidity_[slot] - turbidity) >= 0.001F ||
        tier_[slot] != tier;
    if (!ensure_atmosphere_luts(
            device, radius, turbidity, tier,
            transmittance_[slot], multiscatter_[slot],
            radius_m_[slot], turbidity_[slot], tier_[slot], diagnostics)) {
        return false;
    }
    if (rebuild) ++generation_;
    if (diagnostics) diagnostics->clear();
    return true;
}

PlanetaryAtmosphereGpuResources PlanetaryAtmosphereGpuCache::current() const noexcept {
    const std::uint32_t slot = render::frame_upload_slot();
    if (slot >= render::max_frames_in_flight) return {};
    return {
        .transmittance = transmittance_[slot].get(),
        .multiscatter = multiscatter_[slot].get(),
        .lut_enabled = transmittance_[slot] != nullptr && multiscatter_[slot] != nullptr,
    };
}

std::size_t PlanetaryAtmosphereGpuCache::allocated_texture_count() const noexcept {
    std::size_t count = 0U;
    for (const auto& texture : transmittance_) if (texture) ++count;
    for (const auto& texture : multiscatter_) if (texture) ++count;
    return count;
}

class PlanetaryTerrainRenderer::Impl final {
public:
    explicit Impl(const PlanetaryTerrainRenderSettings requested) : settings{requested} {
        config_valid = settings.maximum_draw_tiles > 0U &&
            settings.maximum_draw_tiles <= 4096U &&
            std::isfinite(settings.maximum_camera_relative_anchor_m) &&
            settings.maximum_camera_relative_anchor_m > 0.0 &&
            static_cast<std::uint64_t>(settings.maximum_draw_tiles) <=
                std::numeric_limits<std::uint64_t>::max() / constant_stride;
    }

    PlanetaryTerrainRenderSettings settings{};
    bool config_valid = false;
    render::Device* device = nullptr;
    std::unique_ptr<render::ShaderModule> vertex_shader;
    std::unique_ptr<render::ShaderModule> fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> pipeline;
    std::unique_ptr<render::GraphicsPipeline> depth_pipeline;
    std::unique_ptr<render::ShaderModule> motion_vertex_shader;
    std::unique_ptr<render::ShaderModule> motion_fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> motion_pipeline;
    std::unique_ptr<render::Buffer> frame_constants;
    std::unique_ptr<render::Buffer> motion_constants;
    std::unique_ptr<render::Buffer> weather_constants;
    std::unique_ptr<render::Texture> empty_cloud_volume;
    std::unique_ptr<render::Texture> empty_sun_shadow;
};

PlanetaryTerrainRenderer::PlanetaryTerrainRenderer(
    const PlanetaryTerrainRenderSettings settings
) : impl_{std::make_unique<Impl>(settings)} {}

PlanetaryTerrainRenderer::~PlanetaryTerrainRenderer() = default;

bool PlanetaryTerrainRenderer::initialize(
    render::Device& device,
    const render::TextureFormat color_format,
    std::string* const diagnostics
) {
    if (!valid() || color_format == render::TextureFormat::undefined) {
        set_diagnostics(diagnostics, "Invalid planetary terrain renderer settings or color format.");
        return false;
    }
    if (impl_->device != nullptr && impl_->device != &device) {
        set_diagnostics(diagnostics,
            "Planetary terrain renderer cannot migrate live resources between Devices.");
        return false;
    }

    const bool metal = device.backend() == render::Backend::metal;
    const auto language = metal
        ? render::ShaderSourceLanguage::metal
        : render::ShaderSourceLanguage::hlsl;

    render::ShaderModuleDesc vertex_desc;
    vertex_desc.stage = render::ShaderStage::vertex;
    vertex_desc.language = language;
    vertex_desc.source = metal ? terrain_metal_source : terrain_hlsl_source;
    vertex_desc.resources = terrain_shader_resources;
    vertex_desc.entry_point = "vice_planetary_terrain_vs";
    vertex_desc.debug_name = "VICE planetary terrain vertex";

    render::ShaderModuleDesc fragment_desc;
    fragment_desc.stage = render::ShaderStage::fragment;
    fragment_desc.language = language;
    fragment_desc.source = vertex_desc.source;
    fragment_desc.resources = terrain_fragment_shader_resources;
    fragment_desc.entry_point = "vice_planetary_terrain_fs";
    fragment_desc.debug_name = "VICE planetary terrain fragment";

    auto vertex_shader = device.create_shader_module(vertex_desc);
    auto fragment_shader = device.create_shader_module(fragment_desc);
    if (vertex_shader == nullptr || fragment_shader == nullptr ||
        vertex_shader->stage() != render::ShaderStage::vertex ||
        fragment_shader->stage() != render::ShaderStage::fragment) {
        set_diagnostics(diagnostics, "Could not create the planetary terrain shader pair.");
        return false;
    }

    const auto vertex_layout = planetary_terrain_vertex_layout();
    const std::array layouts{vertex_layout};
    render::GraphicsPipelineDesc pipeline_desc;
    pipeline_desc.vertex_shader = vertex_shader.get();
    pipeline_desc.fragment_shader = fragment_shader.get();
    pipeline_desc.color_format = color_format;
    pipeline_desc.cull_mode = render::CullMode::none;
    pipeline_desc.depth.format = render::TextureFormat::depth32_float;
    pipeline_desc.depth.test_enabled = true;
    pipeline_desc.depth.write_enabled = true;
    pipeline_desc.depth.compare = render::CompareOp::less_equal;
    pipeline_desc.vertex_buffers = layouts;
    pipeline_desc.debug_name = "VICE planetary terrain HDR pipeline";

    auto pipeline = device.create_graphics_pipeline(pipeline_desc);
    if (pipeline == nullptr) {
        set_diagnostics(diagnostics, "Could not create the planetary terrain HDR pipeline.");
        return false;
    }

    render::GraphicsPipelineDesc depth_pipeline_desc = pipeline_desc;
    depth_pipeline_desc.fragment_shader = nullptr;
    depth_pipeline_desc.color_format = render::TextureFormat::undefined;
    depth_pipeline_desc.depth.test_enabled = true;
    depth_pipeline_desc.depth.write_enabled = true;
    depth_pipeline_desc.depth.compare = render::CompareOp::less_equal;
    depth_pipeline_desc.debug_name = "VICE planetary terrain depth pipeline";
    auto depth_pipeline = device.create_graphics_pipeline(depth_pipeline_desc);
    if (depth_pipeline == nullptr) {
        set_diagnostics(diagnostics, "Could not create the planetary terrain depth pipeline.");
        return false;
    }

    render::ShaderModuleDesc motion_vertex_desc;
    motion_vertex_desc.stage = render::ShaderStage::vertex;
    motion_vertex_desc.language = language;
    motion_vertex_desc.source = metal ? terrain_motion_metal_source : terrain_motion_hlsl_source;
    motion_vertex_desc.resources = terrain_shader_resources;
    motion_vertex_desc.entry_point = "vice_planetary_terrain_motion_vs";
    motion_vertex_desc.debug_name = "VICE planetary terrain motion vertex";
    render::ShaderModuleDesc motion_fragment_desc;
    motion_fragment_desc.stage = render::ShaderStage::fragment;
    motion_fragment_desc.language = language;
    motion_fragment_desc.source = motion_vertex_desc.source;
    motion_fragment_desc.resources = terrain_shader_resources;
    motion_fragment_desc.entry_point = "vice_planetary_terrain_motion_fs";
    motion_fragment_desc.debug_name = "VICE planetary terrain motion fragment";
    auto motion_vertex_shader = device.create_shader_module(motion_vertex_desc);
    auto motion_fragment_shader = device.create_shader_module(motion_fragment_desc);
    if (motion_vertex_shader == nullptr || motion_fragment_shader == nullptr ||
        motion_vertex_shader->stage() != render::ShaderStage::vertex ||
        motion_fragment_shader->stage() != render::ShaderStage::fragment) {
        set_diagnostics(diagnostics, "Could not create the planetary terrain motion shader pair.");
        return false;
    }

    render::GraphicsPipelineDesc motion_pipeline_desc = pipeline_desc;
    motion_pipeline_desc.vertex_shader = motion_vertex_shader.get();
    motion_pipeline_desc.fragment_shader = motion_fragment_shader.get();
    motion_pipeline_desc.color_format = render::TextureFormat::rgba16_float;
    motion_pipeline_desc.depth.test_enabled = true;
    motion_pipeline_desc.depth.write_enabled = false;
    motion_pipeline_desc.depth.compare = render::CompareOp::less_equal;
    motion_pipeline_desc.debug_name = "VICE planetary terrain motion-vector pipeline";
    auto motion_pipeline = device.create_graphics_pipeline(motion_pipeline_desc);
    if (motion_pipeline == nullptr) {
        set_diagnostics(diagnostics, "Could not create the planetary terrain motion-vector pipeline.");
        return false;
    }

    const std::uint64_t constants_size =
        static_cast<std::uint64_t>(impl_->settings.maximum_draw_tiles) * constant_stride;
    auto constants = render::create_frame_buffered_uniform(
        device, constants_size, "VICE planetary terrain draw constants"
    );
    if (constants == nullptr) {
        set_diagnostics(diagnostics, "Could not allocate frame-buffered planetary terrain constants.");
        return false;
    }

    impl_->device = &device;
    render::TextureDesc cloud_fallback_desc;
    cloud_fallback_desc.width = 1U;
    cloud_fallback_desc.height = 1U;
    cloud_fallback_desc.format = render::TextureFormat::rgba16_float;
    cloud_fallback_desc.usage = render::TextureUsage::sampled | render::TextureUsage::copy_destination;
    cloud_fallback_desc.debug_name = "VICE planetary terrain transparent cloud fallback";
    impl_->empty_cloud_volume = device.create_texture(cloud_fallback_desc);
    if (!impl_->empty_cloud_volume) {
        set_diagnostics(diagnostics, "Could not allocate terrain cloud fallback texture.");
        return false;
    }
    const std::array<std::uint16_t, 4U> clear_cloud{0U, 0U, 0U, 0U};
    if (!impl_->empty_cloud_volume->write_2d(
            std::as_bytes(std::span{clear_cloud}),
            4U * sizeof(std::uint16_t), 0U)) {
        set_diagnostics(diagnostics, "Could not initialize terrain cloud fallback texture.");
        return false;
    }
    render::TextureDesc shadow_fallback_desc;
    shadow_fallback_desc.width = 1U;
    shadow_fallback_desc.height = 1U;
    shadow_fallback_desc.format = render::TextureFormat::depth32_float;
    shadow_fallback_desc.usage = render::TextureUsage::sampled | render::TextureUsage::depth_attachment;
    shadow_fallback_desc.debug_name = "VICE planetary terrain depth shadow fallback";
    impl_->empty_sun_shadow = device.create_texture(shadow_fallback_desc);
    if (!impl_->empty_sun_shadow) {
        set_diagnostics(diagnostics, "Could not allocate terrain sun-shadow fallback texture.");
        return false;
    }
    impl_->vertex_shader = std::move(vertex_shader);
    impl_->fragment_shader = std::move(fragment_shader);
    const std::uint64_t motion_constants_size =
        static_cast<std::uint64_t>(impl_->settings.maximum_draw_tiles) * constant_stride;
    auto motion_constants = render::create_frame_buffered_uniform(
        device, motion_constants_size, "VICE planetary terrain motion constants"
    );
    if (motion_constants == nullptr) {
        set_diagnostics(diagnostics, "Could not allocate frame-buffered planetary terrain motion constants.");
        return false;
    }

    impl_->pipeline = std::move(pipeline);
    impl_->depth_pipeline = std::move(depth_pipeline);
    impl_->motion_vertex_shader = std::move(motion_vertex_shader);
    impl_->motion_fragment_shader = std::move(motion_fragment_shader);
    impl_->motion_pipeline = std::move(motion_pipeline);
    impl_->frame_constants = std::move(constants);
    impl_->motion_constants = std::move(motion_constants);
    auto weather_constants = render::create_frame_buffered_uniform(
        device, 3U * constant_stride, "VICE planetary terrain weather constants"
    );
    if (weather_constants == nullptr) {
        set_diagnostics(diagnostics, "Could not allocate frame-buffered planetary terrain weather constants.");
        return false;
    }
    impl_->weather_constants = std::move(weather_constants);
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool PlanetaryTerrainRenderer::valid() const noexcept {
    return impl_ && impl_->config_valid;
}

PlanetaryTerrainRenderResult PlanetaryTerrainRenderer::draw(
    render::CommandList& commands,
    const PlanetaryTerrainGpuCache& cache,
    const std::span<const world::PlanetaryTerrainTileId> draw_tiles,
    const world::PlanetaryBodyDesc& body,
    const world::PlanetaryBodyPose& pose,
    const PlanetaryTerrainCameraFrame& camera,
    const PlanetaryTerrainMaterial& material,
    const PlanetaryTerrainWeather* weather
) {
    PlanetaryTerrainRenderResult result;
    if (!valid() || impl_->device == nullptr || impl_->pipeline == nullptr ||
        impl_->frame_constants == nullptr || impl_->weather_constants == nullptr) {
        result.diagnostics = "Planetary terrain renderer is not initialized.";
        return result;
    }
    if (!world::planetary_body_desc_valid(body) ||
        pose.body_id != body.id || pose.center != body.center ||
        !world::planetary_quaternion_valid(pose.body_to_global) ||
        !world::planetary_quaternion_valid(pose.global_to_body) ||
        !(std::isfinite(camera.camera_position.x) &&
          std::isfinite(camera.camera_position.y) &&
          std::isfinite(camera.camera_position.z)) ||
        !finite(camera.clip_from_camera) ||
        !valid_rotation_matrix(camera.world_to_camera_rotation) ||
        !valid_material(material)) {
        result.diagnostics = "Invalid planetary body pose, camera frame or terrain material.";
        return result;
    }
    if (draw_tiles.size() > impl_->settings.maximum_draw_tiles) {
        result.diagnostics = "Planetary terrain draw selection exceeds the per-frame tile budget.";
        return result;
    }
    for (std::size_t index = 0U; index < draw_tiles.size(); ++index) {
        if (!world::planetary_terrain_tile_id_valid(draw_tiles[index]) ||
            draw_tiles[index].body != body.id) {
            result.diagnostics = "Planetary terrain draw selection contains an invalid or foreign tile.";
            return result;
        }
        for (std::size_t previous = 0U; previous < index; ++previous) {
            if (draw_tiles[index] == draw_tiles[previous]) {
                result.diagnostics = "Planetary terrain draw selection contains duplicate tile identities.";
                return result;
            }
        }
    }
    if (draw_tiles.empty()) return result;

    const auto rotation = to_math_quaternion(pose.body_to_global);
    if (!rotation) {
        result.diagnostics = "Planetary body orientation cannot be represented by the terrain renderer.";
        return result;
    }

    if (!cache.uses_device(*impl_->device)) {
        result.diagnostics = "Planetary terrain GPU cache belongs to a different or uninitialized RHI Device.";
        return result;
    }
    const auto resolved = cache.resolve(draw_tiles);
    result.missing_gpu_tiles = count_uncovered_tiles(draw_tiles, resolved);
    if (resolved.empty()) return result;
    const std::uint32_t upload_slot = render::frame_upload_slot();
    if (upload_slot >= render::max_frames_in_flight) {
        result.diagnostics = "Planetary atmosphere upload slot is outside the in-flight ring.";
        return result;
    }
    const RenderQualityTier atmosphere_tier = weather != nullptr
        ? weather->atmosphere_tier : RenderQualityTier::medium;
    const bool analytic_only = planetary_atmosphere_tier_plan(atmosphere_tier).analytic_only;

    struct PreparedDraw {
        const PlanetaryTerrainGpuTile* tile = nullptr;
        PlanetaryTerrainFrameConstants constants{};
    };
    std::vector<PreparedDraw> prepared;
    prepared.reserve(resolved.size());

    const math::Vec3 sun_direction = math::normalize(material.sun_direction_camera);
    const math::Mat4 body_rotation = math::rotation(*rotation);
    for (const PlanetaryTerrainGpuTile* const tile : resolved) {
        if (tile == nullptr || !tile->valid() || tile->tile().body != body.id) {
            result.diagnostics = "Planetary terrain GPU cache returned an invalid or foreign tile.";
            return result;
        }
        const auto anchor_global = world::body_fixed_to_global(
            body, pose, tile->body_fixed_anchor()
        );
        const auto anchor_relative_global = anchor_global
            ? world::to_local_position(*anchor_global, camera.camera_position)
            : std::nullopt;
        if (!anchor_global || !anchor_relative_global) {
            result.diagnostics = "Could not rebase the planetary terrain tile anchor to the camera.";
            return result;
        }

        const world::BodyFixedPosition relative{
            static_cast<double>(anchor_relative_global->x),
            static_cast<double>(anchor_relative_global->y),
            static_cast<double>(anchor_relative_global->z),
        };
        const double anchor_distance = std::hypot(
            std::hypot(relative.x, relative.y), relative.z
        );
        if (!std::isfinite(anchor_distance) ||
            anchor_distance > impl_->settings.maximum_camera_relative_anchor_m) {
            result.diagnostics = "Planetary terrain tile anchor exceeds the camera-relative precision budget.";
            return result;
        }

        const math::Vec3 anchor_world_relative{
            anchor_relative_global->x,
            anchor_relative_global->y,
            anchor_relative_global->z,
        };
        const math::Mat4 camera_from_body = math::multiply(
            camera.world_to_camera_rotation,
            math::multiply(math::translation(anchor_world_relative), body_rotation)
        );
        const math::Mat4 clip_from_body = math::multiply(
            camera.clip_from_camera, camera_from_body
        );
        if (!finite(camera_from_body) || !finite(clip_from_body)) {
            result.diagnostics = "Planetary terrain camera transform overflowed float precision.";
            return result;
        }

        PlanetaryTerrainFrameConstants constants;
        constants.clip_from_body = clip_from_body;
        constants.camera_from_body = camera_from_body;
        constants.base_color_roughness[0] = material.base_color.x;
        constants.base_color_roughness[1] = material.base_color.y;
        constants.base_color_roughness[2] = material.base_color.z;
        constants.base_color_roughness[3] = material.roughness;
        constants.sun_direction_intensity[0] = sun_direction.x;
        constants.sun_direction_intensity[1] = sun_direction.y;
        constants.sun_direction_intensity[2] = sun_direction.z;
        constants.sun_direction_intensity[3] = material.sun_intensity;
        constants.sun_color_ambient[0] = material.sun_color.x;
        constants.sun_color_ambient[1] = material.sun_color.y;
        constants.sun_color_ambient[2] = material.sun_color.z;
        constants.sun_color_ambient[3] = material.ambient_intensity;
        prepared.push_back(PreparedDraw{.tile = tile, .constants = constants});
    }

    PlanetaryTerrainWeatherConstants weather_constants;
    if (weather != nullptr) {
        const auto copy4 = [](float (&destination)[4], const std::array<float, 4>& source) {
            std::copy_n(source.begin(), 4, destination);
        };
        copy4(weather_constants.cloud_shadow_parameters, weather->cloud_shadow_parameters);
        copy4(weather_constants.cloud_shadow_animation, weather->cloud_shadow_animation);
        copy4(weather_constants.cloud_shadow_camera, weather->cloud_shadow_camera);
        for (std::size_t layer = 0U; layer < runtime_weather_layer_count; ++layer) {
            copy4(weather_constants.weather_layer_parameters[layer], weather->weather_layer_parameters[layer]);
            copy4(weather_constants.weather_layer_shape[layer], weather->weather_layer_shape[layer]);
            copy4(weather_constants.weather_layer_origin[layer], weather->weather_layer_origin[layer]);
        }
        copy4(weather_constants.weather_environment_parameters, weather->weather_environment_parameters);
        copy4(weather_constants.weather_planet_center, weather->weather_planet_center);
        for (std::size_t cascade = 0U; cascade < 4U; ++cascade) {
            weather_constants.sun_shadow_view_projection[cascade] = weather->sun_shadow_view_projection[cascade];
            weather_constants.sun_shadow_cascade_splits[cascade] = weather->sun_shadow_cascade_splits[cascade];
        }
        copy4(weather_constants.sun_shadow_metadata, weather->sun_shadow_metadata);
        copy4(weather_constants.sun_shadow_quality_parameters, weather->sun_shadow_quality_parameters);
        copy4(weather_constants.sky_irradiance, weather->sky_irradiance);
        copy4(weather_constants.surface_state_parameters, weather->surface_state_parameters);
        for (std::size_t cascade = 0U; cascade < 4U; ++cascade) {
            if (weather->sun_shadow_maps[cascade] == nullptr) {
                weather_constants.sun_shadow_metadata[0] = 0.0F;
                break;
            }
        }
    }
    if (analytic_only) {
        weather_constants.sky_irradiance[3] = 1.0F;
    }
    // Rows of the camera-to-world rotation (transpose of world-to-camera).
    const math::Mat4& world_to_camera = camera.world_to_camera_rotation;
    for (std::size_t row = 0U; row < 3U; ++row) {
        for (std::size_t column = 0U; column < 3U; ++column) {
            weather_constants.camera_to_world_rows[row][column] = world_to_camera(column, row);
        }
    }
    if (!impl_->weather_constants->write(
            0U,
            std::as_bytes(std::span<const PlanetaryTerrainWeatherConstants>{&weather_constants, 1U})
        ) ||
        !commands.set_graphics_constant_buffer(
            terrain_weather_binding,
            *impl_->weather_constants,
            0U,
            sizeof(PlanetaryTerrainWeatherConstants)
        )) {
        result.diagnostics = "Could not upload or bind planetary terrain weather constants.";
        return result;
    }

    // Validate every tile and every transform before encoding any draw. A stale
    // tile at the tail of a selection must not leave a partial planetary frame.
    render::Texture& transmittance_texture =
        weather != nullptr && weather->atmosphere_transmittance != nullptr
            ? *weather->atmosphere_transmittance : *impl_->empty_cloud_volume;
    render::Texture& multiscatter_texture =
        weather != nullptr && weather->atmosphere_multiscatter != nullptr
            ? *weather->atmosphere_multiscatter : *impl_->empty_cloud_volume;
    if (!commands.set_graphics_pipeline(*impl_->pipeline) ||
        !commands.set_graphics_texture(terrain_atmosphere_transmittance_binding, transmittance_texture) ||
        !commands.set_graphics_texture(terrain_atmosphere_multiscatter_binding, multiscatter_texture) ||
        !commands.set_graphics_texture(terrain_cloud_volume_binding,
            weather != nullptr && weather->cloud_volume != nullptr
                ? *weather->cloud_volume : *impl_->empty_cloud_volume)) {
        result.diagnostics = "Could not bind the planetary terrain HDR pipeline.";
        return result;
    }

    for (std::size_t cascade = 0U; cascade < terrain_shadow_bindings.size(); ++cascade) {
        render::Texture* const shadow_map = weather != nullptr
            ? weather->sun_shadow_maps[cascade] : nullptr;
        if (!commands.set_graphics_texture(
                terrain_shadow_bindings[cascade],
                shadow_map != nullptr ? *shadow_map : *impl_->empty_sun_shadow)) {
            result.diagnostics = "Could not bind a planetary terrain sun-shadow cascade.";
            return result;
        }
    }
    for (const auto& draw : prepared) {
        const std::uint64_t constant_offset =
            static_cast<std::uint64_t>(result.drawn_tiles) * constant_stride;
        if (!impl_->frame_constants->write(
                constant_offset,
                std::as_bytes(std::span<const PlanetaryTerrainFrameConstants>{
                    &draw.constants, 1U
                })
            ) ||
            !commands.set_graphics_constant_buffer(
                terrain_frame_binding,
                *impl_->frame_constants,
                constant_offset,
                sizeof(PlanetaryTerrainFrameConstants)
            ) ||
            !draw.tile->draw(commands)) {
            result.diagnostics = "Could not upload tile constants or encode a planetary terrain draw.";
            return result;
        }
        ++result.drawn_tiles;
        result.triangles += draw.tile->index_count() / 3U;
    }

    return result;
}

PlanetaryTerrainRenderResult PlanetaryTerrainRenderer::draw_depth(
    render::CommandList& commands,
    const PlanetaryTerrainGpuCache& cache,
    const std::span<const world::PlanetaryTerrainTileId> draw_tiles,
    const world::PlanetaryBodyDesc& body,
    const world::PlanetaryBodyPose& pose,
    const PlanetaryTerrainCameraFrame& camera
) {
    PlanetaryTerrainRenderResult result;
    if (!valid() || impl_->device == nullptr || impl_->depth_pipeline == nullptr ||
        impl_->frame_constants == nullptr) {
        result.diagnostics = "Planetary terrain depth renderer is not initialized.";
        return result;
    }
    if (draw_tiles.size() > impl_->settings.maximum_draw_tiles) {
        result.diagnostics = "Planetary terrain depth selection exceeds the per-frame tile budget.";
        return result;
    }
    for (std::size_t index = 0U; index < draw_tiles.size(); ++index) {
        if (!world::planetary_terrain_tile_id_valid(draw_tiles[index]) ||
            draw_tiles[index].body != body.id) {
            result.diagnostics = "Planetary terrain depth selection contains an invalid or foreign tile.";
            return result;
        }
        for (std::size_t previous = 0U; previous < index; ++previous) {
            if (draw_tiles[index] == draw_tiles[previous]) {
                result.diagnostics = "Planetary terrain depth selection contains duplicate tiles.";
                return result;
            }
        }
    }
    if (draw_tiles.empty()) return result;
    if (!cache.uses_device(*impl_->device)) {
        result.diagnostics = "Planetary terrain GPU cache belongs to a different or uninitialized RHI Device.";
        return result;
    }
    const auto resolved = cache.resolve(draw_tiles);
    result.missing_gpu_tiles = count_uncovered_tiles(draw_tiles, resolved);
    if (resolved.empty()) return result;

    struct PreparedDepth {
        const PlanetaryTerrainGpuTile* tile = nullptr;
        PlanetaryTerrainFrameConstants constants{};
    };
    std::vector<PreparedDepth> prepared;
    prepared.reserve(resolved.size());
    for (const auto* tile : resolved) {
        if (tile == nullptr || !tile->valid() || tile->tile().body != body.id) {
            result.diagnostics = "Planetary terrain depth cache returned an invalid or foreign tile.";
            return result;
        }
        math::Mat4 camera_from_body{};
        math::Mat4 clip_from_body{};
        if (!make_terrain_transforms(
                *tile, body, pose, camera,
                impl_->settings.maximum_camera_relative_anchor_m,
                camera_from_body, clip_from_body, result.diagnostics
            )) {
            return result;
        }
        PlanetaryTerrainFrameConstants constants;
        constants.camera_from_body = camera_from_body;
        constants.clip_from_body = clip_from_body;
        prepared.push_back(PreparedDepth{.tile = tile, .constants = constants});
    }

    if (!commands.set_graphics_pipeline(*impl_->depth_pipeline)) {
        result.diagnostics = "Could not bind the planetary terrain depth pipeline.";
        return result;
    }
    for (const auto& draw : prepared) {
        const std::uint64_t offset =
            static_cast<std::uint64_t>(result.drawn_tiles) * constant_stride;
        if (!impl_->frame_constants->write(
                offset,
                std::as_bytes(std::span<const PlanetaryTerrainFrameConstants>{
                    &draw.constants, 1U
                })
            ) ||
            !commands.set_graphics_constant_buffer(
                terrain_frame_binding, *impl_->frame_constants, offset,
                sizeof(PlanetaryTerrainFrameConstants)
            ) ||
            !draw.tile->draw(commands)) {
            result.diagnostics = "Could not upload terrain depth constants or encode a depth draw.";
            return result;
        }
        ++result.drawn_tiles;
        result.triangles += draw.tile->index_count() / 3U;
    }
    return result;
}

PlanetaryTerrainRenderResult PlanetaryTerrainRenderer::draw_motion_vectors(
    render::CommandList& commands,
    const PlanetaryTerrainGpuCache& cache,
    const std::span<const world::PlanetaryTerrainTileId> draw_tiles,
    const world::PlanetaryBodyDesc& body,
    const world::PlanetaryBodyPose& pose,
    const PlanetaryTerrainCameraFrame& camera,
    const world::PlanetaryBodyDesc& previous_body,
    const world::PlanetaryBodyPose& previous_pose,
    const PlanetaryTerrainCameraFrame& previous_camera
) {
    PlanetaryTerrainRenderResult result;
    if (!valid() || impl_->device == nullptr || impl_->motion_pipeline == nullptr ||
        impl_->motion_constants == nullptr) {
        result.diagnostics = "Planetary terrain motion renderer is not initialized.";
        return result;
    }
    if (draw_tiles.size() > impl_->settings.maximum_draw_tiles) {
        result.diagnostics = "Planetary terrain motion selection exceeds the per-frame tile budget.";
        return result;
    }
    for (std::size_t index = 0U; index < draw_tiles.size(); ++index) {
        if (!world::planetary_terrain_tile_id_valid(draw_tiles[index]) ||
            draw_tiles[index].body != body.id) {
            result.diagnostics = "Planetary terrain motion selection contains an invalid or foreign tile.";
            return result;
        }
        for (std::size_t previous = 0U; previous < index; ++previous) {
            if (draw_tiles[index] == draw_tiles[previous]) {
                result.diagnostics = "Planetary terrain motion selection contains duplicate tiles.";
                return result;
            }
        }
    }
    if (draw_tiles.empty()) return result;
    if (!cache.uses_device(*impl_->device)) {
        result.diagnostics = "Planetary terrain GPU cache belongs to a different or uninitialized RHI Device.";
        return result;
    }
    const auto resolved = cache.resolve(draw_tiles);
    result.missing_gpu_tiles = count_uncovered_tiles(draw_tiles, resolved);
    if (resolved.empty()) return result;

    std::vector<PlanetaryTerrainMotionConstants> prepared;
    prepared.reserve(resolved.size());
    for (const auto* tile : resolved) {
        if (tile == nullptr || !tile->valid() || tile->tile().body != body.id) {
            result.diagnostics = "Planetary terrain motion cache returned an invalid or foreign tile.";
            return result;
        }
        math::Mat4 current_camera_from_body{};
        math::Mat4 current_clip_from_body{};
        if (!make_terrain_transforms(
                *tile, body, pose, camera,
                impl_->settings.maximum_camera_relative_anchor_m,
                current_camera_from_body, current_clip_from_body, result.diagnostics
            )) {
            return result;
        }
        math::Mat4 previous_camera_from_body{};
        math::Mat4 previous_clip_from_body{};
        if (!make_terrain_transforms(
                *tile, previous_body, previous_pose, previous_camera,
                impl_->settings.maximum_camera_relative_anchor_m,
                previous_camera_from_body, previous_clip_from_body, result.diagnostics
            )) {
            return result;
        }
        prepared.push_back(PlanetaryTerrainMotionConstants{
            .current_clip_from_body = current_clip_from_body,
            .previous_clip_from_body = previous_clip_from_body,
        });
    }

    if (!commands.set_graphics_pipeline(*impl_->motion_pipeline)) {
        result.diagnostics = "Could not bind the planetary terrain motion-vector pipeline.";
        return result;
    }
    for (const auto& constants : prepared) {
        const std::uint64_t offset =
            static_cast<std::uint64_t>(result.drawn_tiles) * constant_stride;
        if (!impl_->motion_constants->write(
                offset,
                std::as_bytes(std::span<const PlanetaryTerrainMotionConstants>{
                    &constants, 1U
                })
            ) ||
            !commands.set_graphics_constant_buffer(
                terrain_frame_binding, *impl_->motion_constants, offset,
                sizeof(PlanetaryTerrainMotionConstants)
            ) ||
            !resolved[result.drawn_tiles]->draw(commands)) {
            result.diagnostics = "Could not upload terrain motion constants or encode a motion draw.";
            return result;
        }
        ++result.drawn_tiles;
        result.triangles += resolved[result.drawn_tiles - 1U]->index_count() / 3U;
    }
    return result;
}

std::uint32_t PlanetaryTerrainRenderer::maximum_draw_tiles() const noexcept {
    return impl_ ? impl_->settings.maximum_draw_tiles : 0U;
}

} // namespace vice::runtime
