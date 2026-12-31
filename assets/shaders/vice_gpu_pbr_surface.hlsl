static const uint VICE_MAX_LIGHTS = 8;
static const uint VICE_SHADOW_CASCADE_COUNT = 4;
static const float VICE_SHADOW_TRANSITION_FRACTION = 0.10;
static const float VICE_PI = 3.14159265358979323846;
static const uint VICE_VIRTUAL_TEXTURE_FLAG = 0x80000000u;
static const uint VICE_VIRTUAL_TEXTURE_INDEX_MASK = 0x7fffffffu;
static const uint VICE_VIRTUAL_TEXTURE_TILE_EXTENT = 128u;
static const uint VICE_VIRTUAL_TABLE_WIDTH = 1024u;
static const uint VICE_RESOURCE_UNASSIGNED = 0xffffffffu;
static const uint VICE_MATERIAL_OPAQUE_FOLIAGE_FLAG = 0x100u;

struct ViceLight {
    float4 position_or_direction;
    float4 color_intensity;
    float4 parameters;
};

struct ViceGpuMaterialRecord {
    float4 base_color;
    float4 emissive_color;
    float metallic;
    float roughness;
    float normal_scale;
    float emissive_intensity;
    uint base_color_texture;
    uint normal_texture;
    uint orm_texture;
    uint emissive_texture;
    uint sampler_index;
    uint3 reserved;
};

cbuffer SceneFrame : register(b0, space0) {
    column_major float4x4 view_projection;
    float4 camera_position;
    float4 light_metadata;
    ViceLight lights[VICE_MAX_LIGHTS];
    column_major float4x4 shadow_view_projection;
    float4 shadow_metadata;
    column_major float4x4 shadow_view_projection_1;
    column_major float4x4 shadow_view_projection_2;
    column_major float4x4 shadow_view_projection_3;
    float4 shadow_cascade_splits;
    float4 shadow_camera_forward;
    float4 environment_metadata;
    float4 environment_secondary_metadata;
    float4 environment_tertiary_metadata;
    column_major float4x4 environment_probe_from_model_0;
    float4 environment_probe_half_extents_0;
    float4 environment_probe_rotation_0;
    column_major float4x4 environment_probe_from_model_1;
    float4 environment_probe_half_extents_1;
    float4 environment_probe_rotation_1;
    column_major float4x4 environment_probe_from_model_2;
    float4 environment_probe_half_extents_2;
    float4 environment_probe_rotation_2;
    column_major float4x4 atmosphere_camera_from_model;
    float4 atmosphere_sun_direction_intensity;
    float4 atmosphere_sun_color;
    float4 atmosphere_parameters;
    float4 atmosphere_secondary;
    float4 atmosphere_ground_albedo;
    float4 point_shadow_metadata_0;
    column_major float4x4 point_shadow_model_to_light_0;
    column_major float4x4 point_shadow_face_0_0;
    column_major float4x4 point_shadow_face_0_1;
    column_major float4x4 point_shadow_face_0_2;
    column_major float4x4 point_shadow_face_0_3;
    column_major float4x4 point_shadow_face_0_4;
    column_major float4x4 point_shadow_face_0_5;
    float4 point_shadow_metadata_1;
    column_major float4x4 point_shadow_model_to_light_1;
    column_major float4x4 point_shadow_face_1_0;
    column_major float4x4 point_shadow_face_1_1;
    column_major float4x4 point_shadow_face_1_2;
    column_major float4x4 point_shadow_face_1_3;
    column_major float4x4 point_shadow_face_1_4;
    column_major float4x4 point_shadow_face_1_5;
    float4 ambient_occlusion_metadata;
    float4 sun_shadow_parameters;
    float4 sun_shadow_quality_parameters;
    float4 cloud_shadow_parameters;
    float4 cloud_shadow_animation;
    float4 cloud_shadow_camera;
    float4 weather_layer_parameters[5];
    float4 weather_layer_shape[5];
    float4 weather_layer_origin[5];
    float4 weather_environment_parameters;
    float4 weather_planet_center;
};

struct ViceInstanceModel { column_major float4x4 transform; };
StructuredBuffer<ViceInstanceModel> scene_models : register(t0, space0);
StructuredBuffer<uint> visible_scene_instances : register(t1, space0);
StructuredBuffer<uint4> instance_materials : register(t2, space0);
StructuredBuffer<ViceGpuMaterialRecord> material_records : register(t3, space0);

Texture2D<float4> material_textures[] : register(t0, space1);
SamplerState material_samplers[] : register(s0, space1);

Texture2D<float> directional_shadow_map : register(t0, space2);
Texture2D<float> directional_shadow_map_1 : register(t1, space2);
Texture2D<float> directional_shadow_map_2 : register(t2, space2);
Texture2D<float> directional_shadow_map_3 : register(t3, space2);
Texture2D<float> point_shadow_map_0_0 : register(t4, space2);
Texture2D<float> point_shadow_map_0_1 : register(t5, space2);
Texture2D<float> point_shadow_map_0_2 : register(t6, space2);
Texture2D<float> point_shadow_map_0_3 : register(t7, space2);
Texture2D<float> point_shadow_map_0_4 : register(t8, space2);
Texture2D<float> point_shadow_map_0_5 : register(t9, space2);
Texture2D<float> point_shadow_map_1_0 : register(t10, space2);
Texture2D<float> point_shadow_map_1_1 : register(t11, space2);
Texture2D<float> point_shadow_map_1_2 : register(t12, space2);
Texture2D<float> point_shadow_map_1_3 : register(t13, space2);
Texture2D<float> point_shadow_map_1_4 : register(t14, space2);
Texture2D<float> point_shadow_map_1_5 : register(t15, space2);
Texture2D<float4> environment_irradiance_0 : register(t16, space2);
Texture2D<float4> environment_specular_0 : register(t17, space2);
Texture2D<float4> environment_brdf_0 : register(t18, space2);
Texture2D<float4> environment_irradiance_1 : register(t19, space2);
Texture2D<float4> environment_specular_1 : register(t20, space2);
Texture2D<float4> environment_brdf_1 : register(t21, space2);
Texture2D<float4> environment_irradiance_2 : register(t22, space2);
Texture2D<float4> environment_specular_2 : register(t23, space2);
Texture2D<float4> environment_brdf_2 : register(t24, space2);
Texture2D<float> ray_ambient_occlusion_visibility_texture : register(t25, space2);
Texture2D<float4> ray_reflection_radiance_texture : register(t26, space2);
Texture2D<float4> ray_diffuse_gi_radiance_texture : register(t27, space2);
Texture2D<float4> atmosphere_transmittance_lut : register(t34, space2);
Texture2D<float4> atmosphere_multiscatter_lut : register(t35, space2);
Texture2D<float4> scene_cloud_volume : register(t33, space2);
SamplerState shadow_sampler : register(s0, space2);
SamplerState environment_sampler : register(s1, space2);

RWStructuredBuffer<uint> virtual_texture_feedback : register(u0, space3);

struct VertexIn {
    float3 position : POSITION0;
    float3 color : COLOR0;
    float3 normal : NORMAL0;
    float2 uv : TEXCOORD0;
};

struct VertexOut {
    precise float4 position : SV_Position;
    float3 model_position : TEXCOORD0;
    float3 world_position : TEXCOORD1;
    float3 world_normal : TEXCOORD2;
    float3 color : COLOR0;
    float2 uv : TEXCOORD3;
    nointerpolation uint scene_instance_index : TEXCOORD4;
};

VertexOut vice_gpu_pbr_vs(VertexIn input, uint instance_id : SV_InstanceID) {
    VertexOut output;
    const uint scene_instance_index = visible_scene_instances[instance_id];
    const float4x4 model = scene_models[scene_instance_index].transform;
    const float4 world_position = mul(model, float4(input.position, 1.0));
    output.position = mul(view_projection, world_position);
    output.model_position = input.position;
    output.world_position = world_position.xyz;
    // Normals need the inverse transpose for nonuniformly scaled instances.
    // The determinant magnitude cancels when normalizing the cofactor result.
    const float3 a = float3(model[0][0], model[1][0], model[2][0]);
    const float3 b = float3(model[0][1], model[1][1], model[2][1]);
    const float3 c = float3(model[0][2], model[1][2], model[2][2]);
    const float3 u = cross(b, c);
    const float3 v = cross(c, a);
    const float3 w = cross(a, b);
    const float3 cofactor_normal = u * input.normal.x + v * input.normal.y + w * input.normal.z;
    output.world_normal = normalize(cofactor_normal * (dot(a, u) < 0.0 ? -1.0 : 1.0));
    output.color = input.color;
    output.uv = input.uv;
    output.scene_instance_index = scene_instance_index;
    return output;
}

