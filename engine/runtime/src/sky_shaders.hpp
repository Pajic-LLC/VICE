#pragma once

#include <vice/render/rhi.hpp>

#include <array>
#include <cstddef>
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
    // Physical lunar disc (ADR 0064).
    float moon_selenographic_x[4]{};
    float moon_selenographic_y[4]{};
    float moon_selenographic_z[4]{};
    float celestial_body_geometry[4]{};
    // x: rain-droplet potential, y: ice-crystal column, z: aerosol, w: direct Sun visibility.
    float optical_phenomena[4]{};
    // x: zenith skyglow nits, yzw: normalized artificial-light chromaticity.
    float night_environment[4]{};
    // xyz: geodesic lightning direction, w: transient flash intensity.
    float storm_flash[4]{};
    // x: polarizer axis angle in camera plane, y: filter strength [0,1].
    float polarization_parameters[4]{};
};

static_assert(sizeof(SkyConstants) == 400U);
static_assert(offsetof(SkyConstants, camera_forward_tan_half_fov) == 0U);
static_assert(offsetof(SkyConstants, camera_right_aspect) == 16U);
static_assert(offsetof(SkyConstants, camera_up_rayleigh) == 32U);
static_assert(offsetof(SkyConstants, sun_direction_mie) == 48U);
static_assert(offsetof(SkyConstants, sun_color_intensity) == 64U);
static_assert(offsetof(SkyConstants, atmosphere_parameters) == 80U);
static_assert(offsetof(SkyConstants, ground_albedo) == 96U);
static_assert(offsetof(SkyConstants, background_parameters) == 112U);
static_assert(offsetof(SkyConstants, celestial_moon_direction_illumination) == 128U);
static_assert(offsetof(SkyConstants, celestial_star_transform) == 144U);
static_assert(offsetof(SkyConstants, celestial_parameters) == 160U);
static_assert(offsetof(SkyConstants, cloud_layer_parameters) == 176U);
static_assert(offsetof(SkyConstants, cloud_animation) == 192U);
static_assert(offsetof(SkyConstants, cloud_camera_height) == 208U);
static_assert(offsetof(SkyConstants, cloud_volume_parameters) == 224U);
static_assert(offsetof(SkyConstants, cloud_planet_center) == 240U);
static_assert(offsetof(SkyConstants, cloud_planet_parameters) == 256U);
static_assert(offsetof(SkyConstants, moon_selenographic_x) == 272U);
static_assert(offsetof(SkyConstants, moon_selenographic_y) == 288U);
static_assert(offsetof(SkyConstants, moon_selenographic_z) == 304U);
static_assert(offsetof(SkyConstants, celestial_body_geometry) == 320U);
static_assert(offsetof(SkyConstants, optical_phenomena) == 336U);
static_assert(offsetof(SkyConstants, night_environment) == 352U);
static_assert(offsetof(SkyConstants, storm_flash) == 368U);
static_assert(offsetof(SkyConstants, polarization_parameters) == 384U);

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
inline constexpr render::ShaderBindingKey sky_atmosphere_transmittance_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 2, .space = 0, .array_element = 0,
};
inline constexpr render::ShaderBindingKey sky_atmosphere_multiscatter_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 3, .space = 0, .array_element = 0,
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
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 2, .space = 0, .count = 1, .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 3, .space = 0, .count = 1, .unbounded = false,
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
    sky_fragment_resources[2],
    sky_fragment_resources[3],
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
    float4 moon_selenographic_x;
    float4 moon_selenographic_y;
    float4 moon_selenographic_z;
    float4 celestial_body_geometry;
    float4 optical_phenomena;
    // x: zenith skyglow nits, yzw: normalized artificial-light chromaticity.
    float4 night_environment;
    // xyz: geodesic lightning direction, w: transient flash intensity.
    float4 storm_flash;
    // x: polarizer axis angle in camera plane, y: filter strength [0,1].
    float4 polarization_parameters;
};
Texture2D<float4> sky_panorama : register(t0, space0);
Texture2D<float4> cloud_volume_texture : register(t1, space0);
Texture2D<float4> atmosphere_transmittance_lut : register(t2, space0);
Texture2D<float4> atmosphere_multiscatter_lut : register(t3, space0);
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

float vice_moon_ellipse(float2 selenographic, float2 centre, float2 radii) {
    float dlon = selenographic.x - centre.x;
    dlon = dlon - 360.0 * floor((dlon + 180.0) / 360.0);
    dlon = dlon * cos(radians(selenographic.y));
    const float2 q = float2(dlon, selenographic.y - centre.y) / radii;
    return 1.0 - smoothstep(0.65, 1.15, length(q));
}

float vice_moon_albedo(float2 selenographic) {
    float mare = 0.0;
    mare = max(mare, vice_moon_ellipse(selenographic, float2(-57.0, 20.0), float2(24.0, 30.0)));  // Oceanus Procellarum
    mare = max(mare, vice_moon_ellipse(selenographic, float2(-19.0, 33.0), float2(17.0, 15.0)));  // Mare Imbrium
    mare = max(mare, vice_moon_ellipse(selenographic, float2(17.5, 28.0), float2(10.0, 9.0)));    // Mare Serenitatis
    mare = max(mare, vice_moon_ellipse(selenographic, float2(31.0, 8.5), float2(11.0, 9.0)));     // Mare Tranquillitatis
    mare = max(mare, vice_moon_ellipse(selenographic, float2(59.0, 17.0), float2(7.0, 6.0)));     // Mare Crisium
    mare = max(mare, vice_moon_ellipse(selenographic, float2(51.0, -8.0), float2(12.0, 13.0)));   // Mare Fecunditatis
    mare = max(mare, vice_moon_ellipse(selenographic, float2(35.0, -15.5), float2(6.0, 6.0)));    // Mare Nectaris
    mare = max(mare, vice_moon_ellipse(selenographic, float2(-16.0, -21.0), float2(13.0, 11.0))); // Mare Nubium
    mare = max(mare, vice_moon_ellipse(selenographic, float2(-38.6, -24.0), float2(6.0, 5.5)));   // Mare Humorum
    mare = max(mare, vice_moon_ellipse(selenographic, float2(0.0, 57.0), float2(45.0, 5.0)));     // Mare Frigoris
    mare = max(mare, vice_moon_ellipse(selenographic, float2(3.5, 13.3), float2(5.0, 4.0)));      // Mare Vaporum
    mare = max(mare, vice_moon_ellipse(selenographic, float2(69.0, -15.0), float2(5.0, 7.0)));    // Mare Smythii
    mare = max(mare, vice_moon_ellipse(selenographic, float2(85.0, 13.0), float2(5.0, 9.0)));     // Mare Marginis
    const float tycho = vice_moon_ellipse(selenographic, float2(-11.2, -43.3), float2(7.0, 7.0));
    return lerp(1.15, 0.62, mare) + 0.10 * tycho;
}