uint vice_virtual_word(uint table_texture_index, uint word_index) {
    const uint2 coordinate = uint2(
        word_index % VICE_VIRTUAL_TABLE_WIDTH,
        word_index / VICE_VIRTUAL_TABLE_WIDTH
    );
    const float4 encoded = material_textures[
        NonUniformResourceIndex(table_texture_index)
    ].Load(int3(coordinate, 0));
    const uint4 bytes = (uint4)round(saturate(encoded) * 255.0);
    return bytes.x | (bytes.y << 8u) | (bytes.z << 16u) | (bytes.w << 24u);
}

uint4 vice_virtual_record(uint table_texture_index, uint record_index) {
    const uint first_word = record_index * 4u;
    return uint4(
        vice_virtual_word(table_texture_index, first_word + 0u),
        vice_virtual_word(table_texture_index, first_word + 1u),
        vice_virtual_word(table_texture_index, first_word + 2u),
        vice_virtual_word(table_texture_index, first_word + 3u)
    );
}


float4 vice_virtual_read_tile(uint slot, uint2 local_texel) {
    return material_textures[NonUniformResourceIndex(slot)].Load(int3(local_texel, 0));
}

void vice_virtual_mark_demand(uint page_index) {
    uint previous;
    InterlockedOr(virtual_texture_feedback[page_index], 1u, previous);
}

// VICE_VIRTUAL_SAMPLER_BEGIN: resource-independent address and filtering code.
uint vice_next_mip_extent(uint extent) {
    return extent > 1u ? (extent + 1u) / 2u : 1u;
}

uint2 vice_virtual_mip_extent(uint width, uint height, uint mip_level) {
    uint2 extent = uint2(width, height);
    for (uint mip = 0u; mip < mip_level; ++mip) {
        extent.x = vice_next_mip_extent(extent.x);
        extent.y = vice_next_mip_extent(extent.y);
    }
    return extent;
}

// Return the exact level extent and the level's first page-table record once
// per bilinear footprint. Stored mip extents round up for odd dimensions.
uint vice_virtual_mip_layout(uint4 descriptor, uint mip_level, out uint2 extent) {
    uint base = descriptor.w;
    extent = descriptor.xy;
    for (uint mip = 0u; mip < mip_level; ++mip) {
        const uint2 tiles = (extent + VICE_VIRTUAL_TEXTURE_TILE_EXTENT - 1u) /
                            VICE_VIRTUAL_TEXTURE_TILE_EXTENT;
        base += tiles.x * tiles.y;
        extent = uint2(vice_next_mip_extent(extent.x), vice_next_mip_extent(extent.y));
    }
    return base;
}

uint vice_wrap_virtual_texel(int coordinate, uint extent) {
    const int signed_extent = (int)extent;
    int wrapped = coordinate % signed_extent;
    if (wrapped < 0) wrapped += signed_extent;
    return (uint)wrapped;
}

uint4 vice_virtual_lookup_page(uint page_table_texture, uint desired_mip, uint page_index) {
    const uint4 page = vice_virtual_record(page_table_texture, page_index);
    if (page.y > desired_mip) {
        vice_virtual_mark_demand(page_index);
    }
    return page;
}

float4 vice_load_virtual_page_texel(uint4 page, uint2 wrapped_texel,
                                    uint2 desired_extent, uint2 resolved_extent) {
    const float2 normalized_center =
        (float2(wrapped_texel) + 0.5) / float2(desired_extent);
    const uint2 resolved_texel = min(
        (uint2)floor(normalized_center * float2(resolved_extent)),
        resolved_extent - 1u
    );
    const uint2 resolved_origin = page.zw * VICE_VIRTUAL_TEXTURE_TILE_EXTENT;
    const uint2 local_texel = resolved_texel - resolved_origin;
    return vice_virtual_read_tile(page.x, local_texel);
}

float4 vice_sample_virtual_mip(uint4 descriptor, uint page_table_texture,
                               uint desired_mip, float2 uv, bool linear_filter) {
    uint2 extent;
    const uint base = vice_virtual_mip_layout(descriptor, desired_mip, extent);
    const uint columns = (extent.x + VICE_VIRTUAL_TEXTURE_TILE_EXTENT - 1u) /
                         VICE_VIRTUAL_TEXTURE_TILE_EXTENT;
    const float2 pos = uv * float2(extent) - 0.5;
    const int2 first = linear_filter ? (int2)floor(pos) : (int2)floor(pos + 0.5);
    const uint2 lo = uint2(vice_wrap_virtual_texel(first.x, extent.x),
                           vice_wrap_virtual_texel(first.y, extent.y));
    const uint2 tile0 = lo / VICE_VIRTUAL_TEXTURE_TILE_EXTENT;
    const uint4 p00 = vice_virtual_lookup_page(page_table_texture, desired_mip,
                                               base + tile0.y * columns + tile0.x);
    const uint2 ext00 = p00.y == desired_mip ? extent : vice_virtual_mip_extent(descriptor.x, descriptor.y, p00.y);
    const float4 a = vice_load_virtual_page_texel(p00, lo, extent, ext00);
    if (!linear_filter) return a;

    // Resolve each distinct page in the four-tap footprint once. Check the
    // endpoints *after* wrapping: a border tap can wrap even inside one tile.
    const uint2 hi = uint2(vice_wrap_virtual_texel(first.x + 1, extent.x),
                           vice_wrap_virtual_texel(first.y + 1, extent.y));
    const uint2 tile1 = hi / VICE_VIRTUAL_TEXTURE_TILE_EXTENT;
    const bool cross_x = tile0.x != tile1.x;
    const bool cross_y = tile0.y != tile1.y;
    uint4 p10 = p00, p01 = p00, p11;
    [branch] if (cross_x) p10 = vice_virtual_lookup_page(page_table_texture, desired_mip,
                                                         base + tile0.y * columns + tile1.x);
    [branch] if (cross_y) p01 = vice_virtual_lookup_page(page_table_texture, desired_mip,
                                                         base + tile1.y * columns + tile0.x);
    [branch] if (cross_x && cross_y) {
        p11 = vice_virtual_lookup_page(page_table_texture, desired_mip, base + tile1.y * columns + tile1.x);
    } else {
        p11 = cross_x ? p10 : p01;
    }
    const uint2 ext10 = p10.y == p00.y ? ext00 : vice_virtual_mip_extent(descriptor.x, descriptor.y, p10.y);
    const uint2 ext01 = p01.y == p00.y ? ext00 : vice_virtual_mip_extent(descriptor.x, descriptor.y, p01.y);
    const uint2 ext11 = p11.y == p00.y ? ext00 : vice_virtual_mip_extent(descriptor.x, descriptor.y, p11.y);
    const float4 b = vice_load_virtual_page_texel(p10, uint2(hi.x, lo.y), extent, ext10);
    const float4 c = vice_load_virtual_page_texel(p01, uint2(lo.x, hi.y), extent, ext01);
    const float4 d = vice_load_virtual_page_texel(p11, hi, extent, ext11);
    const float2 blend = frac(pos);
    return lerp(lerp(a, b, blend.x), lerp(c, d, blend.x), blend.y);
}

// VICE_VIRTUAL_SAMPLER_END

float4 vice_sample_material_texture(
    uint encoded_texture_index,
    uint sampler_index,
    uint descriptor_table_texture,
    uint page_table_texture,
    uint virtual_sampler,
    float2 uv,
    float2 uv_dx,
    float2 uv_dy
) {
    if (encoded_texture_index == VICE_RESOURCE_UNASSIGNED ||
        (encoded_texture_index & VICE_VIRTUAL_TEXTURE_FLAG) == 0u) {
        return material_textures[
            NonUniformResourceIndex(encoded_texture_index)
        ].SampleGrad(
            material_samplers[NonUniformResourceIndex(sampler_index)],
            uv,
            uv_dx,
            uv_dy
        );
    }

    const uint virtual_texture_index =
        encoded_texture_index & VICE_VIRTUAL_TEXTURE_INDEX_MASK;
    const uint4 descriptor = vice_virtual_record(
        descriptor_table_texture, virtual_texture_index
    );
    const float2 base_extent = float2(descriptor.xy);
    const float rho = max(
        length(uv_dx * base_extent),
        length(uv_dy * base_extent)
    );
    const float lod = max(log2(max(rho, 1.0)), 0.0);
    uv = frac(uv);
    const bool linear_filter = (virtual_sampler & (rho > 1.0 ? 1u : 2u)) != 0u;
    const float mip = min(lod, float(descriptor.z - 1u));
    if ((virtual_sampler & 4u) == 0u) {
        return vice_sample_virtual_mip(descriptor, page_table_texture, (uint)floor(mip + 0.5),
                                       uv, linear_filter);
    }
    const uint lower = (uint)floor(mip);
    const float4 lower_sample = vice_sample_virtual_mip(
        descriptor, page_table_texture, lower, uv, linear_filter
    );
    if (frac(mip) == 0.0) return lower_sample;
    const float4 upper = vice_sample_virtual_mip(
        descriptor, page_table_texture, lower + 1u, uv, linear_filter
    );
    return lerp(lower_sample, upper, frac(mip));
}
float distribution_ggx(float3 normal, float3 half_vector, float alpha) {
    const float normal_half = saturate(dot(normal, half_vector));
    const float cosine_squared = normal_half * normal_half;
    const float denominator = (1.0 - cosine_squared) + (alpha * alpha) * cosine_squared;
    const float peak = alpha / max(denominator, 1e-8);
    return (peak * peak) / VICE_PI;
}