float3 vice_moon_radiance(float3 view_direction) {
    const float3 moon_direction = normalize(celestial_moon_direction_illumination.xyz);
    // Use the physical observer-to-Moon range and lunar radius, both in
    // 1000 km. Normalize by lunar radius for stable floating-point ray tests.
    const float moon_distance = max(celestial_body_geometry.x, 1.0e-6);
    const float moon_radius = max(celestial_body_geometry.y, 1.0e-6);
    const float angular_radius = asin(clamp(moon_radius / moon_distance, 0.0, 1.0));

    // Exact ray/physical-sphere intersection. Unit radius here is a numerical
    // scale only: its centre distance is the actual physical distance/radius.
    const float sphere_distance = moon_distance / moon_radius;
    const float3 sphere_center = moon_direction * sphere_distance;
    const float alignment = dot(view_direction, moon_direction);
    const float pixel_width = max(fwidth(alignment), 1.0e-7);
    const float limb_cosine = cos(angular_radius);
    if (alignment < limb_cosine - pixel_width) {
        return 0.0;
    }

    const float projection = dot(view_direction, sphere_center);
    const float discriminant = projection * projection -
        (dot(sphere_center, sphere_center) - 1.0);
    if (projection <= 0.0) {
        return 0.0;
    }
    const float hit_distance = projection - sqrt(max(discriminant, 0.0));
    const float3 surface_normal = normalize(view_direction * hit_distance - sphere_center);
    const float moon_mask = smoothstep(
        limb_cosine - pixel_width, limb_cosine + pixel_width, alignment
    );
    if (moon_mask <= 0.0001) {
        return 0.0;
    }

    // Selenographic coordinates from the libration-aware Moon body basis.
    const float3 sx = moon_selenographic_x.xyz;
    const float3 sy = moon_selenographic_y.xyz;
    const float3 sz = moon_selenographic_z.xyz;
    const float2 selenographic = float2(
        degrees(atan2(dot(surface_normal, sy), dot(surface_normal, sx))),
        degrees(asin(clamp(dot(surface_normal, sz), -1.0, 1.0)))
    );
    const float albedo = vice_moon_albedo(selenographic);

    // Direct sunlight illuminates the same sphere from the astronomical Sun.
    const float3 sun_direction = normalize(sun_direction_mie.xyz);
    const float mu0 = dot(surface_normal, sun_direction);
    const float mu = max(dot(surface_normal, -view_direction), 0.02);
    const float lit = smoothstep(-0.02, 0.02, mu0);
    const float lommel_seeliger = 2.0 * max(mu0, 0.0) /
        max(max(mu0, 0.0) + mu, 1.0e-3);
    const float phase_angle = acos(clamp(-dot(sun_direction, moon_direction), -1.0, 1.0));
    const float surge = (1.0 + 0.30 * exp(-phase_angle / 0.105)) / 1.30;
    const float illumination = saturate(celestial_moon_direction_illumination.w);
    const float phase_scale = 0.35 + 0.65 * illumination;
    const float direct = 0.0514 * lommel_seeliger * lit * surge;

    const float earthshine_factor = saturate(moon_selenographic_x.w);
    const float earthshine = 0.0000514 * earthshine_factor * (0.8 + 0.3 * mu);
    const float radiance = moon_mask * albedo * (direct * phase_scale + earthshine);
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

float3 vice_sky_atmosphere_lut_sample(Texture2D<float4> lut, float altitude_m, float zenith_mu) {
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

// Milky Way and airglow (ADR 0062). Diffuse night-sky sources added inside the
// sky fragment shader, before cloud compositing, so clouds occlude them.
float3 vice_night_equatorial_direction(float3 view_direction) {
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

float vice_night_hash(float2 p) {
    p = p - floor(p / 64.0) * 64.0;
    return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
}

float vice_night_noise(float2 p) {
    const float2 cell = floor(p);
    float2 t = frac(p);
    t = t * t * (3.0 - 2.0 * t);
    return lerp(
        lerp(vice_night_hash(cell), vice_night_hash(cell + float2(1.0, 0.0)), t.x),
        lerp(vice_night_hash(cell + float2(0.0, 1.0)), vice_night_hash(cell + float2(1.0, 1.0)), t.x),
        t.y
    );
}

// Relative Milky Way intensity in galactic coordinates (radians), 1 at the core.
float vice_milky_way_intensity(float l, float b) {
    const float band = exp(-0.5 * (b / 0.15) * (b / 0.15));
    const float along = 0.30 + 0.70 * pow(0.5 * (1.0 + cos(l)), 1.5);
    const float bulge = 0.9 * exp(-0.5 * (l / 0.22) * (l / 0.22)) *
        exp(-0.5 * (b / 0.09) * (b / 0.09));
    const float structure = 1.0 + 0.18 * sin(3.0 * l + 1.3) + 0.10 * sin(7.0 * l - 0.4 + 2.0 * b);
    // Star-cloud mottling from two octaves of value noise in galactic coordinates.
    const float2 gp = float2(l, b) * 9.0;
    const float mottling = 0.65 * vice_night_noise(gp) + 0.35 * vice_night_noise(gp * 2.3 + 5.1);
    const float lane_offset = b - 0.026;
    const float lane = exp(-0.5 * (lane_offset / 0.030) * (lane_offset / 0.030));
    const float rift_extent = exp(-0.5 * ((l - 0.35) / 1.05) * ((l - 0.35) / 1.05));
    const float dust = 1.0 - 0.68 * lane * rift_extent * (0.7 + 0.6 * mottling);
    const float halo = 0.05 * exp(-0.5 * (b / 0.60) * (b / 0.60)) * (0.5 + 0.5 * along);
    return max((band * along * structure * (0.75 + 0.5 * mottling) + bulge) * dust + halo, 0.0);
}

float vice_night_airmass(float altitude_rad) {
    const float alt_deg = clamp(altitude_rad * 57.2957795, 0.0, 90.0);
    const float sin_alt = sin(max(altitude_rad, 0.0));
    const float denom = sin_alt + 0.50572 * pow(alt_deg + 6.07995, -1.6364);
    return clamp(1.0 / max(denom, 0.001), 1.0, 38.0);
}

float3 vice_milky_way_airglow(float3 view_direction) {
    const float night = saturate(celestial_parameters.y);
    if (night <= 0.001 || view_direction.y <= -0.02) {
        return float3(0.0, 0.0, 0.0);
    }
    // Star flux scale (0.045) times the 1280x720 / 60 degree reference pixel area
    // (109430 arcsec^2): radiance = 4924.35 * 10^(-0.4 * SB).
    const float sb_scale = 4924.35;
    const float altitude = asin(clamp(view_direction.y, -1.0, 1.0));
    const float horizon_fade = smoothstep(-0.015, 0.035, view_direction.y);
    const float airmass = vice_night_airmass(max(altitude, 0.0));
    const float3 extinction = float3(exp(-0.14 * airmass), exp(-0.20 * airmass), exp(-0.31 * airmass)) * horizon_fade;

    // Airglow: ~22.0 mag/arcsec^2 at the zenith, green 557.7 nm with a slight red,
    // brightening toward the horizon through the van Rhijn effect (95 km layer).
    const float ratio = 0.9853;
    const float sin_alt = sin(max(altitude, 0.0));
    const float van_rhijn = min(1.0 / sqrt(max(1.0 - ratio * ratio * (1.0 - sin_alt * sin_alt), 0.0001)), 6.0);
    const float airglow_radiance = sb_scale * 1.5849e-9 * van_rhijn * night;
    const float3 airglow_tint = float3(0.62, 1.18, 0.55);
    const float3 airglow = airglow_tint * airglow_radiance * lerp(extinction, float3(1.0, 1.0, 1.0), 0.5) * horizon_fade;

    // Milky Way: galactic frame fixed on the celestial sphere.
    const float lunar = max(celestial_parameters.z - 0.0012, 0.0);
    const float mw_factor = night * night /
        ((1.0 + lunar * 3600.0) * (1.0 + max(night_environment.x, 0.0) * 60.0));
    float3 milky_way = float3(0.0, 0.0, 0.0);
    if (mw_factor > 0.0005) {
        const float3 eq = vice_night_equatorial_direction(view_direction);
        const float3 pole = float3(-0.8676661, -0.1980764, 0.4559838);
        const float3 centre = float3(-0.0548740, -0.8734372, -0.4838350);
        const float3 y_axis = float3(0.4941095, -0.4448289, 0.7469826);
        const float b = asin(clamp(dot(eq, pole), -1.0, 1.0));
        const float l = atan2(dot(eq, y_axis), dot(eq, centre));
        // Core surface brightness 20.6 mag/arcsec^2 -> 5.7544e-9 relative flux.
        const float intensity = vice_milky_way_intensity(l, b);
        const float mw_radiance = sb_scale * 5.7544e-9 * intensity * mw_factor;
        const float3 mw_tint = float3(1.06, 1.0, 0.92);
        milky_way = mw_tint * mw_radiance * extinction;
    }
    return airglow + milky_way;
}

float3 vice_optical_phenomena(float3 view_direction) {
    const float rain = saturate(optical_phenomena.x);
    const float ice = saturate(optical_phenomena.y);
    const float aerosol = saturate(optical_phenomena.z);
    const float solar_visibility = saturate(optical_phenomena.w);
    const float3 sun_direction = normalize(sun_direction_mie.xyz);
    const float sun_above_horizon = smoothstep(-0.015, 0.06, sun_direction.y);
    float3 radiance = float3(0.0, 0.0, 0.0);

    // Primary rainbow: red is refracted to the outer radius (~42.4 deg),
    // violet to the inner radius (~40.6 deg). Rain and visible sunlight are
    // both required; the scene cloud composite subsequently occludes the bow.
    if (rain > 0.01 && solar_visibility > 0.01 && sun_above_horizon > 0.01) {
        const float anti_solar_angle = degrees(acos(clamp(
            dot(view_direction, -sun_direction), -1.0, 1.0
        )));
        const float spectrum = saturate((anti_solar_angle - 40.6) / 1.8);
        const float3 violet = float3(0.34, 0.08, 0.72);
        const float3 blue = float3(0.12, 0.28, 0.82);
        const float3 cyan = float3(0.10, 0.62, 0.76);
        const float3 green = float3(0.18, 0.62, 0.22);
        const float3 yellow = float3(0.88, 0.62, 0.10);
        const float3 red = float3(0.76, 0.12, 0.06);
        float3 spectral_color = lerp(violet, blue, saturate(spectrum / 0.20));
        spectral_color = lerp(spectral_color, cyan, saturate((spectrum - 0.20) / 0.18));
        spectral_color = lerp(spectral_color, green, saturate((spectrum - 0.38) / 0.20));
        spectral_color = lerp(spectral_color, yellow, saturate((spectrum - 0.58) / 0.20));
        spectral_color = lerp(spectral_color, red, saturate((spectrum - 0.78) / 0.22));
        const float bow_profile = exp(-0.5 * pow((anti_solar_angle - 41.5) / 0.74, 2.0));
        const float rain_gate = smoothstep(0.08, 0.42, rain);
        const float transmission_gate = smoothstep(0.025, 0.35, solar_visibility);
        radiance += spectral_color * bow_profile * rain_gate * transmission_gate *
            sun_above_horizon * (0.035 * (1.0 - 0.35 * aerosol));
    }

    // 22-degree halo from randomly oriented hexagonal ice crystals. It is
    // weak and broad, unlike the sharp lunar/solar disc; no ice column, no halo.
    if (ice > 0.005) {
        const float solar_angle = degrees(acos(clamp(
            dot(view_direction, sun_direction), -1.0, 1.0
        )));
        const float solar_halo = exp(-0.5 * pow((solar_angle - 22.0) / 1.05, 2.0));
        const float3 halo_inner = float3(0.92, 0.43, 0.32);
        const float3 halo_outer = float3(0.56, 0.70, 0.94);
        const float halo_tint = smoothstep(21.0, 23.0, solar_angle);
        const float3 halo_color = lerp(halo_inner, halo_outer, halo_tint);
        radiance += halo_color * solar_halo * ice * solar_visibility *
            sun_above_horizon * (0.012 * (1.0 - 0.25 * aerosol));

        // Lunar 22-degree halo uses the same crystal column but the weaker
        // reflected lunar illumination, never an independent emissive source.
        const float3 moon_direction = normalize(celestial_moon_direction_illumination.xyz);
        const float lunar_angle = degrees(acos(clamp(
            dot(view_direction, moon_direction), -1.0, 1.0
        )));
        const float lunar_halo = exp(-0.5 * pow((lunar_angle - 22.0) / 1.15, 2.0));
        const float moon_irradiance = saturate(celestial_parameters.z);
        radiance += float3(0.65, 0.74, 0.92) * lunar_halo * ice *
            moon_irradiance * (0.018 * (1.0 - 0.25 * aerosol));

        // Sundogs (parhelia) occur at the Sun's altitude, about 22 degrees
        // to either side. The plate-crystal approximation is only enabled for
        // a low Sun; the halo ring above remains the broader ice-crystal term.
        const float low_sun = 1.0 - smoothstep(0.12, 0.58, sun_direction.y);
        const float a = 22.0 * (VICE_PI / 180.0);
        const float c = cos(a);
        const float si = sin(a);
        const float3 dog_left = normalize(float3(
            c * sun_direction.x - si * sun_direction.z,
            sun_direction.y,
            si * sun_direction.x + c * sun_direction.z
        ));
        const float3 dog_right = normalize(float3(
            c * sun_direction.x + si * sun_direction.z,
            sun_direction.y,
            -si * sun_direction.x + c * sun_direction.z
        ));
        const float left_angle = degrees(acos(clamp(dot(view_direction, dog_left), -1.0, 1.0)));
        const float right_angle = degrees(acos(clamp(dot(view_direction, dog_right), -1.0, 1.0)));
        const float dog_profile =
            exp(-0.5 * pow(left_angle / 1.15, 2.0)) +
            exp(-0.5 * pow(right_angle / 1.15, 2.0));
        radiance += sun_color_intensity.rgb * dog_profile * ice *
            solar_visibility * sun_above_horizon * low_sun * 0.018;
    }

    // Secondary rainbow: weaker and with reversed spectral order. It is
    // gated by the same illuminated rain volume and sits outside the primary.
    if (rain > 0.01 && solar_visibility > 0.01 && sun_above_horizon > 0.01) {
        const float secondary_angle = degrees(acos(clamp(
            dot(view_direction, -sun_direction), -1.0, 1.0
        )));
        const float secondary_t = saturate((secondary_angle - 50.0) / 1.8);
        float3 secondary_color = lerp(float3(0.76, 0.12, 0.06),
            float3(0.88, 0.62, 0.10), saturate(secondary_t / 0.20));
        secondary_color = lerp(secondary_color, float3(0.18, 0.62, 0.22),
            saturate((secondary_t - 0.20) / 0.22));
        secondary_color = lerp(secondary_color, float3(0.10, 0.62, 0.76),
            saturate((secondary_t - 0.42) / 0.20));
        secondary_color = lerp(secondary_color, float3(0.12, 0.28, 0.82),
            saturate((secondary_t - 0.62) / 0.18));
        secondary_color = lerp(secondary_color, float3(0.34, 0.08, 0.72),
            saturate((secondary_t - 0.80) / 0.20));
        const float secondary_profile = exp(-0.5 * pow((secondary_angle - 50.8) / 1.05, 2.0));
        const float rain_gate = smoothstep(0.08, 0.42, rain);
        radiance += secondary_color * secondary_profile * rain_gate *
            smoothstep(0.025, 0.35, solar_visibility) * sun_above_horizon *
            (0.009 * (1.0 - 0.45 * aerosol));
    }

    // Alexander's dark band is the lower-scattering gap between the primary
    // and secondary bows. Keep it subtle and only present when both bows form.
    const float anti_solar_angle = degrees(acos(clamp(
        dot(view_direction, -sun_direction), -1.0, 1.0
    )));
    const float bow_overlap = smoothstep(0.08, 0.42, rain) *
        smoothstep(0.025, 0.35, solar_visibility) * sun_above_horizon;
    const float alexander_band = exp(-0.5 * pow((anti_solar_angle - 46.2) / 1.25, 2.0));
    radiance -= float3(0.0012, 0.0015, 0.0018) * alexander_band * bow_overlap;

    // Fogbows are broad, low-saturation diffraction bows from much smaller
    // droplets. They are only visible in dense fog/high aerosol with weak rain.
    const float fogbow_profile = exp(-0.5 * pow((anti_solar_angle - 38.8) / 2.2, 2.0));
    const float fogbow_gate = smoothstep(0.42, 0.78, aerosol) *
        smoothstep(0.015, 0.22, rain) * (1.0 - smoothstep(0.55, 0.9, rain));
    radiance += float3(0.72, 0.76, 0.82) * fogbow_profile * fogbow_gate *
        solar_visibility * sun_above_horizon * 0.006;

    // Glory: concentric backscatter rings around the antisolar point, gated
    // by fine droplets/fog. This is an angular Mie-glory approximation.
    const float glory_inner = exp(-0.5 * pow(anti_solar_angle / 1.25, 2.0));
    const float glory_ring_1 = exp(-0.5 * pow((anti_solar_angle - 3.0) / 0.85, 2.0));
    const float glory_ring_2 = exp(-0.5 * pow((anti_solar_angle - 5.8) / 1.05, 2.0));
    const float glory_ring_3 = exp(-0.5 * pow((anti_solar_angle - 8.8) / 1.35, 2.0));
    const float glory_profile = glory_inner + 0.72 * glory_ring_1 +
        0.46 * glory_ring_2 + 0.24 * glory_ring_3;
    const float glory_gate = smoothstep(0.28, 0.62, aerosol) *
        smoothstep(0.015, 0.20, rain) * solar_visibility * sun_above_horizon;
    const float glory_spectrum = saturate(anti_solar_angle / 10.0);
    const float3 glory_color = lerp(float3(0.92, 0.48, 0.22),
        float3(0.30, 0.58, 0.92), glory_spectrum);
    radiance += glory_color * glory_profile * glory_gate * 0.0035;

    // Circumhorizontal arc: horizontally oriented plate crystals require a
    // high Sun (>58 degrees). This is a bounded angular approximation, not a
    // full geometric-optics integration over a crystal population.
    const float sun_elevation_degrees = degrees(asin(clamp(sun_direction.y, -1.0, 1.0)));
    const float view_elevation_degrees = degrees(asin(clamp(view_direction.y, -1.0, 1.0)));
    const float arc_target_elevation = sun_elevation_degrees - 46.0;
    const float arc_elevation_profile = exp(-0.5 *
        pow((view_elevation_degrees - arc_target_elevation) / 1.65, 2.0));
    const float2 view_horizontal = normalize(view_direction.xz + float2(1.0e-6, 0.0));
    const float2 sun_horizontal = normalize(sun_direction.xz + float2(1.0e-6, 0.0));
    const float arc_azimuth_gate = smoothstep(0.15, 0.85,
        abs(dot(view_horizontal, sun_horizontal)));
    const float high_sun_gate = smoothstep(58.0, 64.0, sun_elevation_degrees);
    const float arc_spectrum = saturate((arc_target_elevation - view_elevation_degrees + 1.5) / 3.0);
    const float3 arc_color = lerp(float3(0.75, 0.12, 0.08),
        float3(0.15, 0.55, 0.82), arc_spectrum);
    radiance += arc_color * arc_elevation_profile * arc_azimuth_gate *
        high_sun_gate * ice * solar_visibility * 0.012;

    // Forward scattering through rain/fog adds a broad solar aureole. The
    // Henyey-Greenstein lobe is deliberately low amplitude and energy bounded.
    const float solar_cosine = clamp(dot(view_direction, sun_direction), -1.0, 1.0);
    const float scatter_g = 0.78;
    const float scatter_denominator = max(1.0 + scatter_g * scatter_g -
        2.0 * scatter_g * solar_cosine, 0.02);
    const float forward_phase = (1.0 - scatter_g * scatter_g) /
        pow(scatter_denominator, 1.5);
    const float precipitation_scatter = rain * (0.35 + 0.65 * aerosol) *
        solar_visibility * sun_above_horizon;
    radiance += sun_color_intensity.rgb * min(forward_phase, 8.0) *
        precipitation_scatter * 0.00065;

    return max(radiance, float3(0.0, 0.0, 0.0));
}

float3 vice_sky_radiance(float3 view_direction) {
    view_direction = normalize(view_direction);
    const float3 sun_direction = normalize(sun_direction_mie.xyz);
    const float3 sun_color = max(sun_color_intensity.rgb, 0.0);
    const float sun_intensity = max(sun_color_intensity.w, 0.0);
    const float rayleigh_strength = max(camera_up_rayleigh.w, 0.0);
    const float mie_strength = max(sun_direction_mie.w, 0.0);
    const float g = clamp(atmosphere_parameters.x, 0.0, 0.98);
    const float sun_body_distance = max(celestial_body_geometry.z, 1.0e-6);
    const float sun_body_radius = max(celestial_body_geometry.w, 1.0e-6);
    const float sun_radius = asin(clamp(sun_body_radius / sun_body_distance, 0.0, 1.0));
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
    const float polarizer_strength = saturate(polarization_parameters.y);
    const float polarization_fraction = (1.0 - mu * mu) /
        max(1.0 + mu * mu, 1.0e-5);
    const float3 polarization_axis = normalize(cross(sun_direction, view_direction) +
        float3(1.0e-6, 0.0, 0.0));
    const float polarization_angle = atan2(
        dot(polarization_axis, camera_up_rayleigh.xyz),
        dot(polarization_axis, camera_right_aspect.xyz)
    );
    const float polarization_delta = polarization_angle - polarization_parameters.x;
    const float polarization_transmission = 1.0 - polarizer_strength *
        polarization_fraction * pow(sin(polarization_delta), 2.0);
    const float3 phase_scatter =
        beta_rayleigh * rayleigh_phase * polarization_transmission +
        beta_mie * mie_phase;
    const float atmosphere_density = saturate(background_parameters.z);
    const float horizon_dip_sine = max(background_parameters.w, 0.0);
    const float solar_horizon_visibility = smoothstep(
        -0.12, 0.04, sun_direction.y + horizon_dip_sine
    );
    const bool use_planetary_luts =
        cloud_planet_parameters.x > 0.5 && cloud_planet_parameters.z > 0.5;
    float3 sky = use_planetary_luts ? float3(0.0, 0.0, 0.0) :
        sun_color * sun_intensity * phase_scatter * air_mass * 24.0;
    if (!use_planetary_luts) {
        sky *= (0.35 + 0.65 * (1.0 - extinction)) *
            atmosphere_density * solar_horizon_visibility;
    }

    if (cloud_planet_parameters.x > 0.5 && cloud_planet_parameters.z > 0.5) {
        const float radius = max(cloud_planet_center.w, 100000.0);
        const float3 centre = cloud_planet_center.xyz;
        const float camera_altitude = max(length(centre) - radius, 0.0);
        const float3 camera_up = normalize(-centre);
        const float shell_radius = radius + 80000.0;
        const float b = dot(view_direction, centre);
        const float c = dot(centre, centre) - shell_radius * shell_radius;
        const float discriminant = b * b - c;
        if (discriminant >= 0.0) {
            const float root = sqrt(discriminant);
            const float near_distance = b - root;
            const float distance_to_shell = near_distance > 0.0 ? near_distance : b + root;
            if (distance_to_shell > 0.0) {
            const float3 local_up = normalize(view_direction * distance_to_shell - centre);
            const float3 ray = normalize(view_direction);
            const float3 from_camera = vice_sky_atmosphere_lut_sample(
                atmosphere_transmittance_lut, camera_altitude, dot(ray, camera_up));
            const float3 to_shell = vice_sky_atmosphere_lut_sample(
                atmosphere_transmittance_lut, 80000.0, dot(ray, local_up));
            const float3 transmittance = saturate(from_camera / max(to_shell, 0.0001));
            const float mean_altitude = 0.5 * (camera_altitude + 80000.0);
            const float turbidity = clamp((1.0 + 7.0 * saturate(cloud_planet_parameters.y)) / 2.0, 0.25, 8.0);
            const float rayleigh_density = exp(-mean_altitude / 8500.0);
            const float mie_density = exp(-mean_altitude / 1200.0) * turbidity;
            const float ozone_delta = (mean_altitude - 25000.0) / 15000.0;
            const float ozone_density = exp(-0.5 * ozone_delta * ozone_delta);
            const float3 beta_rayleigh = float3(5.8e-6, 1.35e-5, 3.31e-5) * rayleigh_density;
            const float3 beta_mie = float3(2.1e-5, 2.1e-5, 2.1e-5) * mie_density;
            const float3 beta_ozone = float3(0.72, 1.0, 0.18) * (6.5e-7 * ozone_density);
            const float3 extinction = beta_rayleigh + beta_mie + beta_ozone;
            const float mu_lut = clamp(dot(ray, sun_direction), -1.0, 1.0);
            const float rayleigh_phase_lut = (3.0 / (16.0 * VICE_PI)) * (1.0 + mu_lut * mu_lut);
            const float mie_g_lut = 0.76;
            const float mie_denominator_lut = max(1.0 + mie_g_lut * mie_g_lut -
                2.0 * mie_g_lut * mu_lut, 0.0001);
            const float mie_phase_lut = ((1.0 - mie_g_lut * mie_g_lut) / (4.0 * VICE_PI)) /
                pow(mie_denominator_lut, 1.5);
            const float3 single_scattering = (
                beta_rayleigh * rayleigh_phase_lut * polarization_transmission +
                beta_mie * mie_phase_lut
            ) / max(extinction, float3(1.0e-8, 1.0e-8, 1.0e-8));
            const float solar_visibility = smoothstep(-0.06, 0.025, dot(sun_direction, local_up));
            const float3 multiple = vice_sky_atmosphere_lut_sample(
                atmosphere_multiscatter_lut, camera_altitude, dot(sun_direction, camera_up));
            sky = single_scattering * sun_color * sun_intensity *
                    (1.0 - transmittance) * solar_visibility +
                multiple * sun_color * (1.0 - transmittance) * sun_intensity * solar_visibility;
            }
        }
    }

    if (!use_planetary_luts) {
        const float horizon = exp(-altitude / horizon_falloff);
        sky += sun_color * sun_intensity * horizon * float3(0.018, 0.011, 0.006) *
            atmosphere_density * solar_horizon_visibility;
    }

    const float disk_inner = cos(sun_radius * 0.55);
    const float disk_outer = cos(sun_radius * 2.2);
    const float sun_disk = smoothstep(disk_outer, disk_inner, mu);
    sky += sun_color * sun_intensity * sun_disk * 7.5;

    const float sun_height = saturate(sun_direction.y * 0.5 + 0.5);
    const float sun_scale = saturate(sun_intensity / 4.2);
    const float3 ground = max(ground_albedo.rgb, 0.0) *
        sun_color * (0.12 * sun_scale + sun_intensity * 0.07 * sun_height) * solar_horizon_visibility;
    const float sky_weight = smoothstep(
        -horizon_dip_sine - 0.08,
        -horizon_dip_sine + 0.025,
        view_direction.y
    );
    float3 radiance = lerp(ground, sky, sky_weight);
    radiance += vice_optical_phenomena(view_direction) * sky_weight;
    radiance += vice_moon_radiance(view_direction) * sky_weight;
    // Night sky background: starlight and lunar skylight. Solar scattering is
    // gone after sunset, so without this the clear sky is exactly zero and
    // eye adaptation has nothing to lift.
    {
        const float night = saturate(celestial_parameters.y);
        const float lunar = max(celestial_parameters.z, 0.0);
        const float3 night_sky = float3(0.18, 0.28, 0.55) * (0.0012 + lunar) * night;
        radiance += night_sky * sky_weight;
        // Clear-air aerosol scattering around the moon. The incident lunar
        // skylight already includes phase and moon elevation.
        const float moon_alignment = clamp(dot(view_direction,
            normalize(celestial_moon_direction_illumination.xyz)), -1.0, 1.0);
        const float chord_squared = max(2.0 - 2.0 * moon_alignment, 0.0);
        const float moon_scatter = 0.65 * exp(-chord_squared / (2.0 * 0.020 * 0.020)) +
            0.35 * exp(-chord_squared / (2.0 * 0.060 * 0.060));
        radiance += float3(0.72, 0.78, 0.90) * max(lunar - 0.0012, 0.0) *
            0.16 * moon_scatter * night * sky_weight;
    }
    // Catalog stars are rendered by the dedicated additive star-field pass (ADR 0059).
    // Milky Way band and airglow (ADR 0062), occluded by clouds below.
    radiance += vice_milky_way_airglow(view_direction) * sky_weight;
    // Geographically anchored artificial skyglow is an additive atmospheric
    // component; it never replaces stars, airglow or the physical Moon.
    const float city_skyglow = max(night_environment.x, 0.0) * 0.02;
    const float city_horizon_profile = 0.18 + 0.82 *
        pow(1.0 - saturate(view_direction.y), 1.5);
    radiance += max(night_environment.yzw, 0.0) * city_skyglow *
        city_horizon_profile * sky_weight;
    // Catalog stars are rendered by the dedicated additive star-field pass (ADR 0059).
    radiance = vice_apply_cloud_layer(radiance, view_direction);
    const float flash_intensity = max(storm_flash.w, 0.0);
    if (flash_intensity > 0.001) {
        const float flash_alignment = clamp(dot(view_direction,
            normalize(storm_flash.xyz)), -1.0, 1.0);
        const float flash_chord_squared = max(2.0 - 2.0 * flash_alignment, 0.0);
        const float flash_profile = exp(-flash_chord_squared / (2.0 * 0.72 * 0.72));
        const float cloud_flash_gain = 1.0 + 0.65 * saturate(cloud_layer_parameters.x);
        radiance += float3(0.78, 0.86, 1.0) * flash_intensity *
            flash_profile * cloud_flash_gain;
    }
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

// Metal has no HLSL-style degrees() intrinsic. Keep angle conversion explicit.
float vice_degrees(float radians) {
    return radians * 57.2957795f;
}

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
    float4 moon_selenographic_x;
    float4 moon_selenographic_y;
    float4 moon_selenographic_z;
    float4 celestial_body_geometry;
    float4 optical_phenomena;
    float4 night_environment;
    float4 storm_flash;
    float4 polarization_parameters;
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

float vice_moon_ellipse(float2 selenographic, float2 centre, float2 radii) {
    float dlon = selenographic.x - centre.x;
    dlon = dlon - 360.0 * floor((dlon + 180.0) / 360.0);
    dlon = dlon * cos(selenographic.y * 0.01745329252f);
    const float2 q = float2(dlon, selenographic.y - centre.y) / radii;
    return 1.0 - smoothstep(0.65, 1.15, length(q));
}

float vice_moon_albedo(float2 selenographic) {
    float mare = 0.0;
    mare = max(mare, vice_moon_ellipse(selenographic, float2(-57.0, 20.0), float2(24.0, 30.0)));  // Oceanus Procellarum
    mare = max(mare, vice_moon_ellipse(selenographic, float2(-19.0, 33.0), float2(17.0, 15.0)));  // Mare Imbrium
    mare = max(mare, vice_moon_ellipse(selenographic, float2(17.5, 28.0), float2(10.0, 9.0)));    // Mare Serenitatis
    mare = max(mare, vice_moon_ellipse(selenographic, float2(31.0, 8.5), float2(11.0, 9.0)));     // Mare Tranquillitatis
    mare = max(mare, vice_moon_ellipse(selenographic, float2(59.0, 17.0), float2(7.0, 6.0)));     // Mare Crisium
    mare = max(mare, vice_moon_ellipse(selenographic, float2(51.0, -8.0), float2(12.0, 13.0)));   // Mare Fecunditatis
    mare = max(mare, vice_moon_ellipse(selenographic, float2(35.0, -15.5), float2(6.0, 6.0)));    // Mare Nectaris
    mare = max(mare, vice_moon_ellipse(selenographic, float2(-16.0, -21.0), float2(13.0, 11.0))); // Mare Nubium
    mare = max(mare, vice_moon_ellipse(selenographic, float2(-38.6, -24.0), float2(6.0, 5.5)));   // Mare Humorum
    mare = max(mare, vice_moon_ellipse(selenographic, float2(0.0, 57.0), float2(45.0, 5.0)));     // Mare Frigoris
    mare = max(mare, vice_moon_ellipse(selenographic, float2(3.5, 13.3), float2(5.0, 4.0)));      // Mare Vaporum
    mare = max(mare, vice_moon_ellipse(selenographic, float2(69.0, -15.0), float2(5.0, 7.0)));    // Mare Smythii
    mare = max(mare, vice_moon_ellipse(selenographic, float2(85.0, 13.0), float2(5.0, 9.0)));     // Mare Marginis
    const float tycho = vice_moon_ellipse(selenographic, float2(-11.2, -43.3), float2(7.0, 7.0));
    return mix(1.15, 0.62, mare) + 0.10 * tycho;
}

float3 vice_moon_radiance(float3 view_direction, constant SkyFrame& frame) {
    const float3 moon_direction = normalize(frame.celestial_moon_direction_illumination.xyz);
    const float moon_distance = max(frame.celestial_body_geometry.x, 1.0e-6f);
    const float moon_radius = max(frame.celestial_body_geometry.y, 1.0e-6f);
    const float angular_radius = asin(clamp(moon_radius / moon_distance, 0.0f, 1.0f));

    // Unit radius is only a numerical scale; the centre distance is the
    // observer-to-Moon range divided by the actual physical lunar radius.
    const float sphere_distance = moon_distance / moon_radius;
    const float3 sphere_center = moon_direction * sphere_distance;
    const float alignment = dot(view_direction, moon_direction);
    const float pixel_width = max(fwidth(alignment), 1.0e-7f);
    const float limb_cosine = cos(angular_radius);
    if (alignment < limb_cosine - pixel_width) {
        return float3(0.0f);
    }

    const float projection = dot(view_direction, sphere_center);
    const float discriminant = projection * projection -
        (dot(sphere_center, sphere_center) - 1.0f);
    if (projection <= 0.0f) {
        return float3(0.0f);
    }
    const float hit_distance = projection - sqrt(max(discriminant, 0.0f));
    const float3 surface_normal = normalize(view_direction * hit_distance - sphere_center);
    const float moon_mask = smoothstep(
        limb_cosine - pixel_width, limb_cosine + pixel_width, alignment
    );
    if (moon_mask <= 0.0001f) {
        return float3(0.0f);
    }

    const float3 sx = frame.moon_selenographic_x.xyz;
    const float3 sy = frame.moon_selenographic_y.xyz;
    const float3 sz = frame.moon_selenographic_z.xyz;
    const float2 selenographic = float2(
        atan2(dot(surface_normal, sy), dot(surface_normal, sx)) * 57.2957795f,
        asin(clamp(dot(surface_normal, sz), -1.0f, 1.0f)) * 57.2957795f
    );
    const float albedo = vice_moon_albedo(selenographic);

    const float3 sun_direction = normalize(frame.sun_direction_mie.xyz);
    const float mu0 = dot(surface_normal, sun_direction);
    const float mu = max(dot(surface_normal, -view_direction), 0.02f);
    const float lit = smoothstep(-0.02f, 0.02f, mu0);
    const float lommel_seeliger = 2.0f * max(mu0, 0.0f) /
        max(max(mu0, 0.0f) + mu, 1.0e-3f);
    const float phase_angle = acos(clamp(-dot(sun_direction, moon_direction), -1.0f, 1.0f));
    const float surge = (1.0f + 0.30f * exp(-phase_angle / 0.105f)) / 1.30f;
    const float illumination = clamp(frame.celestial_moon_direction_illumination.w, 0.0f, 1.0f);
    const float phase_scale = 0.35f + 0.65f * illumination;
    const float direct = 0.0514f * lommel_seeliger * lit * surge;

    const float earthshine_factor = clamp(frame.moon_selenographic_x.w, 0.0f, 1.0f);
    const float earthshine = 0.0000514f * earthshine_factor * (0.8f + 0.3f * mu);
    const float radiance = moon_mask * albedo * (direct * phase_scale + earthshine);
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

float3 vice_sky_atmosphere_lut_sample(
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

// Milky Way and airglow (ADR 0062). Diffuse night-sky sources added inside the
// sky fragment shader, before cloud compositing, so clouds occlude them.
float3 vice_night_equatorial_direction(float3 view_direction, constant SkyFrame& frame) {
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

float vice_night_hash(float2 p) {
    p = p - floor(p / 64.0f) * 64.0f;
    return fract(sin(dot(p, float2(127.1f, 311.7f))) * 43758.5453f);
}

float vice_night_noise(float2 p) {
    const float2 cell = floor(p);
    float2 t = fract(p);
    t = t * t * (3.0f - 2.0f * t);
    return mix(
        mix(vice_night_hash(cell), vice_night_hash(cell + float2(1.0f, 0.0f)), t.x),
        mix(vice_night_hash(cell + float2(0.0f, 1.0f)), vice_night_hash(cell + float2(1.0f, 1.0f)), t.x),
        t.y
    );
}

// Relative Milky Way intensity in galactic coordinates (radians), 1 at the core.
float vice_milky_way_intensity(float l, float b) {
    const float band = exp(-0.5f * (b / 0.15f) * (b / 0.15f));
    const float along = 0.30f + 0.70f * pow(0.5f * (1.0f + cos(l)), 1.5f);
    const float bulge = 0.9f * exp(-0.5f * (l / 0.22f) * (l / 0.22f)) *
        exp(-0.5f * (b / 0.09f) * (b / 0.09f));
    const float structure = 1.0f + 0.18f * sin(3.0f * l + 1.3f) + 0.10f * sin(7.0f * l - 0.4f + 2.0f * b);
    // Star-cloud mottling from two octaves of value noise in galactic coordinates.
    const float2 gp = float2(l, b) * 9.0f;
    const float mottling = 0.65f * vice_night_noise(gp) + 0.35f * vice_night_noise(gp * 2.3f + 5.1f);
    const float lane_offset = b - 0.026f;
    const float lane = exp(-0.5f * (lane_offset / 0.030f) * (lane_offset / 0.030f));
    const float rift_extent = exp(-0.5f * ((l - 0.35f) / 1.05f) * ((l - 0.35f) / 1.05f));
    const float dust = 1.0f - 0.68f * lane * rift_extent * (0.7f + 0.6f * mottling);
    const float halo = 0.05f * exp(-0.5f * (b / 0.60f) * (b / 0.60f)) * (0.5f + 0.5f * along);
    return max((band * along * structure * (0.75f + 0.5f * mottling) + bulge) * dust + halo, 0.0f);
}

float vice_night_airmass(float altitude_rad) {
    const float alt_deg = clamp(altitude_rad * 57.2957795f, 0.0f, 90.0f);
    const float sin_alt = sin(max(altitude_rad, 0.0f));
    const float denom = sin_alt + 0.50572f * pow(alt_deg + 6.07995f, -1.6364f);
    return clamp(1.0f / max(denom, 0.001f), 1.0f, 38.0f);
}

float3 vice_milky_way_airglow(float3 view_direction, constant SkyFrame& frame) {
    const float night = clamp(frame.celestial_parameters.y, 0.0f, 1.0f);
    if (night <= 0.001f || view_direction.y <= -0.02f) {
        return float3(0.0f, 0.0f, 0.0f);
    }
    // Star flux scale (0.045) times the 1280x720 / 60 degree reference pixel area
    // (109430 arcsec^2): radiance = 4924.35 * 10^(-0.4 * SB).
    const float sb_scale = 4924.35f;
    const float altitude = asin(clamp(view_direction.y, -1.0f, 1.0f));
    const float horizon_fade = smoothstep(-0.015f, 0.035f, view_direction.y);
    const float airmass = vice_night_airmass(max(altitude, 0.0f));
    const float3 extinction = float3(exp(-0.14f * airmass), exp(-0.20f * airmass), exp(-0.31f * airmass)) * horizon_fade;

    // Airglow: ~22.0 mag/arcsec^2 at the zenith, green 557.7 nm with a slight red,
    // brightening toward the horizon through the van Rhijn effect (95 km layer).
    const float ratio = 0.9853f;
    const float sin_alt = sin(max(altitude, 0.0f));
    const float van_rhijn = min(1.0f / sqrt(max(1.0f - ratio * ratio * (1.0f - sin_alt * sin_alt), 0.0001f)), 6.0f);
    const float airglow_radiance = sb_scale * 1.5849e-9f * van_rhijn * night;
    const float3 airglow_tint = float3(0.62f, 1.18f, 0.55f);
    const float3 airglow = airglow_tint * airglow_radiance * mix(extinction, float3(1.0f, 1.0f, 1.0f), 0.5f) * horizon_fade;

    // Milky Way: galactic frame fixed on the celestial sphere.
    const float lunar = max(frame.celestial_parameters.z - 0.0012f, 0.0f);
    const float mw_factor = night * night /
        ((1.0f + lunar * 3600.0f) * (1.0f + max(frame.night_environment.x, 0.0f) * 60.0f));
    float3 milky_way = float3(0.0f, 0.0f, 0.0f);
    if (mw_factor > 0.0005f) {
        const float3 eq = vice_night_equatorial_direction(view_direction, frame);
        const float3 pole = float3(-0.8676661f, -0.1980764f, 0.4559838f);
        const float3 centre = float3(-0.0548740f, -0.8734372f, -0.4838350f);
        const float3 y_axis = float3(0.4941095f, -0.4448289f, 0.7469826f);
        const float b = asin(clamp(dot(eq, pole), -1.0f, 1.0f));
        const float l = atan2(dot(eq, y_axis), dot(eq, centre));
        // Core surface brightness 20.6 mag/arcsec^2 -> 5.7544e-9 relative flux.
        const float intensity = vice_milky_way_intensity(l, b);
        const float mw_radiance = sb_scale * 5.7544e-9f * intensity * mw_factor;
        const float3 mw_tint = float3(1.06f, 1.0f, 0.92f);
        milky_way = mw_tint * mw_radiance * extinction;
    }
    return airglow + milky_way;
}

float3 vice_optical_phenomena(float3 view_direction, constant SkyFrame& frame) {
    const float rain = clamp(frame.optical_phenomena.x, 0.0f, 1.0f);
    const float ice = clamp(frame.optical_phenomena.y, 0.0f, 1.0f);
    const float aerosol = clamp(frame.optical_phenomena.z, 0.0f, 1.0f);
    const float solar_visibility = clamp(frame.optical_phenomena.w, 0.0f, 1.0f);
    const float3 sun_direction = normalize(frame.sun_direction_mie.xyz);
    const float sun_above_horizon = smoothstep(-0.015f, 0.06f, sun_direction.y);
    float3 radiance = float3(0.0f);

    // Primary rainbow: wavelength dispersion gives an inner violet and outer red edge.
    if (rain > 0.01f && solar_visibility > 0.01f && sun_above_horizon > 0.01f) {
        const float anti_solar_angle = vice_degrees(acos(clamp(
            dot(view_direction, -sun_direction), -1.0f, 1.0f
        )));
        const float spectrum = clamp((anti_solar_angle - 40.6f) / 1.8f, 0.0f, 1.0f);
        const float3 violet = float3(0.34f, 0.08f, 0.72f);
        const float3 blue = float3(0.12f, 0.28f, 0.82f);
        const float3 cyan = float3(0.10f, 0.62f, 0.76f);
        const float3 green = float3(0.18f, 0.62f, 0.22f);
        const float3 yellow = float3(0.88f, 0.62f, 0.10f);
        const float3 red = float3(0.76f, 0.12f, 0.06f);
        float3 spectral_color = mix(violet, blue, clamp(spectrum / 0.20f, 0.0f, 1.0f));
        spectral_color = mix(spectral_color, cyan, clamp((spectrum - 0.20f) / 0.18f, 0.0f, 1.0f));
        spectral_color = mix(spectral_color, green, clamp((spectrum - 0.38f) / 0.20f, 0.0f, 1.0f));
        spectral_color = mix(spectral_color, yellow, clamp((spectrum - 0.58f) / 0.20f, 0.0f, 1.0f));
        spectral_color = mix(spectral_color, red, clamp((spectrum - 0.78f) / 0.22f, 0.0f, 1.0f));
        const float bow_profile = exp(-0.5f * pow((anti_solar_angle - 41.5f) / 0.74f, 2.0f));
        const float rain_gate = smoothstep(0.08f, 0.42f, rain);
        const float transmission_gate = smoothstep(0.025f, 0.35f, solar_visibility);
        radiance += spectral_color * bow_profile * rain_gate * transmission_gate *
            sun_above_horizon * (0.035f * (1.0f - 0.35f * aerosol));
    }

    if (ice > 0.005f) {
        const float solar_angle = vice_degrees(acos(clamp(
            dot(view_direction, sun_direction), -1.0f, 1.0f
        )));
        const float solar_halo = exp(-0.5f * pow((solar_angle - 22.0f) / 1.05f, 2.0f));
        const float3 halo_inner = float3(0.92f, 0.43f, 0.32f);
        const float3 halo_outer = float3(0.56f, 0.70f, 0.94f);
        const float halo_tint = smoothstep(21.0f, 23.0f, solar_angle);
        const float3 halo_color = mix(halo_inner, halo_outer, halo_tint);
        radiance += halo_color * solar_halo * ice * solar_visibility *
            sun_above_horizon * (0.012f * (1.0f - 0.25f * aerosol));

        const float3 moon_direction = normalize(frame.celestial_moon_direction_illumination.xyz);
        const float lunar_angle = vice_degrees(acos(clamp(
            dot(view_direction, moon_direction), -1.0f, 1.0f
        )));
        const float lunar_halo = exp(-0.5f * pow((lunar_angle - 22.0f) / 1.15f, 2.0f));
        const float moon_irradiance = clamp(frame.celestial_parameters.z, 0.0f, 1.0f);
        radiance += float3(0.65f, 0.74f, 0.92f) * lunar_halo * ice *
            moon_irradiance * (0.018f * (1.0f - 0.25f * aerosol));

        const float low_sun = 1.0f - smoothstep(0.12f, 0.58f, sun_direction.y);
        const float a = 22.0f * (VICE_PI / 180.0f);
        const float c = cos(a);
        const float si = sin(a);
        const float3 dog_left = normalize(float3(
            c * sun_direction.x - si * sun_direction.z,
            sun_direction.y,
            si * sun_direction.x + c * sun_direction.z
        ));
        const float3 dog_right = normalize(float3(
            c * sun_direction.x + si * sun_direction.z,
            sun_direction.y,
            -si * sun_direction.x + c * sun_direction.z
        ));
        const float left_angle = vice_degrees(acos(clamp(dot(view_direction, dog_left), -1.0f, 1.0f)));
        const float right_angle = vice_degrees(acos(clamp(dot(view_direction, dog_right), -1.0f, 1.0f)));
        const float dog_profile =
            exp(-0.5f * pow(left_angle / 1.15f, 2.0f)) +
            exp(-0.5f * pow(right_angle / 1.15f, 2.0f));
        radiance += frame.sun_color_intensity.rgb * dog_profile * ice *
            solar_visibility * sun_above_horizon * low_sun * 0.018f;
    }

    // Secondary rainbow with reversed spectral order.
    if (rain > 0.01f && solar_visibility > 0.01f && sun_above_horizon > 0.01f) {
        const float secondary_angle = vice_degrees(acos(clamp(
            dot(view_direction, -sun_direction), -1.0f, 1.0f
        )));
        const float secondary_t = clamp((secondary_angle - 50.0f) / 1.8f, 0.0f, 1.0f);
        float3 secondary_color = mix(float3(0.76f, 0.12f, 0.06f),
            float3(0.88f, 0.62f, 0.10f), clamp(secondary_t / 0.20f, 0.0f, 1.0f));
        secondary_color = mix(secondary_color, float3(0.18f, 0.62f, 0.22f),
            clamp((secondary_t - 0.20f) / 0.22f, 0.0f, 1.0f));
        secondary_color = mix(secondary_color, float3(0.10f, 0.62f, 0.76f),
            clamp((secondary_t - 0.42f) / 0.20f, 0.0f, 1.0f));
        secondary_color = mix(secondary_color, float3(0.12f, 0.28f, 0.82f),
            clamp((secondary_t - 0.62f) / 0.18f, 0.0f, 1.0f));
        secondary_color = mix(secondary_color, float3(0.34f, 0.08f, 0.72f),
            clamp((secondary_t - 0.80f) / 0.20f, 0.0f, 1.0f));
        const float secondary_profile = exp(-0.5f * pow((secondary_angle - 50.8f) / 1.05f, 2.0f));
        const float rain_gate = smoothstep(0.08f, 0.42f, rain);
        radiance += secondary_color * secondary_profile * rain_gate *
            smoothstep(0.025f, 0.35f, solar_visibility) * sun_above_horizon *
            (0.009f * (1.0f - 0.45f * aerosol));
    }

    const float anti_solar_angle = vice_degrees(acos(clamp(
        dot(view_direction, -sun_direction), -1.0f, 1.0f
    )));
    const float bow_overlap = smoothstep(0.08f, 0.42f, rain) *
        smoothstep(0.025f, 0.35f, solar_visibility) * sun_above_horizon;
    const float alexander_band = exp(-0.5f * pow((anti_solar_angle - 46.2f) / 1.25f, 2.0f));
    radiance -= float3(0.0012f, 0.0015f, 0.0018f) * alexander_band * bow_overlap;

    const float fogbow_profile = exp(-0.5f * pow((anti_solar_angle - 38.8f) / 2.2f, 2.0f));
    const float fogbow_gate = smoothstep(0.42f, 0.78f, aerosol) *
        smoothstep(0.015f, 0.22f, rain) * (1.0f - smoothstep(0.55f, 0.9f, rain));
    radiance += float3(0.72f, 0.76f, 0.82f) * fogbow_profile * fogbow_gate *
        solar_visibility * sun_above_horizon * 0.006f;

    const float glory_inner = exp(-0.5f * pow(anti_solar_angle / 1.25f, 2.0f));
    const float glory_ring_1 = exp(-0.5f * pow((anti_solar_angle - 3.0f) / 0.85f, 2.0f));
    const float glory_ring_2 = exp(-0.5f * pow((anti_solar_angle - 5.8f) / 1.05f, 2.0f));
    const float glory_ring_3 = exp(-0.5f * pow((anti_solar_angle - 8.8f) / 1.35f, 2.0f));
    const float glory_profile = glory_inner + 0.72f * glory_ring_1 +
        0.46f * glory_ring_2 + 0.24f * glory_ring_3;
    const float glory_gate = smoothstep(0.28f, 0.62f, aerosol) *
        smoothstep(0.015f, 0.20f, rain) * solar_visibility * sun_above_horizon;
    const float glory_spectrum = clamp(anti_solar_angle / 10.0f, 0.0f, 1.0f);
    const float3 glory_color = mix(float3(0.92f, 0.48f, 0.22f),
        float3(0.30f, 0.58f, 0.92f), glory_spectrum);
    radiance += glory_color * glory_profile * glory_gate * 0.0035f;

    const float sun_elevation_degrees = vice_degrees(asin(clamp(sun_direction.y, -1.0f, 1.0f)));
    const float view_elevation_degrees = vice_degrees(asin(clamp(view_direction.y, -1.0f, 1.0f)));
    const float arc_target_elevation = sun_elevation_degrees - 46.0f;
    const float arc_elevation_profile = exp(-0.5f *
        pow((view_elevation_degrees - arc_target_elevation) / 1.65f, 2.0f));
    const float2 view_horizontal = normalize(view_direction.xz + float2(1.0e-6f, 0.0f));
    const float2 sun_horizontal = normalize(sun_direction.xz + float2(1.0e-6f, 0.0f));
    const float arc_azimuth_gate = smoothstep(0.15f, 0.85f,
        abs(dot(view_horizontal, sun_horizontal)));
    const float high_sun_gate = smoothstep(58.0f, 64.0f, sun_elevation_degrees);
    const float arc_spectrum = clamp((arc_target_elevation - view_elevation_degrees + 1.5f) / 3.0f, 0.0f, 1.0f);
    const float3 arc_color = mix(float3(0.75f, 0.12f, 0.08f),
        float3(0.15f, 0.55f, 0.82f), arc_spectrum);
    radiance += arc_color * arc_elevation_profile * arc_azimuth_gate *
        high_sun_gate * ice * solar_visibility * 0.012f;

    const float solar_cosine = clamp(dot(view_direction, sun_direction), -1.0f, 1.0f);
    const float scatter_g = 0.78f;
    const float scatter_denominator = max(1.0f + scatter_g * scatter_g -
        2.0f * scatter_g * solar_cosine, 0.02f);
    const float forward_phase = (1.0f - scatter_g * scatter_g) /
        pow(scatter_denominator, 1.5f);
    const float precipitation_scatter = rain * (0.35f + 0.65f * aerosol) *
        solar_visibility * sun_above_horizon;
    radiance += frame.sun_color_intensity.rgb * min(forward_phase, 8.0f) *
        precipitation_scatter * 0.00065f;

    return max(radiance, float3(0.0f));
}

float3 vice_sky_radiance(float3 view_direction, constant SkyFrame& frame,
    texture2d<float, access::read> atmosphere_transmittance_lut,
    texture2d<float, access::read> atmosphere_multiscatter_lut) {
    view_direction = normalize(view_direction);
    const float3 sun_direction = normalize(frame.sun_direction_mie.xyz);
    const float3 sun_color = max(frame.sun_color_intensity.rgb, float3(0.0));
    const float sun_intensity = max(frame.sun_color_intensity.w, 0.0f);
    const float rayleigh_strength = max(frame.camera_up_rayleigh.w, 0.0f);
    const float mie_strength = max(frame.sun_direction_mie.w, 0.0f);
    const float g = clamp(frame.atmosphere_parameters.x, 0.0f, 0.98f);
    const float sun_body_distance = max(frame.celestial_body_geometry.z, 1.0e-6f);
    const float sun_body_radius = max(frame.celestial_body_geometry.w, 1.0e-6f);
    const float sun_radius = asin(clamp(sun_body_radius / sun_body_distance, 0.0f, 1.0f));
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
    const float polarizer_strength = clamp(frame.polarization_parameters.y, 0.0f, 1.0f);
    const float polarization_fraction = (1.0f - mu * mu) /
        max(1.0f + mu * mu, 1.0e-5f);
    const float3 polarization_axis = normalize(cross(sun_direction, view_direction) +
        float3(1.0e-6f, 0.0f, 0.0f));
    const float polarization_angle = atan2(
        dot(polarization_axis, frame.camera_up_rayleigh.xyz),
        dot(polarization_axis, frame.camera_right_aspect.xyz)
    );
    const float polarization_delta = polarization_angle - frame.polarization_parameters.x;
    const float polarization_transmission = 1.0f - polarizer_strength *
        polarization_fraction * pow(sin(polarization_delta), 2.0f);
    const float3 phase_scatter =
        beta_rayleigh * rayleigh_phase * polarization_transmission +
        beta_mie * mie_phase;
    const float atmosphere_density = clamp(frame.background_parameters.z, 0.0f, 1.0f);
    const float horizon_dip_sine = max(frame.background_parameters.w, 0.0f);
    const float solar_horizon_visibility = smoothstep(
        -0.12f, 0.04f, sun_direction.y + horizon_dip_sine
    );
    const bool use_planetary_luts =
        frame.cloud_planet_parameters.x > 0.5f && frame.cloud_planet_parameters.z > 0.5f;
    float3 sky = use_planetary_luts ? float3(0.0f) :
        sun_color * sun_intensity * phase_scatter * air_mass * 24.0f;
    if (!use_planetary_luts) {
        sky *= (0.35f + 0.65f * (1.0f - extinction)) *
            atmosphere_density * solar_horizon_visibility;
    }

    if (frame.cloud_planet_parameters.x > 0.5f && frame.cloud_planet_parameters.z > 0.5f) {
        const float radius = max(frame.cloud_planet_center.w, 100000.0f);
        const float3 centre = frame.cloud_planet_center.xyz;
        const float camera_altitude = max(length(centre) - radius, 0.0f);
        const float3 camera_up = normalize(-centre);
        const float shell_radius = radius + 80000.0f;
        const float b = dot(view_direction, centre);
        const float c = dot(centre, centre) - shell_radius * shell_radius;
        const float discriminant = b * b - c;
        if (discriminant >= 0.0f) {
            const float root = sqrt(discriminant);
            const float near_distance = b - root;
            const float distance_to_shell = near_distance > 0.0f ? near_distance : b + root;
            if (distance_to_shell > 0.0f) {
            const float3 local_up = normalize(view_direction * distance_to_shell - centre);
            const float3 ray = normalize(view_direction);
            const float3 from_camera = vice_sky_atmosphere_lut_sample(
                atmosphere_transmittance_lut, camera_altitude, dot(ray, camera_up));
            const float3 to_shell = vice_sky_atmosphere_lut_sample(
                atmosphere_transmittance_lut, 80000.0f, dot(ray, local_up));
            const float3 transmittance = clamp(from_camera / max(to_shell, 0.0001f), 0.0f, 1.0f);
            const float mean_altitude = 0.5f * (camera_altitude + 80000.0f);
            const float turbidity = clamp((1.0f + 7.0f * clamp(frame.cloud_planet_parameters.y, 0.0f, 1.0f)) / 2.0f, 0.25f, 8.0f);
            const float rayleigh_density = exp(-mean_altitude / 8500.0f);
            const float mie_density = exp(-mean_altitude / 1200.0f) * turbidity;
            const float ozone_delta = (mean_altitude - 25000.0f) / 15000.0f;
            const float ozone_density = exp(-0.5f * ozone_delta * ozone_delta);
            const float3 beta_rayleigh = float3(5.8e-6f, 1.35e-5f, 3.31e-5f) * rayleigh_density;
            const float3 beta_mie = float3(2.1e-5f) * mie_density;
            const float3 beta_ozone = float3(0.72f, 1.0f, 0.18f) * (6.5e-7f * ozone_density);
            const float3 extinction = beta_rayleigh + beta_mie + beta_ozone;
            const float mu_lut = clamp(dot(ray, sun_direction), -1.0f, 1.0f);
            const float rayleigh_phase_lut = (3.0f / (16.0f * VICE_PI)) * (1.0f + mu_lut * mu_lut);
            const float mie_g_lut = 0.76f;
            const float mie_denominator_lut = max(1.0f + mie_g_lut * mie_g_lut -
                2.0f * mie_g_lut * mu_lut, 0.0001f);
            const float mie_phase_lut = ((1.0f - mie_g_lut * mie_g_lut) / (4.0f * VICE_PI)) /
                pow(mie_denominator_lut, 1.5f);
            const float3 single_scattering = (
                beta_rayleigh * rayleigh_phase_lut * polarization_transmission +
                beta_mie * mie_phase_lut
            ) / max(extinction, float3(1.0e-8f));
            const float solar_visibility = smoothstep(-0.06f, 0.025f, dot(sun_direction, local_up));
            const float3 multiple = vice_sky_atmosphere_lut_sample(
                atmosphere_multiscatter_lut, camera_altitude, dot(sun_direction, camera_up));
            sky = single_scattering * sun_color * sun_intensity *
                    (1.0f - transmittance) * solar_visibility +
                multiple * sun_color * (1.0f - transmittance) * sun_intensity * solar_visibility;
            }
        }
    }

    if (!use_planetary_luts) {
        const float horizon = exp(-altitude / horizon_falloff);
        sky += sun_color * sun_intensity * horizon * float3(0.018f, 0.011f, 0.006f) *
            atmosphere_density * solar_horizon_visibility;
    }

    const float disk_inner = cos(sun_radius * 0.55f);
    const float disk_outer = cos(sun_radius * 2.2f);
    const float sun_disk = smoothstep(disk_outer, disk_inner, mu);
    sky += sun_color * sun_intensity * sun_disk * 7.5f;

    const float sun_height = clamp(sun_direction.y * 0.5f + 0.5f, 0.0f, 1.0f);
    const float sun_scale = clamp(sun_intensity / 4.2f, 0.0f, 1.0f);
    const float3 ground = max(frame.ground_albedo.rgb, float3(0.0f)) *
        sun_color * (0.12f * sun_scale + sun_intensity * 0.07f * sun_height) * solar_horizon_visibility;
    const float sky_weight = smoothstep(
        -horizon_dip_sine - 0.08f,
        -horizon_dip_sine + 0.025f,
        view_direction.y
    );
    float3 radiance = mix(ground, sky, sky_weight);
    radiance += vice_optical_phenomena(view_direction, frame) * sky_weight;
    radiance += vice_moon_radiance(view_direction, frame) * sky_weight;
    // Night sky background: starlight and lunar skylight.
    {
        const float night = clamp(frame.celestial_parameters.y, 0.0f, 1.0f);
        const float lunar = max(frame.celestial_parameters.z, 0.0f);
        const float3 night_sky = float3(0.18f, 0.28f, 0.55f) * (0.0012f + lunar) * night;
        radiance += night_sky * sky_weight;
        const float moon_alignment = clamp(dot(view_direction,
            normalize(frame.celestial_moon_direction_illumination.xyz)), -1.0f, 1.0f);
        const float chord_squared = max(2.0f - 2.0f * moon_alignment, 0.0f);
        const float moon_scatter = 0.65f * exp(-chord_squared / (2.0f * 0.020f * 0.020f)) +
            0.35f * exp(-chord_squared / (2.0f * 0.060f * 0.060f));
        radiance += float3(0.72f, 0.78f, 0.90f) * max(lunar - 0.0012f, 0.0f) *
            0.16f * moon_scatter * night * sky_weight;
    }
    // Catalog stars are rendered by the dedicated additive star-field pass (ADR 0059).
    // Milky Way band and airglow (ADR 0062), occluded by clouds below.
    radiance += vice_milky_way_airglow(view_direction, frame) * sky_weight;
    const float city_skyglow = max(frame.night_environment.x, 0.0f) * 0.02f;
    const float city_horizon_profile = 0.18f + 0.82f *
        pow(1.0f - clamp(view_direction.y, 0.0f, 1.0f), 1.5f);
    radiance += max(frame.night_environment.yzw, float3(0.0f)) *
        city_skyglow * city_horizon_profile * sky_weight;
    // Catalog stars are rendered by the dedicated additive star-field pass (ADR 0059).
    radiance = vice_apply_cloud_layer(radiance, view_direction, frame);
    const float flash_intensity = max(frame.storm_flash.w, 0.0f);
    if (flash_intensity > 0.001f) {
        const float flash_alignment = clamp(dot(view_direction,
            normalize(frame.storm_flash.xyz)), -1.0f, 1.0f);
        const float flash_chord_squared = max(2.0f - 2.0f * flash_alignment, 0.0f);
        const float flash_profile = exp(-flash_chord_squared / (2.0f * 0.72f * 0.72f));
        const float cloud_flash_gain = 1.0f + 0.65f * clamp(frame.cloud_layer_parameters.x, 0.0f, 1.0f);
        radiance += float3(0.78f, 0.86f, 1.0f) * flash_intensity *
            flash_profile * cloud_flash_gain;
    }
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
    texture2d<float> cloud_volume_texture [[texture(1)]],
    texture2d<float, access::read> atmosphere_transmittance_lut [[texture(2)]],
    texture2d<float, access::read> atmosphere_multiscatter_lut [[texture(3)]]) {
    const float3 radiance = vice_sky_radiance(vice_sky_view_direction(input, frame), frame,
        atmosphere_transmittance_lut, atmosphere_multiscatter_lut);
    return float4(vice_sky_composite_cloud_volume(
        radiance, input.position.xy, frame, cloud_volume_texture
    ), 1.0f);
}

fragment float4 vice_runtime_panorama_fs(
    SkyVertexOut input [[stage_in]],
    constant SkyFrame& frame [[buffer(0)]],
    texture2d<float> sky_panorama [[texture(0)]],
    texture2d<float> cloud_volume_texture [[texture(1)]],
    texture2d<float, access::read> atmosphere_transmittance_lut [[texture(2)]],
    texture2d<float, access::read> atmosphere_multiscatter_lut [[texture(3)]],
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


struct StarFieldConstants {
    float camera_forward_tan_half_fov[4]{};
    float camera_right_aspect[4]{};
    float camera_up_horizon_sin[4]{};
    float celestial_star_transform[4]{};
    float viewport_and_limits[4]{};
    float scintillation_and_scale[4]{};
    float cloud_layer_parameters[4]{};
    float cloud_animation[4]{};
    float cloud_volume_parameters[4]{};
};

static_assert(sizeof(StarFieldConstants) == 144U);
static_assert(offsetof(StarFieldConstants, camera_forward_tan_half_fov) == 0U);
static_assert(offsetof(StarFieldConstants, camera_right_aspect) == 16U);
static_assert(offsetof(StarFieldConstants, camera_up_horizon_sin) == 32U);
static_assert(offsetof(StarFieldConstants, celestial_star_transform) == 48U);
static_assert(offsetof(StarFieldConstants, viewport_and_limits) == 64U);
static_assert(offsetof(StarFieldConstants, scintillation_and_scale) == 80U);
static_assert(offsetof(StarFieldConstants, cloud_layer_parameters) == 96U);
static_assert(offsetof(StarFieldConstants, cloud_animation) == 112U);
static_assert(offsetof(StarFieldConstants, cloud_volume_parameters) == 128U);

inline constexpr render::ShaderBindingKey star_field_constants_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

inline constexpr render::ShaderBindingKey star_field_instances_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 1,
    .space = 0,
    .array_element = 0,
};

inline constexpr render::ShaderBindingKey star_field_cloud_volume_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 2,
    .space = 0,
    .array_element = 0,
};

inline constexpr std::array star_field_vertex_resources{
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

inline constexpr std::array star_field_fragment_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0,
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

inline constexpr std::string_view star_field_hlsl_source = R"(
cbuffer StarFieldFrame : register(b0) {
    float4 camera_forward_tan_half_fov;
    float4 camera_right_aspect;
    float4 camera_up_horizon_sin;
    float4 celestial_star_transform;
    float4 viewport_and_limits;
    float4 scintillation_and_scale;
    float4 cloud_layer_parameters;
    float4 cloud_animation;
    float4 cloud_volume_parameters;
};

struct GpuStar {
    float4 dir_vmag;
    float4 color_phase;
};

StructuredBuffer<GpuStar> star_instances : register(t1);
Texture2D<float4> cloud_volume_texture : register(t2);

struct StarVertexOut {
    float4 position : SV_Position;
    float2 local_px : TEXCOORD0;
    float3 radiance : TEXCOORD1;
    float3 world_dir : TEXCOORD2;
};

float vice_star_airmass(float altitude_rad) {
    const float alt_deg = clamp(altitude_rad * 57.2957795, 0.0, 90.0);
    const float sin_alt = sin(max(altitude_rad, 0.0));
    const float denom = sin_alt + 0.50572 * pow(alt_deg + 6.07995, -1.6364);
    return clamp(1.0 / max(denom, 0.001), 1.0, 38.0);
}

StarVertexOut vice_runtime_stars_vs(uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID) {
    StarVertexOut output;
    output.position = float4(0.0, 0.0, 0.0, 0.0);
    output.local_px = float2(0.0, 0.0);
    output.radiance = float3(0.0, 0.0, 0.0);
    output.world_dir = float3(0.0, 1.0, 0.0);

    const GpuStar star = star_instances[instance_id];
    const float3 eq = star.dir_vmag.xyz;
    const float vmag = star.dir_vmag.w;
    const float limiting_mag = viewport_and_limits.z;
    const float star_visibility = saturate(viewport_and_limits.w);
    if (star_visibility <= 0.001 || vmag > limiting_mag) {
        return output;
    }

    const float sin_lat = celestial_star_transform.x;
    const float cos_lat = celestial_star_transform.y;
    const float sin_lst = celestial_star_transform.z;
    const float cos_lst = celestial_star_transform.w;

    const float east = -sin_lst * eq.x + cos_lst * eq.y;
    const float north = -sin_lat * cos_lst * eq.x - sin_lat * sin_lst * eq.y + cos_lat * eq.z;
    const float up = cos_lat * cos_lst * eq.x + cos_lat * sin_lst * eq.y + sin_lat * eq.z;
    const float3 world_dir = normalize(float3(east, up, -north));

    const float horizon_sin = camera_up_horizon_sin.w;
    if (world_dir.y < horizon_sin - 0.02) {
        return output;
    }

    const float3 cam_fwd = camera_forward_tan_half_fov.xyz;
    const float tan_half_fov = max(camera_forward_tan_half_fov.w, 0.001);
    const float3 cam_right = camera_right_aspect.xyz;
    const float aspect = max(camera_right_aspect.w, 0.001);
    const float3 cam_up = camera_up_horizon_sin.xyz;

    const float fwd_dot = dot(world_dir, cam_fwd);
    if (fwd_dot <= 0.001) {
        return output;
    }

    const float ndc_x = dot(world_dir, cam_right) / (fwd_dot * aspect * tan_half_fov);
    const float ndc_y = dot(world_dir, cam_up) / (fwd_dot * tan_half_fov);
    if (abs(ndc_x) > 1.05 || abs(ndc_y) > 1.05) {
        return output;
    }

    const float altitude_rad = asin(clamp(world_dir.y, -1.0, 1.0));
    const float airmass = vice_star_airmass(max(altitude_rad, 0.0));
    const float horizon_fade = smoothstep(horizon_sin - 0.015, horizon_sin + 0.035, world_dir.y);
    const float3 extinction = float3(
        exp(-0.14 * airmass),
        exp(-0.20 * airmass),
        exp(-0.31 * airmass)
    ) * horizon_fade;

    const float mag_fade = smoothstep(limiting_mag, limiting_mag - 0.75, vmag);
    const float relative_flux = pow(10.0, -0.4 * vmag);
    const float sky_dimming = saturate(scintillation_and_scale.z);
    const float flux_scale = max(scintillation_and_scale.w, 0.0);

    float scint = 1.0;
    const float scint_strength = scintillation_and_scale.y;
    if (scint_strength > 0.001) {
        const float t = scintillation_and_scale.x;
        const float phase = star.color_phase.w;
        const float amp = min(0.28 * pow(airmass, 1.15) * 0.16, 0.32) * scint_strength;
        const float wave = 0.60 * sin(t * 7.3 + phase) + 0.40 * sin(t * 13.1 + phase * 2.37);
        scint = max(0.55, 1.0 + amp * wave);
    }

    const float bright_boost = clamp((1.0 - vmag) * 0.35, 0.0, 1.1);
    const float half_size_px = 2.4 + bright_boost;

    static const float2 kQuadCorners[6] = {
        float2(-1.0, -1.0),
        float2( 1.0, -1.0),
        float2( 1.0,  1.0),
        float2(-1.0, -1.0),
        float2( 1.0,  1.0),
        float2(-1.0,  1.0)
    };
    const float2 corner = kQuadCorners[vertex_id % 6U] * half_size_px;
    const float2 pixel_to_ndc = float2(
        2.0 / max(viewport_and_limits.x, 1.0),
        2.0 / max(viewport_and_limits.y, 1.0)
    );

    output.position = float4(float2(ndc_x, ndc_y) + corner * pixel_to_ndc, 0.0, 1.0);
    output.local_px = corner;
    output.radiance = star.color_phase.rgb * (relative_flux * flux_scale * star_visibility * sky_dimming * mag_fade * scint) * extinction;
    output.world_dir = world_dir;
    return output;
}

float vice_star_cloud_hash(float2 p) {
    p = p - floor(p / 32.0) * 32.0;
    return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
}

float vice_star_cloud_noise(float2 p) {
    const float2 cell = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    return lerp(
        lerp(vice_star_cloud_hash(cell), vice_star_cloud_hash(cell + float2(1.0, 0.0)), f.x),
        lerp(vice_star_cloud_hash(cell + float2(0.0, 1.0)), vice_star_cloud_hash(cell + float2(1.0, 1.0)), f.x),
        f.y
    );
}

float vice_star_analytic_cloud_transmittance(float3 view_dir) {
    const float coverage = saturate(cloud_layer_parameters.x);
    if (coverage <= 0.001 || view_dir.y <= 0.02) {
        return 1.0;
    }
    const float height_above = max(cloud_layer_parameters.z - cloud_volume_parameters.w, 60.0);
    const float dist = min(height_above / max(view_dir.y, 0.04), 32000.0);
    const float2 world_xz = cloud_animation.zw + view_dir.xz * dist + cloud_animation.xy;
    const float2 uv = world_xz * max(cloud_layer_parameters.w, 0.00001);
    const float fbm = 0.62 * vice_star_cloud_noise(uv) + 0.38 * vice_star_cloud_noise(uv * 2.07 + 7.3);
    const float cloud_alpha = smoothstep(1.0 - coverage, 1.0 - coverage * 0.25, fbm) *
        saturate(cloud_layer_parameters.y) * smoothstep(0.02, 0.16, view_dir.y);
    return 1.0 - saturate(cloud_alpha);
}

float4 vice_runtime_stars_fs(StarVertexOut input) : SV_Target0 {
    const float sigma = 0.65;
    const float r2 = dot(input.local_px, input.local_px);
    const float psf = exp(-0.5 * r2 / (sigma * sigma));
    if (psf <= 0.001) {
        discard;
    }
    float cloud_transmittance = 1.0;
    if (cloud_volume_parameters.x >= 0.5) {
        const float4 cloud = cloud_volume_texture.Load(int3(int2(input.position.xy), 0));
        cloud_transmittance = 1.0 - saturate(cloud.a);
    } else {
        cloud_transmittance = vice_star_analytic_cloud_transmittance(normalize(input.world_dir));
    }
    return float4(max(input.radiance * psf * cloud_transmittance, 0.0), 0.0);
}
)";

inline constexpr std::string_view star_field_metal_source = R"(
#include <metal_stdlib>
using namespace metal;

struct StarFieldFrame {
    float4 camera_forward_tan_half_fov;
    float4 camera_right_aspect;
    float4 camera_up_horizon_sin;
    float4 celestial_star_transform;
    float4 viewport_and_limits;
    float4 scintillation_and_scale;
    float4 cloud_layer_parameters;
    float4 cloud_animation;
    float4 cloud_volume_parameters;
};

struct GpuStar {
    float4 dir_vmag;
    float4 color_phase;
};

struct StarVertexOut {
    float4 position [[position]];
    float2 local_px;
    float3 radiance;
    float3 world_dir;
};

float vice_star_airmass(float altitude_rad) {
    const float alt_deg = clamp(altitude_rad * 57.2957795f, 0.0f, 90.0f);
    const float sin_alt = sin(max(altitude_rad, 0.0f));
    const float denom = sin_alt + 0.50572f * pow(alt_deg + 6.07995f, -1.6364f);
    return clamp(1.0f / max(denom, 0.001f), 1.0f, 38.0f);
}

vertex StarVertexOut vice_runtime_stars_vs(
    uint vertex_id [[vertex_id]],
    uint instance_id [[instance_id]],
    constant StarFieldFrame& frame [[buffer(0)]],
    device const GpuStar* star_instances [[buffer(1)]]
) {
    StarVertexOut output;
    output.position = float4(0.0f, 0.0f, 0.0f, 0.0f);
    output.local_px = float2(0.0f, 0.0f);
    output.radiance = float3(0.0f, 0.0f, 0.0f);
    output.world_dir = float3(0.0f, 1.0f, 0.0f);

    const GpuStar star = star_instances[instance_id];
    const float3 eq = star.dir_vmag.xyz;
    const float vmag = star.dir_vmag.w;
    const float limiting_mag = frame.viewport_and_limits.z;
    const float star_visibility = clamp(frame.viewport_and_limits.w, 0.0f, 1.0f);
    if (star_visibility <= 0.001f || vmag > limiting_mag) {
        return output;
    }

    const float sin_lat = frame.celestial_star_transform.x;
    const float cos_lat = frame.celestial_star_transform.y;
    const float sin_lst = frame.celestial_star_transform.z;
    const float cos_lst = frame.celestial_star_transform.w;

    const float east = -sin_lst * eq.x + cos_lst * eq.y;
    const float north = -sin_lat * cos_lst * eq.x - sin_lat * sin_lst * eq.y + cos_lat * eq.z;
    const float up = cos_lat * cos_lst * eq.x + cos_lat * sin_lst * eq.y + sin_lat * eq.z;
    const float3 world_dir = normalize(float3(east, up, -north));

    const float horizon_sin = frame.camera_up_horizon_sin.w;
    if (world_dir.y < horizon_sin - 0.02f) {
        return output;
    }

    const float3 cam_fwd = frame.camera_forward_tan_half_fov.xyz;
    const float tan_half_fov = max(frame.camera_forward_tan_half_fov.w, 0.001f);
    const float3 cam_right = frame.camera_right_aspect.xyz;
    const float aspect = max(frame.camera_right_aspect.w, 0.001f);
    const float3 cam_up = frame.camera_up_horizon_sin.xyz;

    const float fwd_dot = dot(world_dir, cam_fwd);
    if (fwd_dot <= 0.001f) {
        return output;
    }

    const float ndc_x = dot(world_dir, cam_right) / (fwd_dot * aspect * tan_half_fov);
    const float ndc_y = dot(world_dir, cam_up) / (fwd_dot * tan_half_fov);
    if (abs(ndc_x) > 1.05f || abs(ndc_y) > 1.05f) {
        return output;
    }

    const float altitude_rad = asin(clamp(world_dir.y, -1.0f, 1.0f));
    const float airmass = vice_star_airmass(max(altitude_rad, 0.0f));
    const float horizon_fade = smoothstep(horizon_sin - 0.015f, horizon_sin + 0.035f, world_dir.y);
    const float3 extinction = float3(
        exp(-0.14f * airmass),
        exp(-0.20f * airmass),
        exp(-0.31f * airmass)
    ) * horizon_fade;

    const float mag_fade = smoothstep(limiting_mag, limiting_mag - 0.75f, vmag);
    const float relative_flux = pow(10.0f, -0.4f * vmag);
    const float sky_dimming = clamp(frame.scintillation_and_scale.z, 0.0f, 1.0f);
    const float flux_scale = max(frame.scintillation_and_scale.w, 0.0f);

    float scint = 1.0f;
    const float scint_strength = frame.scintillation_and_scale.y;
    if (scint_strength > 0.001f) {
        const float t = frame.scintillation_and_scale.x;
        const float phase = star.color_phase.w;
        const float amp = min(0.28f * pow(airmass, 1.15f) * 0.16f, 0.32f) * scint_strength;
        const float wave = 0.60f * sin(t * 7.3f + phase) + 0.40f * sin(t * 13.1f + phase * 2.37f);
        scint = max(0.55f, 1.0f + amp * wave);
    }

    const float bright_boost = clamp((1.0f - vmag) * 0.35f, 0.0f, 1.1f);
    const float half_size_px = 2.4f + bright_boost;

    const float2 kQuadCorners[6] = {
        float2(-1.0f, -1.0f),
        float2( 1.0f, -1.0f),
        float2( 1.0f,  1.0f),
        float2(-1.0f, -1.0f),
        float2( 1.0f,  1.0f),
        float2(-1.0f,  1.0f)
    };
    const float2 corner = kQuadCorners[vertex_id % 6U] * half_size_px;
    const float2 pixel_to_ndc = float2(
        2.0f / max(frame.viewport_and_limits.x, 1.0f),
        2.0f / max(frame.viewport_and_limits.y, 1.0f)
    );

    output.position = float4(float2(ndc_x, ndc_y) + corner * pixel_to_ndc, 0.0f, 1.0f);
    output.local_px = corner;
    output.radiance = star.color_phase.rgb * (relative_flux * flux_scale * star_visibility * sky_dimming * mag_fade * scint) * extinction;
    output.world_dir = world_dir;
    return output;
}

float vice_star_cloud_hash(float2 p) {
    p = p - floor(p / 32.0f) * 32.0f;
    return fract(sin(dot(p, float2(127.1f, 311.7f))) * 43758.5453f);
}

float vice_star_cloud_noise(float2 p) {
    const float2 cell = floor(p);
    float2 f = fract(p);
    f = f * f * (3.0f - 2.0f * f);
    return mix(
        mix(vice_star_cloud_hash(cell), vice_star_cloud_hash(cell + float2(1.0f, 0.0f)), f.x),
        mix(vice_star_cloud_hash(cell + float2(0.0f, 1.0f)), vice_star_cloud_hash(cell + float2(1.0f, 1.0f)), f.x),
        f.y
    );
}

float vice_star_analytic_cloud_transmittance(float3 view_dir, constant StarFieldFrame& frame) {
    const float coverage = clamp(frame.cloud_layer_parameters.x, 0.0f, 1.0f);
    if (coverage <= 0.001f || view_dir.y <= 0.02f) {
        return 1.0f;
    }
    const float height_above = max(frame.cloud_layer_parameters.z - frame.cloud_volume_parameters.w, 60.0f);
    const float dist = min(height_above / max(view_dir.y, 0.04f), 32000.0f);
    const float2 world_xz = frame.cloud_animation.zw + view_dir.xz * dist + frame.cloud_animation.xy;
    const float2 uv = world_xz * max(frame.cloud_layer_parameters.w, 0.00001f);
    const float fbm = 0.62f * vice_star_cloud_noise(uv) + 0.38f * vice_star_cloud_noise(uv * 2.07f + 7.3f);
    const float cloud_alpha = smoothstep(1.0f - coverage, 1.0f - coverage * 0.25f, fbm) *
        clamp(frame.cloud_layer_parameters.y, 0.0f, 1.0f) * smoothstep(0.02f, 0.16f, view_dir.y);
    return 1.0f - clamp(cloud_alpha, 0.0f, 1.0f);
}

fragment float4 vice_runtime_stars_fs(
    StarVertexOut input [[stage_in]],
    constant StarFieldFrame& frame [[buffer(0)]],
    texture2d<float> cloud_volume_texture [[texture(2)]]
) {
    const float sigma = 0.65f;
    const float r2 = dot(input.local_px, input.local_px);
    const float psf = exp(-0.5f * r2 / (sigma * sigma));
    if (psf <= 0.001f) {
        discard_fragment();
    }
    float cloud_transmittance = 1.0f;
    if (frame.cloud_volume_parameters.x >= 0.5f) {
        const uint2 coord = uint2(max(input.position.xy, float2(0.0f)));
        const float4 cloud = cloud_volume_texture.read(coord);
        cloud_transmittance = 1.0f - clamp(cloud.a, 0.0f, 1.0f);
    } else {
        cloud_transmittance = vice_star_analytic_cloud_transmittance(normalize(input.world_dir), frame);
    }
    return float4(max(input.radiance * psf * cloud_transmittance, 0.0f), 0.0f);
}
)";


struct PlanetFieldConstants {
    float camera_forward_tan_half_fov[4]{};
    float camera_right_aspect[4]{};
    float camera_up_horizon_sin[4]{};
    float viewport_and_limits[4]{};      // width, height, limiting_mag, sky_dimming
    float scale_and_count[4]{};          // flux_scale, planet_count, 0, 0
    float cloud_layer_parameters[4]{};
    float cloud_animation[4]{};
    float cloud_volume_parameters[4]{};
    float planet_dir_vmag[5][4]{};       // xyz: local world dir, w: apparent magnitude
    float planet_color_radius[5][4]{};   // rgb: linear color, w: half_size_px
};

static_assert(sizeof(PlanetFieldConstants) == 288U);

inline constexpr render::ShaderBindingKey planet_field_constants_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

inline constexpr render::ShaderBindingKey planet_field_cloud_volume_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 1,
    .space = 0,
    .array_element = 0,
};

inline constexpr std::array planet_field_vertex_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
};

inline constexpr std::array planet_field_fragment_resources{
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

inline constexpr std::string_view planet_field_hlsl_source = R"(
cbuffer PlanetFieldFrame : register(b0) {
    float4 camera_forward_tan_half_fov;
    float4 camera_right_aspect;
    float4 camera_up_horizon_sin;
    float4 viewport_and_limits;
    float4 scale_and_count;
    float4 cloud_layer_parameters;
    float4 cloud_animation;
    float4 cloud_volume_parameters;
    float4 planet_dir_vmag[5];
    float4 planet_color_radius[5];
};

Texture2D<float4> cloud_volume_texture : register(t1);

struct PlanetVertexOut {
    float4 position : SV_Position;
    float2 local_px : TEXCOORD0;
    float3 radiance : TEXCOORD1;
    float3 world_dir : TEXCOORD2;
};

float vice_planet_airmass(float altitude_rad) {
    const float alt_deg = clamp(altitude_rad * 57.2957795, 0.0, 90.0);
    const float sin_alt = sin(max(altitude_rad, 0.0));
    const float denom = sin_alt + 0.50572 * pow(alt_deg + 6.07995, -1.6364);
    return clamp(1.0 / max(denom, 0.001), 1.0, 38.0);
}

PlanetVertexOut vice_runtime_planets_vs(uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID) {
    PlanetVertexOut output;
    output.position = float4(0.0, 0.0, 0.0, 0.0);
    output.local_px = float2(0.0, 0.0);
    output.radiance = float3(0.0, 0.0, 0.0);
    output.world_dir = float3(0.0, 1.0, 0.0);

    if (instance_id >= 5U || instance_id >= uint(scale_and_count.y + 0.5)) {
        return output;
    }

    const float3 world_dir = normalize(planet_dir_vmag[instance_id].xyz);
    const float vmag = planet_dir_vmag[instance_id].w;
    const float limiting_mag = viewport_and_limits.z;
    const float sky_dimming = saturate(viewport_and_limits.w);
    const float horizon_sin = camera_up_horizon_sin.w;
    if (sky_dimming <= 0.001 || vmag > limiting_mag || world_dir.y < horizon_sin - 0.02) {
        return output;
    }

    const float3 cam_fwd = camera_forward_tan_half_fov.xyz;
    const float tan_half_fov = max(camera_forward_tan_half_fov.w, 0.001);
    const float3 cam_right = camera_right_aspect.xyz;
    const float aspect = max(camera_right_aspect.w, 0.001);
    const float3 cam_up = camera_up_horizon_sin.xyz;

    const float fwd_dot = dot(world_dir, cam_fwd);
    if (fwd_dot <= 0.001) {
        return output;
    }

    const float ndc_x = dot(world_dir, cam_right) / (fwd_dot * aspect * tan_half_fov);
    const float ndc_y = dot(world_dir, cam_up) / (fwd_dot * tan_half_fov);
    if (abs(ndc_x) > 1.05 || abs(ndc_y) > 1.05) {
        return output;
    }

    const float altitude_rad = asin(clamp(world_dir.y, -1.0, 1.0));
    const float airmass = vice_planet_airmass(max(altitude_rad, 0.0));
    const float horizon_fade = smoothstep(horizon_sin - 0.015, horizon_sin + 0.035, world_dir.y);
    const float3 extinction = float3(
        exp(-0.14 * airmass),
        exp(-0.20 * airmass),
        exp(-0.31 * airmass)
    ) * horizon_fade;

    const float mag_fade = smoothstep(limiting_mag, limiting_mag - 0.75, vmag);
    const float relative_flux = pow(10.0, -0.4 * vmag);
    const float flux_scale = max(scale_and_count.x, 0.0);
    const float half_size_px = max(planet_color_radius[instance_id].w, 2.5);

    static const float2 kQuadCorners[6] = {
        float2(-1.0, -1.0),
        float2( 1.0, -1.0),
        float2( 1.0,  1.0),
        float2(-1.0, -1.0),
        float2( 1.0,  1.0),
        float2(-1.0,  1.0)
    };
    const float2 corner = kQuadCorners[vertex_id % 6U] * half_size_px;
    const float2 pixel_to_ndc = float2(
        2.0 / max(viewport_and_limits.x, 1.0),
        2.0 / max(viewport_and_limits.y, 1.0)
    );

    output.position = float4(float2(ndc_x, ndc_y) + corner * pixel_to_ndc, 0.0, 1.0);
    output.local_px = corner;
    output.radiance = planet_color_radius[instance_id].rgb * (relative_flux * flux_scale * sky_dimming * mag_fade) * extinction;
    output.world_dir = world_dir;
    return output;
}

float vice_planet_cloud_hash(float2 p) {
    p = p - floor(p / 32.0) * 32.0;
    return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
}

float vice_planet_cloud_noise(float2 p) {
    const float2 cell = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    return lerp(
        lerp(vice_planet_cloud_hash(cell), vice_planet_cloud_hash(cell + float2(1.0, 0.0)), f.x),
        lerp(vice_planet_cloud_hash(cell + float2(0.0, 1.0)), vice_planet_cloud_hash(cell + float2(1.0, 1.0)), f.x),
        f.y
    );
}

float vice_planet_analytic_cloud_transmittance(float3 view_dir) {
    const float coverage = saturate(cloud_layer_parameters.x);
    if (coverage <= 0.001 || view_dir.y <= 0.02) {
        return 1.0;
    }
    const float height_above = max(cloud_layer_parameters.z - cloud_volume_parameters.w, 60.0);
    const float dist = min(height_above / max(view_dir.y, 0.04), 32000.0);
    const float2 world_xz = cloud_animation.zw + view_dir.xz * dist + cloud_animation.xy;
    const float2 uv = world_xz * max(cloud_layer_parameters.w, 0.00001);
    const float fbm = 0.62 * vice_planet_cloud_noise(uv) + 0.38 * vice_planet_cloud_noise(uv * 2.07 + 7.3);
    const float cloud_alpha = smoothstep(1.0 - coverage, 1.0 - coverage * 0.25, fbm) *
        saturate(cloud_layer_parameters.y) * smoothstep(0.02, 0.16, view_dir.y);
    return 1.0 - saturate(cloud_alpha);
}

float4 vice_runtime_planets_fs(PlanetVertexOut input) : SV_Target0 {
    const float sigma = 0.72;
    const float r2 = dot(input.local_px, input.local_px);
    const float psf = exp(-0.5 * r2 / (sigma * sigma));
    if (psf <= 0.001) {
        discard;
    }
    float cloud_transmittance = 1.0;
    if (cloud_volume_parameters.x >= 0.5) {
        const float4 cloud = cloud_volume_texture.Load(int3(int2(input.position.xy), 0));
        cloud_transmittance = 1.0 - saturate(cloud.a);
    } else {
        cloud_transmittance = vice_planet_analytic_cloud_transmittance(normalize(input.world_dir));
    }
    return float4(max(input.radiance * psf * cloud_transmittance, 0.0), 0.0);
}
)";

inline constexpr std::string_view planet_field_metal_source = R"(
#include <metal_stdlib>
using namespace metal;

struct PlanetFieldFrame {
    float4 camera_forward_tan_half_fov;
    float4 camera_right_aspect;
    float4 camera_up_horizon_sin;
    float4 viewport_and_limits;
    float4 scale_and_count;
    float4 cloud_layer_parameters;
    float4 cloud_animation;
    float4 cloud_volume_parameters;
    float4 planet_dir_vmag[5];
    float4 planet_color_radius[5];
};

struct PlanetVertexOut {
    float4 position [[position]];
    float2 local_px;
    float3 radiance;
    float3 world_dir;
};

float vice_planet_airmass(float altitude_rad) {
    const float alt_deg = clamp(altitude_rad * 57.2957795f, 0.0f, 90.0f);
    const float sin_alt = sin(max(altitude_rad, 0.0f));
    const float denom = sin_alt + 0.50572f * pow(alt_deg + 6.07995f, -1.6364f);
    return clamp(1.0f / max(denom, 0.001f), 1.0f, 38.0f);
}

vertex PlanetVertexOut vice_runtime_planets_vs(
    uint vertex_id [[vertex_id]],
    uint instance_id [[instance_id]],
    constant PlanetFieldFrame& frame [[buffer(0)]]
) {
    PlanetVertexOut output;
    output.position = float4(0.0f, 0.0f, 0.0f, 0.0f);
    output.local_px = float2(0.0f, 0.0f);
    output.radiance = float3(0.0f, 0.0f, 0.0f);
    output.world_dir = float3(0.0f, 1.0f, 0.0f);

    if (instance_id >= 5U || instance_id >= uint(frame.scale_and_count.y + 0.5f)) {
        return output;
    }

    const float3 world_dir = normalize(frame.planet_dir_vmag[instance_id].xyz);
    const float vmag = frame.planet_dir_vmag[instance_id].w;
    const float limiting_mag = frame.viewport_and_limits.z;
    const float sky_dimming = clamp(frame.viewport_and_limits.w, 0.0f, 1.0f);
    const float horizon_sin = frame.camera_up_horizon_sin.w;
    if (sky_dimming <= 0.001f || vmag > limiting_mag || world_dir.y < horizon_sin - 0.02f) {
        return output;
    }

    const float3 cam_fwd = frame.camera_forward_tan_half_fov.xyz;
    const float tan_half_fov = max(frame.camera_forward_tan_half_fov.w, 0.001f);
    const float3 cam_right = frame.camera_right_aspect.xyz;
    const float aspect = max(frame.camera_right_aspect.w, 0.001f);
    const float3 cam_up = frame.camera_up_horizon_sin.xyz;

    const float fwd_dot = dot(world_dir, cam_fwd);
    if (fwd_dot <= 0.001f) {
        return output;
    }

    const float ndc_x = dot(world_dir, cam_right) / (fwd_dot * aspect * tan_half_fov);
    const float ndc_y = dot(world_dir, cam_up) / (fwd_dot * tan_half_fov);
    if (abs(ndc_x) > 1.05f || abs(ndc_y) > 1.05f) {
        return output;
    }

    const float altitude_rad = asin(clamp(world_dir.y, -1.0f, 1.0f));
    const float airmass = vice_planet_airmass(max(altitude_rad, 0.0f));
    const float horizon_fade = smoothstep(horizon_sin - 0.015f, horizon_sin + 0.035f, world_dir.y);
    const float3 extinction = float3(
        exp(-0.14f * airmass),
        exp(-0.20f * airmass),
        exp(-0.31f * airmass)
    ) * horizon_fade;

    const float mag_fade = smoothstep(limiting_mag, limiting_mag - 0.75f, vmag);
    const float relative_flux = pow(10.0f, -0.4f * vmag);
    const float flux_scale = max(frame.scale_and_count.x, 0.0f);
    const float half_size_px = max(frame.planet_color_radius[instance_id].w, 2.5f);

    const float2 kQuadCorners[6] = {
        float2(-1.0f, -1.0f),
        float2( 1.0f, -1.0f),
        float2( 1.0f,  1.0f),
        float2(-1.0f, -1.0f),
        float2( 1.0f,  1.0f),
        float2(-1.0f,  1.0f)
    };
    const float2 corner = kQuadCorners[vertex_id % 6U] * half_size_px;
    const float2 pixel_to_ndc = float2(
        2.0f / max(frame.viewport_and_limits.x, 1.0f),
        2.0f / max(frame.viewport_and_limits.y, 1.0f)
    );

    output.position = float4(float2(ndc_x, ndc_y) + corner * pixel_to_ndc, 0.0f, 1.0f);
    output.local_px = corner;
    output.radiance = frame.planet_color_radius[instance_id].rgb * (relative_flux * flux_scale * sky_dimming * mag_fade) * extinction;
    output.world_dir = world_dir;
    return output;
}

float vice_planet_cloud_hash(float2 p) {
    p = p - floor(p / 32.0f) * 32.0f;
    return fract(sin(dot(p, float2(127.1f, 311.7f))) * 43758.5453f);
}

float vice_planet_cloud_noise(float2 p) {
    const float2 cell = floor(p);
    float2 f = fract(p);
    f = f * f * (3.0f - 2.0f * f);
    return mix(
        mix(vice_planet_cloud_hash(cell), vice_planet_cloud_hash(cell + float2(1.0f, 0.0f)), f.x),
        mix(vice_planet_cloud_hash(cell + float2(0.0f, 1.0f)), vice_planet_cloud_hash(cell + float2(1.0f, 1.0f)), f.x),
        f.y
    );
}

float vice_planet_analytic_cloud_transmittance(float3 view_dir, constant PlanetFieldFrame& frame) {
    const float coverage = clamp(frame.cloud_layer_parameters.x, 0.0f, 1.0f);
    if (coverage <= 0.001f || view_dir.y <= 0.02f) {
        return 1.0f;
    }
    const float height_above = max(frame.cloud_layer_parameters.z - frame.cloud_volume_parameters.w, 60.0f);
    const float dist = min(height_above / max(view_dir.y, 0.04f), 32000.0f);
    const float2 world_xz = frame.cloud_animation.zw + view_dir.xz * dist + frame.cloud_animation.xy;
    const float2 uv = world_xz * max(frame.cloud_layer_parameters.w, 0.00001f);
    const float fbm = 0.62f * vice_planet_cloud_noise(uv) + 0.38f * vice_planet_cloud_noise(uv * 2.07f + 7.3f);
    const float cloud_alpha = smoothstep(1.0f - coverage, 1.0f - coverage * 0.25f, fbm) *
        clamp(frame.cloud_layer_parameters.y, 0.0f, 1.0f) * smoothstep(0.02f, 0.16f, view_dir.y);
    return 1.0f - clamp(cloud_alpha, 0.0f, 1.0f);
}

fragment float4 vice_runtime_planets_fs(
    PlanetVertexOut input [[stage_in]],
    constant PlanetFieldFrame& frame [[buffer(0)]],
    texture2d<float> cloud_volume_texture [[texture(1)]]
) {
    const float sigma = 0.72f;
    const float r2 = dot(input.local_px, input.local_px);
    const float psf = exp(-0.5f * r2 / (sigma * sigma));
    if (psf <= 0.001f) {
        discard_fragment();
    }
    float cloud_transmittance = 1.0f;
    if (frame.cloud_volume_parameters.x >= 0.5f) {
        const uint2 coord = uint2(max(input.position.xy, float2(0.0f)));
        const float4 cloud = cloud_volume_texture.read(coord);
        cloud_transmittance = 1.0f - clamp(cloud.a, 0.0f, 1.0f);
    } else {
        cloud_transmittance = vice_planet_analytic_cloud_transmittance(normalize(input.world_dir), frame);
    }
    return float4(max(input.radiance * psf * cloud_transmittance, 0.0f), 0.0f);
}
)";

} // namespace vice::runtime::detail