// Height-correlated Smith GGX visibility includes the BRDF denominator.
float visibility_smith_ggx(float normal_view, float normal_light, float alpha) {
    const float alpha_squared = alpha * alpha;
    const float view_term = normal_light * sqrt(lerp(normal_view * normal_view, 1.0, alpha_squared));
    const float light_term = normal_view * sqrt(lerp(normal_light * normal_light, 1.0, alpha_squared));
    return 0.5 / max(view_term + light_term, 1e-5);
}

float3 fresnel_schlick(float cosine, float3 f0) {
    return f0 + (1.0 - f0) * pow(1.0 - saturate(cosine), 5.0);
}

float3 vice_rotate_quaternion(float3 value, float4 rotation) {
    return value + 2.0 * cross(rotation.xyz, cross(rotation.xyz, value) + rotation.w * value);
}

float2 vice_environment_uv(float3 direction, float rotation_radians) {
    direction = normalize(direction);
    const float longitude = atan2(direction.z, direction.x) + rotation_radians;
    const float latitude = acos(clamp(direction.y, -1.0, 1.0));
    return float2(frac(longitude / (2.0 * VICE_PI) + 0.5), latitude / VICE_PI);
}

// In-scattered light only. The separate sky pass adds the unscattered solar disk
// to the background; including it here would paint the disk on foreground geometry.
float3 vice_aerial_radiance(float3 view_direction) {
    view_direction = normalize(view_direction);
    const float3 sun_direction = normalize(atmosphere_sun_direction_intensity.xyz);
    const float sun_intensity = max(atmosphere_sun_direction_intensity.w, 0.0);
    const float3 sun_color = max(atmosphere_sun_color.rgb, 0.0);
    const float rayleigh_strength = max(atmosphere_parameters.x, 0.0);
    const float mie_strength = max(atmosphere_parameters.y, 0.0);
    const float g = clamp(atmosphere_parameters.z, 0.0, 0.98);
    const float horizon_falloff = max(atmosphere_secondary.y, 0.01);
    const float mu = clamp(dot(view_direction, sun_direction), -1.0, 1.0);
    const float rayleigh_phase = (3.0 / (16.0 * VICE_PI)) * (1.0 + mu * mu);
    const float mie_denominator = max(1.0 + g * g - 2.0 * g * mu, 0.0001);
    const float mie_phase = ((1.0 - g * g) / (4.0 * VICE_PI)) / pow(mie_denominator, 1.5);
    const float altitude = max(view_direction.y, 0.0);
    const float air_mass = 1.0 / max(0.10 + altitude * 0.90, 0.10);
    const float3 beta_rayleigh = float3(0.0058, 0.0135, 0.0331) * rayleigh_strength;
    const float3 beta_mie = float3(0.021, 0.021, 0.021) * mie_strength;
    const float3 extinction = exp(-(beta_rayleigh + beta_mie) * air_mass * 1.35);
    float3 sky = sun_color * sun_intensity *
        (beta_rayleigh * rayleigh_phase + beta_mie * mie_phase) * air_mass * 24.0;
    sky *= 0.35 + 0.65 * (1.0 - extinction);
    const float horizon = exp(-altitude / horizon_falloff);
    sky += sun_color * sun_intensity * horizon * float3(0.018, 0.011, 0.006);
    const float sun_glow = pow(saturate(mu), 8.0) * mie_strength;
    sky += sun_color * sun_intensity * sun_glow * float3(0.045, 0.028, 0.012);
    const float solar_horizon_visibility = smoothstep(-0.12, 0.04, sun_direction.y);
    sky *= solar_horizon_visibility;
    const float sun_height = saturate(sun_direction.y * 0.5 + 0.5);
    const float sun_scale = saturate(sun_intensity / 4.2);
    const float3 ground = max(atmosphere_ground_albedo.rgb, 0.0) *
        sun_color * (0.12 * sun_scale + sun_intensity * 0.07 * sun_height) * solar_horizon_visibility;
    return max(lerp(ground, sky, smoothstep(-0.08, 0.025, view_direction.y)), 0.0);
}

float vice_height_fog_optical_depth(float camera_height, float surface_height, float distance) {
    const float density = max(atmosphere_parameters.w, 0.0);
    if (density <= 0.0 || distance <= 0.0001) return 0.0;
    const float falloff = atmosphere_ground_albedo.w;
    if (falloff <= 0.000001) return density * distance;
    const float camera_relative_height = camera_height - atmosphere_sun_color.w;
    const float scaled = falloff * (surface_height - camera_height);
    if (abs(scaled) < 0.0001) return density * exp(-falloff * camera_relative_height) * distance;
    return density * exp(-falloff * camera_relative_height) * (1.0 - exp(-scaled)) / scaled * distance;
}

float3 vice_pbr_atmosphere_lut_sample(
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

// Camera-relative spherical-atmosphere transport for opaque scene surfaces.
// This analytic per-pixel path shares the terrain LUT's Rayleigh/Mie/ozone
// coefficients and uses the local radial up vector at both segment endpoints.
void vice_planetary_opaque_aerial_transport(
    float3 camera_relative,
    float distance_to_camera,
    out float3 transmittance,
    out float3 in_scattering
) {
    const float radius = max(weather_environment_parameters.w, 100000.0);
    const float camera_radius = length(weather_planet_center.xyz);
    const float camera_altitude = max(camera_radius - radius, 0.0);
    const float3 point_from_centre = camera_relative - weather_planet_center.xyz;
    const float point_altitude = max(length(point_from_centre) - radius, 0.0);
    const float3 ray = normalize(camera_relative);
    const float3 camera_up = normalize(-weather_planet_center.xyz);
    const float3 local_up = normalize(point_from_centre);
    const float3 sun_direction = normalize(atmosphere_sun_direction_intensity.xyz);
    const float turbidity = clamp((1.0 + 7.0 * saturate(weather_environment_parameters.y)) / 2.0, 0.25, 8.0);
    if (cloud_shadow_camera.w >= 0.5) {
        const float3 from_camera = vice_pbr_atmosphere_lut_sample(
            atmosphere_transmittance_lut, camera_altitude, dot(ray, camera_up));
        const float3 to_point = vice_pbr_atmosphere_lut_sample(
            atmosphere_transmittance_lut, point_altitude, dot(ray, local_up));
        transmittance = saturate(from_camera / max(to_point, 0.0001));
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
        const float3 scattering = (beta_rayleigh * rayleigh_phase + beta_mie * mie_phase) /
            max(extinction, float3(1.0e-8, 1.0e-8, 1.0e-8));
        const float solar_visibility = smoothstep(-0.06, 0.025, dot(sun_direction, local_up));
        const float3 multiple = vice_pbr_atmosphere_lut_sample(
            atmosphere_multiscatter_lut, camera_altitude, dot(sun_direction, camera_up));
        in_scattering =
            scattering * max(atmosphere_sun_color.rgb, 0.0) *
                max(atmosphere_sun_direction_intensity.w, 0.0) *
                (1.0 - transmittance) * solar_visibility +
            multiple * max(atmosphere_sun_color.rgb, 0.0) *
                (1.0 - transmittance) * max(atmosphere_sun_direction_intensity.w, 0.0) * solar_visibility;
    } else {
        const float mean_altitude = max(0.5 * (camera_altitude + point_altitude), 0.0);
        const float rayleigh_density = exp(-mean_altitude / 8500.0);
        const float mie_density = exp(-mean_altitude / 1200.0) * turbidity;
        const float ozone_delta = (mean_altitude - 25000.0) / 15000.0;
        const float ozone_density = exp(-0.5 * ozone_delta * ozone_delta);
        const float3 beta_rayleigh = float3(5.8e-6, 1.35e-5, 3.31e-5) * rayleigh_density;
        const float3 beta_mie = float3(2.1e-5, 2.1e-5, 2.1e-5) * mie_density;
        const float3 beta_ozone = float3(0.72, 1.0, 0.18) * (6.5e-7 * ozone_density);
        const float3 extinction = beta_rayleigh + beta_mie + beta_ozone;
        transmittance = exp(-min(extinction * distance_to_camera, 80.0));
        const float mu = clamp(dot(ray, sun_direction), -1.0, 1.0);
        const float rayleigh_phase = (3.0 / (16.0 * VICE_PI)) * (1.0 + mu * mu);
        const float mie_g = 0.76;
        const float mie_denominator = max(1.0 + mie_g * mie_g - 2.0 * mie_g * mu, 0.0001);
        const float mie_phase = ((1.0 - mie_g * mie_g) / (4.0 * VICE_PI)) /
            pow(mie_denominator, 1.5);
        const float3 scattering = beta_rayleigh * rayleigh_phase + beta_mie * mie_phase;
        const float solar_visibility = smoothstep(-0.06, 0.025, dot(sun_direction, local_up));
        const float3 source = max(atmosphere_sun_color.rgb, 0.0) *
            max(atmosphere_sun_direction_intensity.w, 0.0) * scattering /
            max(extinction, float3(1.0e-8, 1.0e-8, 1.0e-8));
        in_scattering = source * (1.0 - transmittance) * solar_visibility;
    }
}

float vice_specular_occlusion(float visibility, float normal_view, float roughness) {
    return saturate(
        pow(max(normal_view + visibility, 0.0), exp2(-16.0 * roughness - 1.0)) - 1.0 + visibility
    );
}

float3 vice_box_project_direction(
    float3 model_position,
    float3 world_direction,
    column_major float4x4 probe_from_model,
    float4 half_extents_enabled,
    float4 probe_rotation
) {
    world_direction = normalize(world_direction);
    if (half_extents_enabled.w < 0.5) return world_direction;
    const float3 half_extents = half_extents_enabled.xyz;
    if (any(half_extents <= 0.0)) return world_direction;
    const float3 local_position = mul(probe_from_model, float4(model_position, 1.0)).xyz;
    if (any(abs(local_position) > half_extents + 0.001)) return world_direction;
    const float4 inverse_rotation = float4(-probe_rotation.xyz, probe_rotation.w);
    const float3 local_direction = normalize(vice_rotate_quaternion(world_direction, inverse_rotation));
    const float3 direction_sign = lerp(float3(-1.0, -1.0, -1.0), float3(1.0, 1.0, 1.0), step(0.0, local_direction));
    const float3 safe_direction = direction_sign * max(abs(local_direction), float3(0.00001, 0.00001, 0.00001));
    const float3 first = (-half_extents - local_position) / safe_direction;
    const float3 second = (half_extents - local_position) / safe_direction;
    const float3 far_distance = max(first, second);
    const float distance = min(far_distance.x, min(far_distance.y, far_distance.z));
    if (distance <= 0.0 || distance > 1000000.0) return world_direction;
    const float3 local_hit = local_position + local_direction * distance;
    if (dot(local_hit, local_hit) <= 0.0000001) return world_direction;
    return normalize(vice_rotate_quaternion(normalize(local_hit), probe_rotation));
}

float4x4 directional_shadow_matrix(uint cascade_index) {
    if (cascade_index == 0) return shadow_view_projection;
    if (cascade_index == 1) return shadow_view_projection_1;
    if (cascade_index == 2) return shadow_view_projection_2;
    return shadow_view_projection_3;
}

float directional_shadow_depth(uint cascade_index, float2 uv) {
    if (cascade_index == 0) return directional_shadow_map.Sample(shadow_sampler, uv);
    if (cascade_index == 1) return directional_shadow_map_1.Sample(shadow_sampler, uv);
    if (cascade_index == 2) return directional_shadow_map_2.Sample(shadow_sampler, uv);
    return directional_shadow_map_3.Sample(shadow_sampler, uv);
}

uint directional_shadow_cascade(float world_depth) {
    if (world_depth <= shadow_cascade_splits.x) return 0;
    if (world_depth <= shadow_cascade_splits.y) return 1;
    if (world_depth <= shadow_cascade_splits.z) return 2;
    return 3;
}

float directional_shadow_split(uint cascade_index) {
    if (cascade_index == 0) return shadow_cascade_splits.x;
    if (cascade_index == 1) return shadow_cascade_splits.y;
    if (cascade_index == 2) return shadow_cascade_splits.z;
    return shadow_cascade_splits.w;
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
float vice_weather_cloud_shadow_visibility(float3 world_position) {
    const float sun_length = length(atmosphere_sun_direction_intensity.xyz);
    if (!(sun_length > 0.000001)) return 1.0;
    const float3 sun_direction = atmosphere_sun_direction_intensity.xyz / sun_length;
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

float vice_cloud_shadow_visibility(float3 world_position) {
    if (cloud_shadow_camera.z >= 0.5) {
        return vice_weather_cloud_shadow_visibility(world_position);
    }
    if (cloud_shadow_camera.y < 0.5 || cloud_shadow_parameters.y <= 0.001) return 1.0;
    const float sun_length = length(atmosphere_sun_direction_intensity.xyz);
    if (!(sun_length > 0.000001)) return 1.0;
    const float3 sun_direction = atmosphere_sun_direction_intensity.xyz / sun_length;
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

float directional_shadow_cascade_visibility(
    uint cascade_index,
    float3 world_position,
    float3 world_normal
) {
    const float4x4 shadow_matrix = directional_shadow_matrix(cascade_index);
    const float4 shadow_position = mul(shadow_matrix, float4(world_position, 1.0));
    if (abs(shadow_position.w) < 0.000001) return 1.0;

    const float3 projected = shadow_position.xyz / shadow_position.w;
    if (projected.z < 0.0 || projected.z > 1.0) return 1.0;

    const float2 uv = float2(
        projected.x * 0.5 + 0.5,
        projected.y * -0.5 + 0.5
    );
    if (uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0) return 1.0;

    // Compare each tap on the receiver plane. A fixed normalized bias across
    // wide cascades can shift contact shadows by several tenths of a metre.
    const float3 depth_axis = shadow_matrix[2].xyz;
    const float depth_per_metre = length(depth_axis);
    const float3 normal = normalize(world_normal);
    const float n_depth = dot(normal, depth_axis / depth_per_metre);
    const float safe_depth = n_depth < 0.0 ? min(n_depth, -.25) : max(n_depth, .25);
    const float3 x_axis = shadow_matrix[0].xyz;
    const float3 y_axis = shadow_matrix[1].xyz;
    const float2 depth_per_uv = (-2.0 * depth_per_metre / safe_depth) *
        float2(dot(normal, x_axis) / dot(x_axis, x_axis),
              -dot(normal, y_axis) / dot(y_axis, y_axis));
    const float texel = shadow_metadata.z * (1.0 + .25 * cascade_index);
    const float texel_metres = 2.0 * shadow_metadata.z / length(x_axis);
    const float bias = depth_per_metre * max(.006, .42 * texel_metres);
    float visibility = 0.0;
    [unroll]
    for (int y = -1; y <= 1; ++y) {
        [unroll]
        for (int x = -1; x <= 1; ++x) {
            const float2 offset = float2((float)x, (float)y) * texel;
            const float pixel_size = shadow_metadata.z;
            const float2 tap = clamp((floor((uv + offset) / pixel_size) + .5) * pixel_size,
                                     .5 * pixel_size, 1.0 - .5 * pixel_size);
            const float stored_depth = directional_shadow_depth(cascade_index, tap);
            const float compare_depth = projected.z + dot(depth_per_uv, tap - uv) - bias;
            visibility += compare_depth <= stored_depth ? 1.0 : 0.0;
        }
    }
    return visibility / 9.0;
}

float directional_shadow_cascade_visibility_contact(uint cascade_index, float3 world_position, float3 world_normal) {
    const float4x4 shadow_matrix = directional_shadow_matrix(cascade_index);
    const float4 shadow_position = mul(shadow_matrix, float4(world_position, 1.0));
    if (abs(shadow_position.w) < 0.000001) return 1.0;
    const float3 projected = shadow_position.xyz / shadow_position.w;
    if (projected.z < 0.0 || projected.z > 1.0) return 1.0;
    const float2 uv = float2(projected.x * 0.5 + 0.5, projected.y * -0.5 + 0.5);
    if (uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0) return 1.0;
    const float3 depth_axis = shadow_matrix[2].xyz;
    const float depth_per_metre = max(length(depth_axis), 0.000001);
    const float3 normal = normalize(world_normal);
    const float n_depth = dot(normal, depth_axis / depth_per_metre);
    const float safe_depth = n_depth < 0.0 ? min(n_depth, -.25) : max(n_depth, .25);
    const float3 x_axis = shadow_matrix[0].xyz;
    const float3 y_axis = shadow_matrix[1].xyz;
    const float2 depth_per_uv = (-2.0 * depth_per_metre / safe_depth) *
        float2(dot(normal, x_axis) / max(dot(x_axis, x_axis), 0.000001),
              -dot(normal, y_axis) / max(dot(y_axis, y_axis), 0.000001));
    const float texel = shadow_metadata.z * (1.0 + .25 * cascade_index);
    const float texel_metres = 2.0 * shadow_metadata.z / max(length(x_axis), 0.000001);
    const float bias = depth_per_metre * max(.006, .42 * texel_metres);
    const uint blocker_samples = clamp((uint)round(sun_shadow_parameters.w), 1u, 12u);
    const float shadow_texel = max(shadow_metadata.z, 0.0000001);
    const float search_radius = max(max(sun_shadow_parameters.y, 0.5),
        sun_shadow_parameters.z) * shadow_texel;
    float blocker_depth_sum = 0.0;
    uint blocker_count = 0u;
    [loop]
    for (uint sample_index = 0u; sample_index < blocker_samples; ++sample_index) {
        const float angle = (float(sample_index) + 0.5) * 2.39996323;
        const float radius = sqrt((float(sample_index) + 0.5) /
            float(blocker_samples)) * search_radius;
        const float2 tap = clamp(uv + float2(cos(angle), sin(angle)) * radius,
            .5 * shadow_metadata.z, 1.0 - .5 * shadow_metadata.z);
        const float compare_depth = projected.z + dot(depth_per_uv, tap - uv) - bias;
        const float stored_depth = directional_shadow_depth(cascade_index, tap);
        if (compare_depth > stored_depth) {
            blocker_depth_sum += stored_depth - dot(depth_per_uv, tap - uv);
            ++blocker_count;
        }
    }
    if (blocker_count == 0u) return 1.0;

    const float average_blocker_depth = blocker_depth_sum / float(blocker_count);
    const float blocker_receiver_distance = max(
        (projected.z - average_blocker_depth - bias) / depth_per_metre, 0.0
    );
    const float physical_penumbra_metres = blocker_receiver_distance *
        tan(clamp(sun_shadow_parameters.x, 0.00001, 0.2));
    const float penumbra_texels = clamp(
        physical_penumbra_metres / max(texel_metres, 0.00001),
        0.2,
        max(sun_shadow_parameters.z, 0.2)
    );
    const float filter_radius = penumbra_texels * shadow_texel;
    const uint filter_samples = clamp((uint)round(sun_shadow_quality_parameters.x), 4u, 16u);
    float visibility = 0.0;
    [loop]
    for (uint sample_index = 0u; sample_index < filter_samples; ++sample_index) {
        const float angle = (float(sample_index) + 0.5) * 2.39996323;
        const float radius = sqrt((float(sample_index) + 0.5) /
            float(filter_samples)) * filter_radius;
        const float2 tap = clamp(uv + float2(cos(angle), sin(angle)) * radius,
            .5 * shadow_metadata.z, 1.0 - .5 * shadow_metadata.z);
        const float stored_depth = directional_shadow_depth(cascade_index, tap);
        const float compare_depth = projected.z + dot(depth_per_uv, tap - uv) - bias;
        visibility += compare_depth <= stored_depth ? 1.0 : 0.0;
    }
    return visibility / float(filter_samples);
}

float directional_shadow_visibility(float3 world_position, float3 world_normal) {
    if (shadow_metadata.x < 0.5) return 1.0;
    const float world_depth = max(dot(world_position - camera_position.xyz, shadow_camera_forward.xyz), 0.0);
    if (world_depth > shadow_cascade_splits.w) return 1.0;
    const uint cascade_index = directional_shadow_cascade(world_depth);
    const float primary_visibility = sun_shadow_quality_parameters.y > 0.5
        ? directional_shadow_cascade_visibility_contact(cascade_index, world_position, world_normal)
        : directional_shadow_cascade_visibility(cascade_index, world_position, world_normal);
    if (cascade_index + 1 >= VICE_SHADOW_CASCADE_COUNT) return primary_visibility;
    const float split_far = directional_shadow_split(cascade_index);
    const float split_near = cascade_index == 0 ? 0.0 : directional_shadow_split(cascade_index - 1);
    const float transition_width = max((split_far - split_near) * VICE_SHADOW_TRANSITION_FRACTION, 0.0001);
    const float blend = saturate((world_depth - (split_far - transition_width)) / transition_width);
    if (blend <= 0.0) return primary_visibility;
    const float secondary_visibility = sun_shadow_quality_parameters.y > 0.5
        ? directional_shadow_cascade_visibility_contact(cascade_index + 1, world_position, world_normal)
        : directional_shadow_cascade_visibility(cascade_index + 1, world_position, world_normal);
    return lerp(primary_visibility, secondary_visibility, blend);
}

uint point_shadow_face(float3 relative_position) {
    const float3 axis = abs(relative_position);
    if (axis.x >= axis.y && axis.x >= axis.z) return relative_position.x >= 0.0 ? 0 : 1;
    if (axis.y >= axis.z) return relative_position.y >= 0.0 ? 2 : 3;
    return relative_position.z >= 0.0 ? 4 : 5;
}

float4 point_shadow_position(uint slot, uint face, float3 relative_position) {
    const float4 position = float4(relative_position, 1.0);
    if (slot == 0) {
        if (face == 0) return mul(point_shadow_face_0_0, position);
        if (face == 1) return mul(point_shadow_face_0_1, position);
        if (face == 2) return mul(point_shadow_face_0_2, position);
        if (face == 3) return mul(point_shadow_face_0_3, position);
        if (face == 4) return mul(point_shadow_face_0_4, position);
        return mul(point_shadow_face_0_5, position);
    }
    if (face == 0) return mul(point_shadow_face_1_0, position);
    if (face == 1) return mul(point_shadow_face_1_1, position);
    if (face == 2) return mul(point_shadow_face_1_2, position);
    if (face == 3) return mul(point_shadow_face_1_3, position);
    if (face == 4) return mul(point_shadow_face_1_4, position);
    return mul(point_shadow_face_1_5, position);
}

float point_shadow_depth(uint slot, uint face, float2 uv) {
    if (slot == 0) {
        if (face == 0) return point_shadow_map_0_0.Sample(shadow_sampler, uv);
        if (face == 1) return point_shadow_map_0_1.Sample(shadow_sampler, uv);
        if (face == 2) return point_shadow_map_0_2.Sample(shadow_sampler, uv);
        if (face == 3) return point_shadow_map_0_3.Sample(shadow_sampler, uv);
        if (face == 4) return point_shadow_map_0_4.Sample(shadow_sampler, uv);
        return point_shadow_map_0_5.Sample(shadow_sampler, uv);
    }
    if (face == 0) return point_shadow_map_1_0.Sample(shadow_sampler, uv);
    if (face == 1) return point_shadow_map_1_1.Sample(shadow_sampler, uv);
    if (face == 2) return point_shadow_map_1_2.Sample(shadow_sampler, uv);
    if (face == 3) return point_shadow_map_1_3.Sample(shadow_sampler, uv);
    if (face == 4) return point_shadow_map_1_4.Sample(shadow_sampler, uv);
    return point_shadow_map_1_5.Sample(shadow_sampler, uv);
}

#if defined(VICE_NEUTRAL_POINT_PCF_DISPATCH9)
// API-neutral backup: bind the same selected depth face only once. Every
// stock Sample coordinate, original nearest/clamp sampler and <= stays intact.
float candidate_point_filter(Texture2D<float> map, float2 uv, float texel, float depth) {
    float visibility = 0.0;
    [unroll]
    for (int y = -1; y <= 1; ++y) {
        [unroll]
        for (int x = -1; x <= 1; ++x) {
            const float stored_depth = map.Sample(shadow_sampler, uv + float2((float)x, (float)y) * texel);
            visibility += depth <= stored_depth ? 1.0 : 0.0;
        }
    }
    return visibility / 9.0;
}
float point_shadow_candidate_dispatch(uint slot, uint face, float2 uv, float texel, float compare_depth) {
    if (slot == 0) {
        if (face == 0) return candidate_point_filter(point_shadow_map_0_0, uv, texel, compare_depth);
        if (face == 1) return candidate_point_filter(point_shadow_map_0_1, uv, texel, compare_depth);
        if (face == 2) return candidate_point_filter(point_shadow_map_0_2, uv, texel, compare_depth);
        if (face == 3) return candidate_point_filter(point_shadow_map_0_3, uv, texel, compare_depth);
        if (face == 4) return candidate_point_filter(point_shadow_map_0_4, uv, texel, compare_depth);
        return candidate_point_filter(point_shadow_map_0_5, uv, texel, compare_depth);
    }
    if (face == 0) return candidate_point_filter(point_shadow_map_1_0, uv, texel, compare_depth);
    if (face == 1) return candidate_point_filter(point_shadow_map_1_1, uv, texel, compare_depth);
    if (face == 2) return candidate_point_filter(point_shadow_map_1_2, uv, texel, compare_depth);
    if (face == 3) return candidate_point_filter(point_shadow_map_1_3, uv, texel, compare_depth);
    if (face == 4) return candidate_point_filter(point_shadow_map_1_4, uv, texel, compare_depth);
    return candidate_point_filter(point_shadow_map_1_5, uv, texel, compare_depth);
}
#endif

float4 point_shadow_metadata(uint slot) {
    return slot == 0 ? point_shadow_metadata_0 : point_shadow_metadata_1;
}

float3 point_shadow_relative_position(uint slot, float3 world_position) {
    const float4 metadata = point_shadow_metadata(slot);
    const uint light_index = (uint)metadata.y;
    return world_position - lights[light_index].position_or_direction.xyz;
}

float point_shadow_visibility(uint slot, float3 world_position) {
    const float4 metadata = point_shadow_metadata(slot);
    if (metadata.x < 0.5 || metadata.z <= 0.0) return 1.0;
    const float3 relative_position = point_shadow_relative_position(slot, world_position);
    const float distance_to_light = length(relative_position);
    if (distance_to_light <= 0.0001 || distance_to_light >= metadata.z) return 1.0;
    const uint face = point_shadow_face(relative_position);
    const float4 shadow_position = point_shadow_position(slot, face, relative_position);
    if (abs(shadow_position.w) < 0.000001) return 1.0;
    const float3 projected = shadow_position.xyz / shadow_position.w;
    if (projected.z < 0.0 || projected.z > 1.0) return 1.0;
    const float2 uv = float2(projected.x * 0.5 + 0.5, projected.y * -0.5 + 0.5);
    if (uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0) return 1.0;
    const float compare_depth = projected.z - (0.0015 + 0.0010 * saturate(distance_to_light / metadata.z));
#if defined(VICE_NEUTRAL_POINT_PCF_DISPATCH9)
    return point_shadow_candidate_dispatch(slot, face, uv, metadata.w, compare_depth);
#else
    float visibility = 0.0;
    [unroll]
    for (int y = -1; y <= 1; ++y) {
        [unroll]
        for (int x = -1; x <= 1; ++x) {
            const float stored_depth = point_shadow_depth(slot, face, uv + float2((float)x, (float)y) * metadata.w);
            visibility += compare_depth <= stored_depth ? 1.0 : 0.0;
        }
    }
    return visibility / 9.0;
#endif
}

float3 evaluate_light(
    ViceLight light,
    float3 world_position,
    float3 normal,
    float3 view_direction,
    float3 albedo,
    float metallic_value,
    float roughness_value,
    bool thin_foliage,
    float3 leaf_transmission,
    out float3 reflected_specular
) {
    reflected_specular = 0.0;
    float3 to_light;
    float attenuation = 1.0;
    if (light.position_or_direction.w < 0.5) {
        to_light = normalize(-light.position_or_direction.xyz);
    } else {
        const float3 delta = light.position_or_direction.xyz - world_position;
        const float range = max(light.parameters.x, 0.0001);
        // The compact falloff is identically zero outside this sphere.
        [branch] if (dot(delta, delta) > range * range) return 0.0;
        const float distance = max(length(delta), 0.0001);
        to_light = delta / distance;
        const float smooth_range = saturate(1.0 - distance / range);
        attenuation = smooth_range * smooth_range;
        if (light.position_or_direction.w > 2.0) {
            const float outer = light.position_or_direction.w - 2.0;
            const float inner = lerp(outer, 1.0, 0.55);
            attenuation *= smoothstep(outer, inner, dot(-to_light, light.parameters.yzw));
        }
    }
    const float incidence = dot(normal, to_light);
    const float normal_light = saturate(incidence);
    if (attenuation <= 0.0 || (!thin_foliage && normal_light <= 0.0)) return float3(0.0, 0.0, 0.0);
    const float3 radiance = light.color_intensity.rgb * light.color_intensity.w * attenuation;
    if (normal_light <= 0.0) {
        // Same diffuse thin-sheet BTDF as the existing V3 modeled foliage.
        // The caller applies the original directional/point shadow visibility.
        return leaf_transmission * radiance * (saturate(-incidence) / VICE_PI);
    }
    const float3 half_vector = normalize(view_direction + to_light);
    const float normal_view = saturate(dot(normal, view_direction));
    const float half_view = saturate(dot(half_vector, view_direction));
    const float clamped_roughness = clamp(roughness_value, 0.04, 1.0);
    const float alpha = clamped_roughness * clamped_roughness;
    const float3 f0 = lerp(float3(0.04, 0.04, 0.04), albedo, saturate(metallic_value));
    const float3 fresnel = fresnel_schlick(half_view, f0);
    const float distribution = distribution_ggx(normal, half_vector, alpha);
    const float3 specular = distribution * visibility_smith_ggx(normal_view, normal_light, alpha) * fresnel;
    const float3 kd = (1.0 - fresnel) * (1.0 - saturate(metallic_value));
    const float3 diffuse = (thin_foliage ? max(kd * albedo - leaf_transmission, 0.0) : kd * albedo) / VICE_PI;
    reflected_specular = specular * radiance * normal_light;
    return diffuse * radiance * normal_light;
}

float3 vice_surface_normal(
    VertexOut input,
    ViceGpuMaterialRecord material,
    float2 uv_dx,
    float2 uv_dy,
    bool front_face,
    out float normal_variance
) {
    // Orient the geometric normal before building the tangent frame so
    // either winding of a two-sided surface uses the visible side.
    const float3 geometric_normal = normalize(input.world_normal) *
        (front_face ? 1.0 : -1.0);
    const float3 sampled_normal = vice_sample_material_texture(
        material.normal_texture,
        material.sampler_index,
        material.reserved.x,
        material.reserved.y,
        material.reserved.z,
        input.uv,
        uv_dx,
        uv_dy
    ).xyz * 2.0 - 1.0;
    // The length of a filtered tangent-space normal falls as its directions
    // diverge. Preserve that lost variation in the specular lobe.
    const float length_squared = saturate(dot(sampled_normal, sampled_normal));
    normal_variance = saturate((1.0 - length_squared) *
                               material.normal_scale * material.normal_scale);
    const float3 position_dx = ddx(input.world_position);
    const float3 position_dy = ddy(input.world_position);
    // Keep derivatives and virtual page feedback unconditional. With no lateral
    // perturbation and positive tangent Z, normalization returns the mesh normal.
    [branch] if (material.normal_scale == 0.0 && sampled_normal.z > 0.0) return geometric_normal;
    const float determinant = uv_dx.x * uv_dy.y - uv_dx.y * uv_dy.x;
    // Test relative to UV scale so distant and densely sampled surfaces keep their normal maps.
    if (determinant * determinant <= 1e-8 * dot(uv_dx, uv_dx) * dot(uv_dy, uv_dy))
        return geometric_normal;

    const float handedness = determinant < 0.0 ? -1.0 : 1.0;
    const float3 tangent_direction = (position_dx * uv_dy.y - position_dy * uv_dx.y) * handedness;
    const float3 bitangent_direction = (position_dy * uv_dx.x - position_dx * uv_dy.x) * handedness;
    const float3 tangent_plane = tangent_direction - geometric_normal * dot(geometric_normal, tangent_direction);
    const float tangent_length_sq = dot(tangent_plane, tangent_plane);
    if (tangent_length_sq <= 0.0) return geometric_normal;

    const float3 tangent = tangent_plane * rsqrt(tangent_length_sq);
    const float3 perpendicular = cross(geometric_normal, tangent);
    const float3 bitangent = dot(perpendicular, bitangent_direction) < 0.0 ? -perpendicular : perpendicular;
    return normalize(tangent * sampled_normal.x * material.normal_scale +
                     bitangent * sampled_normal.y * material.normal_scale +
                     geometric_normal * sampled_normal.z);
}

float3 vice_runtime_reflection_specular(float2 pixel_position, float3 raster_specular, out float traced_weight) {
    traced_weight = 0.0;
    if (ambient_occlusion_metadata.y < 0.5) return raster_specular;
    const float4 reflection = ray_reflection_radiance_texture.Load(
        int3(int2(pixel_position), 0)
    );
    traced_weight = saturate(reflection.a);
    return lerp(raster_specular, max(reflection.rgb, 0.0), traced_weight);
}

float3 vice_environment_source_0(
    float3 model_position,
    float3 normal,
    float3 reflection_direction,
    float3 f0,
    float3 albedo,
    float metallic_value,
    float normal_view,
    float roughness_value,
    float occlusion,
    float ray_ambient_occlusion,
    float2 pixel_position,
    out float3 diffuse_gi, out float3 diffuse_environment, out float3 specular_environment,
    out float2 fallback_weights, out float3 fallback_specular
) {
    const float4 metadata = environment_metadata;
    const float3 projected = vice_box_project_direction(
        model_position, reflection_direction, environment_probe_from_model_0,
        environment_probe_half_extents_0, environment_probe_rotation_0
    );
    const float3 raster_diffuse_irradiance = environment_irradiance_0.Sample(
        environment_sampler, vice_environment_uv(normal, metadata.y)
    ).rgb * (metadata.x / VICE_PI);
    // Scene rays already test visibility. Ambient occlusion supplies missing
    // scene visibility only when falling back to the diffuse panorama.
    const float4 gi_sample = ambient_occlusion_metadata.z >= 0.5
        ? ray_diffuse_gi_radiance_texture.Load(int3(int2(pixel_position), 0)) : 0.0;
    // Alpha carries the number of effective GI samples. At a disocclusion
    // the prefiltered environment and AO provide a steady diffuse estimate
    // until the stochastic bounce has enough information to replace it.
    const float gi_reliability = smoothstep(2.0, 18.0, gi_sample.a);
    // Traced visibility is directional. Only attenuate the untraced fallback.
    // Keep the AO multiply in this assignment so the ray-AO source contract
    // still sees untraced specular scaled by visibility. Specular occlusion
    // then replaces that raw AO factor with the horizon term.
    const float specular_visibility = vice_specular_occlusion(
        ray_ambient_occlusion, normal_view, roughness_value
    );
    const float specular_scale = ray_ambient_occlusion > 1.0e-4
        ? specular_visibility / ray_ambient_occlusion
        : 0.0;
    const float3 raster_specular = environment_specular_0.SampleLevel(
        environment_sampler, vice_environment_uv(projected, metadata.y),
        saturate(roughness_value) * metadata.z
    ).rgb * metadata.x * ray_ambient_occlusion * specular_scale;
    float traced_weight;
    float3 specular = vice_runtime_reflection_specular(pixel_position, raster_specular, traced_weight);
    // SSR publishes enable value 2. Traced reflections keep the original replacement.
    if (ambient_occlusion_metadata.y >= 1.5) {
        const float ssr_fade = 1.0 - smoothstep(0.28, 0.48, roughness_value);
        specular = lerp(raster_specular, specular, ssr_fade);
        traced_weight *= ssr_fade;
    }
    fallback_weights = 1.0 - float2(gi_reliability, traced_weight);
    const float2 brdf = environment_brdf_0.Sample(
        environment_sampler, float2(saturate(normal_view), saturate(roughness_value))
    ).rg;
    const float3 fresnel = f0 * brdf.x + brdf.y;
    const float3 kd = (1.0 - f0) * (1.0 - saturate(metallic_value));
    const float3 diffuse_response = kd * albedo * occlusion * metadata.w;
    diffuse_gi = max(gi_sample.rgb, 0.0) * diffuse_response * gi_reliability;
    const float weather_ambient = saturate(weather_environment_parameters.z);
    diffuse_environment = raster_diffuse_irradiance * ray_ambient_occlusion * diffuse_response * (1.0 - gi_reliability);
    diffuse_environment *= weather_ambient;
    specular_environment = specular * fresnel * metadata.w;
    specular_environment *= lerp(0.58, weather_ambient, 0.78);
    fallback_specular = raster_specular * fresnel * metadata.w * fallback_weights.y;
    fallback_specular *= lerp(0.58, weather_ambient, 0.78);
    // The ray buffers are scene-linear radiance. Reconstructed hits already
    // include the lights and environment that illuminated the previous frame.
    return diffuse_gi + diffuse_environment + specular_environment;
}

float vice_local_probe_weight(float3 position, float4x4 probe_from_frame,
                              float4 half_extents_enabled, float blend_distance) {
    if (half_extents_enabled.w < 0.5) return 0.0;
    const float3 local = mul(probe_from_frame, float4(position, 1.0)).xyz;
    const float3 margin = half_extents_enabled.xyz - abs(local);
    const float edge = min(margin.x, min(margin.y, margin.z));
    return blend_distance > 0.0 ? saturate(edge / blend_distance) : step(0.0, edge);
}

struct ViceProbeLighting {
    float3 diffuse;
    float3 specular;
};

ViceProbeLighting vice_local_probe_lighting(
    Texture2D<float4> irradiance, Texture2D<float4> radiance, Texture2D<float4> lut,
    float3 position, float3 normal, float3 reflection_direction,
    float4x4 probe_from_frame, float4 half_extents_enabled, float4 rotation,
    float4 metadata, float3 diffuse_response, float3 f0, float nv, float roughness, float2 residual
) {
    // The caller blends in local probes only for the residual left by
    // traced radiance. Avoid evaluating lobes whose residual is exactly zero.
    ViceProbeLighting lighting;
    lighting.diffuse = 0.0;
    lighting.specular = 0.0;
    [branch] if (residual.x > 0.0 && any(diffuse_response != 0.0)) {
        const float3 diffuse = irradiance.SampleLevel(
            environment_sampler, vice_environment_uv(normal, metadata.y), 0.0).rgb * (metadata.x / VICE_PI);
        lighting.diffuse = diffuse * diffuse_response;
        lighting.diffuse *= saturate(weather_environment_parameters.z);
    }
    [branch] if (residual.y > 0.0) {
        const float3 projected = vice_box_project_direction(
            position, reflection_direction, probe_from_frame, half_extents_enabled, rotation);
        const float3 specular = radiance.SampleLevel(
            environment_sampler, vice_environment_uv(projected, metadata.y), roughness * metadata.z).rgb;
        const float2 brdf = lut.SampleLevel(environment_sampler, float2(nv, roughness), 0.0).rg;
        lighting.specular = specular * (f0 * brdf.x + brdf.y) * metadata.x *
            lerp(0.58, saturate(weather_environment_parameters.z), 0.78);
    }
    return lighting;
}

float vice_ray_ambient_occlusion_visibility(float2 pixel_position) {
    if (ambient_occlusion_metadata.x < 0.5) return 1.0;
    return saturate(
        ray_ambient_occlusion_visibility_texture.Load(int3(int2(pixel_position), 0))
    );
}

[earlydepthstencil]
float4 vice_gpu_pbr_fs(VertexOut input, bool front_face : SV_IsFrontFace) : SV_Target0 {
    const uint material_index = instance_materials[input.scene_instance_index].x;
    const ViceGpuMaterialRecord material = material_records[material_index];
    const float2 uv_dx = ddx(input.uv);
    const float2 uv_dy = ddy(input.uv);
    const float4 base_sample = vice_sample_material_texture(
        material.base_color_texture,
        material.sampler_index,
        material.reserved.x,
        material.reserved.y,
        material.reserved.z,
        input.uv,
        uv_dx,
        uv_dy
    ) * material.base_color * float4(input.color, 1.0);
    const float4 orm = vice_sample_material_texture(
        material.orm_texture,
        material.sampler_index,
        material.reserved.x,
        material.reserved.y,
        material.reserved.z,
        input.uv,
        uv_dx,
        uv_dy
    );
    float normal_variance;
    const float3 normal = vice_surface_normal(input, material, uv_dx, uv_dy, front_face, normal_variance);
    const float3 view_direction = normalize(camera_position.xyz - input.world_position);
    const float normal_view = saturate(dot(normal, view_direction));
    const float roughness = saturate(material.roughness * orm.g);
    const float alpha = roughness * roughness;
    const float roughness_value = sqrt(sqrt(saturate(alpha * alpha + normal_variance)));
    const bool thin_foliage = material.reserved.z != VICE_RESOURCE_UNASSIGNED &&
        (material.reserved.z & VICE_MATERIAL_OPAQUE_FOLIAGE_FLAG) != 0u;
    const float metallic_value = thin_foliage ? 0.0 : saturate(material.metallic * orm.b);
    // Explicit V6 optical thickness, the same pigment and attenuation model
    // as vice_thin_foliage_fs. Ordinary V4 material blue remains metallic.
    float3 leaf_transmission = 0.0;
    [branch] if (thin_foliage) {
        const float optical_depth = lerp(.40, 2.15, saturate(orm.b));
        leaf_transmission = min(.96 * saturate(base_sample.rgb),
            .55 * sqrt(saturate(base_sample.rgb)) * exp(-optical_depth * float3(1.35, .67, 2.10)));
    }
    const float3 diffuse_albedo = thin_foliage ? max(base_sample.rgb - leaf_transmission, 0.0) : base_sample.rgb;
    const float occlusion = saturate(orm.r);
    const float ray_ambient_occlusion = vice_ray_ambient_occlusion_visibility(input.position.xy);
    const float3 f0 = lerp(float3(0.04, 0.04, 0.04), base_sample.rgb, metallic_value);
    const float3 reflection_direction = reflect(-view_direction, normal);

    const uint lighting_view = (uint)ambient_occlusion_metadata.w;
    if (lighting_view == 1) return float4(base_sample.rgb, 1.0);
    if (lighting_view == 2) return float4(normal, 1.0);
    if (lighting_view == 3) return float4(roughness_value, metallic_value, occlusion, 1.0);
    if (lighting_view == 11) return float4(input.position.zzz, 1.0);
    if (lighting_view == 13) {
        return ambient_occlusion_metadata.y >= 0.5
            ? ray_reflection_radiance_texture.Load(int3(int2(input.position.xy), 0)) : 0.0;
    }
    if (lighting_view == 9) return float4(ray_ambient_occlusion.xxx, 1.0);
    float3 direct_diffuse = 0.0;
    float3 direct_specular = 0.0;
    float directional_visibility = 1.0;
    const uint light_count = min((uint)light_metadata.x, VICE_MAX_LIGHTS);
    const uint shadow_light_index = (uint)shadow_metadata.y;
    for (uint index = 0; index < light_count; ++index) {
        float3 specular_sample;
        const float3 direct_sample = evaluate_light(
            lights[index], input.world_position, normal, view_direction, base_sample.rgb,
            metallic_value, roughness_value, thin_foliage, leaf_transmission, specular_sample
        );
        // A shadow lookup cannot change a light with no direct contribution.
        [branch] if (lighting_view != 6 && all(direct_sample + specular_sample == 0.0)) continue;
        float visibility = 1.0;
        if (index == shadow_light_index &&
            lights[index].position_or_direction.w < 0.5) {
            if (shadow_metadata.x >= 0.5) {
                if (shadow_camera_forward.w > 0.5) {
                    visibility = saturate(
                        directional_shadow_map.Load(int3(int2(input.position.xy), 0))
                    );
                } else {
                    visibility = directional_shadow_visibility(input.world_position, input.world_normal);
                }
            }
            visibility *= vice_cloud_shadow_visibility(input.world_position);
        } else if (lights[index].position_or_direction.w >= 0.5) {
            if (point_shadow_metadata_0.x >= 0.5 && index == (uint)point_shadow_metadata_0.y) {
                visibility = point_shadow_visibility(0, input.world_position);
            } else if (point_shadow_metadata_1.x >= 0.5 && index == (uint)point_shadow_metadata_1.y) {
                visibility = point_shadow_visibility(1, input.world_position);
            }
        }
        if (index == shadow_light_index && lights[index].position_or_direction.w < 0.5)
            directional_visibility = visibility;
        direct_diffuse += visibility * direct_sample;
        direct_specular += visibility * specular_sample;
    }

    if (lighting_view == 4) return float4(direct_diffuse, 1.0);
    if (lighting_view == 5) return float4(direct_specular, 1.0);
    if (lighting_view == 6) return float4(directional_visibility.xxx, 1.0);
    float3 diffuse_gi, diffuse_environment, specular_environment;
    float2 fallback_weights;
    float3 fallback_specular;
    vice_environment_source_0(
        input.model_position, normal, reflection_direction, f0, diffuse_albedo, metallic_value,
        normal_view, roughness_value, occlusion, ray_ambient_occlusion, input.position.xy,
        diffuse_gi, diffuse_environment, specular_environment, fallback_weights, fallback_specular
    );
    const float weight_1 = vice_local_probe_weight(input.world_position, environment_probe_from_model_1,
        environment_probe_half_extents_1, environment_secondary_metadata.w);
    const float weight_2 = vice_local_probe_weight(input.world_position, environment_probe_from_model_2,
        environment_probe_half_extents_2, environment_tertiary_metadata.w);
    const float local_weight = max(weight_1, weight_2);
    [branch] if (local_weight > 0.0) {
        const float3 diffuse_response = (1.0 - f0) * (1.0 - metallic_value) * diffuse_albedo * occlusion;
        float3 diffuse = 0.0;
        float3 specular = 0.0;
        [branch] if (weight_1 > 0.0) {
            const ViceProbeLighting source = vice_local_probe_lighting(
                environment_irradiance_1, environment_specular_1, environment_brdf_1,
                input.world_position, normal, reflection_direction, environment_probe_from_model_1,
                environment_probe_half_extents_1, environment_probe_rotation_1,
                environment_secondary_metadata, diffuse_response, f0, normal_view, roughness_value, fallback_weights);
            diffuse += weight_1 * source.diffuse;
            specular += weight_1 * source.specular;
        }
        [branch] if (weight_2 > 0.0) {
            const ViceProbeLighting source = vice_local_probe_lighting(
                environment_irradiance_2, environment_specular_2, environment_brdf_2,
                input.world_position, normal, reflection_direction, environment_probe_from_model_2,
                environment_probe_half_extents_2, environment_probe_rotation_2,
                environment_tertiary_metadata, diffuse_response, f0, normal_view, roughness_value, fallback_weights);
            diffuse += weight_2 * source.diffuse;
            specular += weight_2 * source.specular;
        }
        const float normalize_weights = 1.0 / (weight_1 + weight_2);
        // A local probe replaces only the untraced sky. Never cross-fade
        // away a known surface hit, or remove contact visibility at box edges.
        const float visibility = normalize_weights * ray_ambient_occlusion;
        diffuse_environment = lerp(diffuse_environment,
            diffuse * (visibility * fallback_weights.x), local_weight);
        specular_environment += local_weight * (
            specular * (visibility * fallback_weights.y) - fallback_specular);
    }
    [branch] if (thin_foliage) {
        // The opaque receiver's traced GI samples the visible hemisphere;
        // use the opposite irradiance lobe only for its separately allocated
        // transmitted diffuse share. Preserve contact AO and the same local
        // probe weighting; never reuse front specular/GI as back lighting.
        float3 back_irradiance = environment_irradiance_0.SampleLevel(
            environment_sampler, vice_environment_uv(-normal, environment_metadata.y), 0.0
        ).rgb * (environment_metadata.x * environment_metadata.w / VICE_PI);
        [branch] if (local_weight > 0.0) {
            float3 local_back = 0.0;
            [branch] if (weight_1 > 0.0) {
                local_back += weight_1 * environment_irradiance_1.SampleLevel(environment_sampler,
                    vice_environment_uv(-normal, environment_secondary_metadata.y), 0.0).rgb *
                    (environment_secondary_metadata.x / VICE_PI);
            }
            [branch] if (weight_2 > 0.0) {
                local_back += weight_2 * environment_irradiance_2.SampleLevel(environment_sampler,
                    vice_environment_uv(-normal, environment_tertiary_metadata.y), 0.0).rgb *
                    (environment_tertiary_metadata.x / VICE_PI);
            }
            back_irradiance = lerp(back_irradiance, local_back / (weight_1 + weight_2), local_weight);
        }
        diffuse_environment += back_irradiance * ((1.0 - f0) * leaf_transmission * occlusion * ray_ambient_occlusion);
    }
    const float3 environment = diffuse_gi + diffuse_environment + specular_environment;
    if (lighting_view == 7) return float4(diffuse_gi, 1.0);
    if (lighting_view == 8) return float4(diffuse_environment, 1.0);
    if (lighting_view == 10) return float4(specular_environment, 1.0);
    if (lighting_view == 12) return float4(diffuse_gi + diffuse_environment, 1.0);

    float3 emissive = 0.0;
    [branch] if (material.emissive_intensity > 0.0) {
        const float3 emissive_sample = vice_sample_material_texture(
            material.emissive_texture,
            material.sampler_index,
            material.reserved.x,
            material.reserved.y,
            material.reserved.z,
            input.uv,
            uv_dx,
            uv_dy
        ).rgb;
        emissive = emissive_sample * material.emissive_color.rgb * material.emissive_intensity;
    }
    float3 surface = direct_diffuse + direct_specular + environment + emissive;

    if (atmosphere_secondary.z >= 0.5) {
        const float3 camera_relative = input.world_position - camera_position.xyz;
        const float distance_to_camera = length(camera_relative);
        if (distance_to_camera > 0.0001) {
            if (weather_planet_center.w > 0.5) {
                float3 transmittance;
                float3 in_scattering;
                vice_planetary_opaque_aerial_transport(
                    camera_relative, distance_to_camera, transmittance, in_scattering
                );
                surface = surface * transmittance + in_scattering;
            } else {
                const float optical_depth = vice_height_fog_optical_depth(
                    camera_position.y, input.world_position.y, distance_to_camera
                );
                const float transmittance = exp(-optical_depth);
                const float3 aerial_radiance = vice_aerial_radiance(normalize(camera_relative));
                surface = surface * transmittance + aerial_radiance * (1.0 - transmittance);
            }
        }
    }

    if (cloud_shadow_camera.z >= 0.5) {
        uint cloud_width = 1u;
        uint cloud_height = 1u;
        scene_cloud_volume.GetDimensions(cloud_width, cloud_height);
        const int2 pixel = clamp(int2(input.position.xy), int2(0, 0),
            int2(max((int)cloud_width - 1, 0), max((int)cloud_height - 1, 0)));
        const float4 cloud = scene_cloud_volume.Load(int3(pixel, 0));
        // Cloud radiance is already premultiplied by depth visibility in the
        // full-resolution composite. Apply it after PBR/SSR/SSGI lighting.
        surface = max(cloud.rgb, 0.0) + surface * (1.0 - saturate(cloud.a));
    }
    return float4(surface, base_sample.a);
}
