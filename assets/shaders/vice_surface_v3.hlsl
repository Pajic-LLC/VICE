static const uint VICE_MAX_LIGHTS = 8;
static const uint VICE_SHADOW_CASCADE_COUNT = 4;
static const float VICE_SHADOW_TRANSITION_FRACTION = .10;
static const float VICE_PI = 3.14159265358979323846;

struct ViceLight {
    float4 position_or_direction;
    float4 color_intensity;
    float4 parameters;
};

cbuffer SceneFrame : register(b0, space0) {
    column_major float4x4 view_projection;
    column_major float4x4 model;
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
};

cbuffer MaterialParams : register(b1, space0) {
    float4 base_color;
    float metallic;
    float roughness;
    float normal_scale;
    float emissive_intensity;
    float4 emissive_color;
};

Texture2D<float4> base_color_texture : register(t0, space0);
Texture2D<float4> normal_texture : register(t1, space0);
Texture2D<float4> orm_texture : register(t2, space0);
Texture2D<float4> emissive_texture : register(t3, space0);
SamplerState material_sampler : register(s0, space0);
Texture2D<float> directional_shadow_map : register(t4, space0);
Texture2D<float> directional_shadow_map_1 : register(t5, space0);
Texture2D<float> directional_shadow_map_2 : register(t6, space0);
Texture2D<float> directional_shadow_map_3 : register(t7, space0);
SamplerState directional_shadow_sampler : register(s1, space0);

Texture2D<float4> environment_irradiance_0 : register(t8, space0);
Texture2D<float4> environment_specular_0 : register(t9, space0);
Texture2D<float4> environment_brdf_0 : register(t10, space0);
Texture2D<float4> environment_irradiance_1 : register(t11, space0);
Texture2D<float4> environment_specular_1 : register(t12, space0);
Texture2D<float4> environment_brdf_1 : register(t13, space0);
Texture2D<float4> environment_irradiance_2 : register(t14, space0);
Texture2D<float4> environment_specular_2 : register(t15, space0);
Texture2D<float4> environment_brdf_2 : register(t16, space0);
Texture2D<float> ray_ambient_occlusion_visibility_texture : register(t17, space0);
SamplerState environment_sampler : register(s2, space0);
Texture2D<float> point_shadow_map_0_0 : register(t18, space0);
Texture2D<float> point_shadow_map_0_1 : register(t19, space0);
Texture2D<float> point_shadow_map_0_2 : register(t20, space0);
Texture2D<float> point_shadow_map_0_3 : register(t21, space0);
Texture2D<float> point_shadow_map_0_4 : register(t22, space0);
Texture2D<float> point_shadow_map_0_5 : register(t23, space0);
Texture2D<float> point_shadow_map_1_0 : register(t24, space0);
Texture2D<float> point_shadow_map_1_1 : register(t25, space0);
Texture2D<float> point_shadow_map_1_2 : register(t26, space0);
Texture2D<float> point_shadow_map_1_3 : register(t27, space0);
Texture2D<float> point_shadow_map_1_4 : register(t28, space0);
Texture2D<float> point_shadow_map_1_5 : register(t29, space0);
Texture2D<float4> skin_ray_radiance : register(t30, space0);
Texture2D<float4> skin_receiver_guide : register(t31, space0);
Texture2D<float4> screen_space_reflection_radiance : register(t32, space0);

struct VertexIn {
    float3 position : POSITION0;
    float3 color : COLOR0;
    float3 normal : NORMAL0;
    float2 uv : TEXCOORD0;
#if defined(VICE_AUTHORED_TANGENT_STREAM)
    float4 authored_tangent : TANGENT0;
#endif
};

struct VertexOut {
    float4 position : SV_Position;
    float3 model_position : TEXCOORD0;
    float3 world_position : TEXCOORD1;
    float3 world_normal : TEXCOORD2;
    float3 color : COLOR0;
    float2 uv : TEXCOORD3;
#if defined(VICE_AUTHORED_TANGENT_STREAM)
    float4 world_authored_tangent : TEXCOORD5;
#endif
};

VertexOut vice_surface_vs(VertexIn input) {
    VertexOut output;
    const float4 world_position = mul(model, float4(input.position, 1.0));
    output.position = mul(view_projection, world_position);
    output.model_position = input.position;
    output.world_position = world_position.xyz;
    float3 a=float3(model[0][0],model[1][0],model[2][0]);
    float3 b=float3(model[0][1],model[1][1],model[2][1]);
    float3 c=float3(model[0][2],model[1][2],model[2][2]);
    float3 n=input.normal.x*cross(b,c)+input.normal.y*cross(c,a)+input.normal.z*cross(a,b);
    output.world_normal=normalize(n*(dot(a,cross(b,c))<0?-1:1));
#if defined(VICE_AUTHORED_TANGENT_STREAM)
    const float3 transformed_tangent = a * input.authored_tangent.x + b * input.authored_tangent.y + c * input.authored_tangent.z;
    const float3 tangent_plane = transformed_tangent - output.world_normal * dot(output.world_normal, transformed_tangent);
    const float tangent_length_sq = dot(tangent_plane, tangent_plane);
    output.world_authored_tangent = float4(tangent_plane * rsqrt(max(tangent_length_sq, 1e-20)),
        input.authored_tangent.w * (dot(a,cross(b,c)) < 0.0 ? -1.0 : 1.0));
#endif
    output.color = input.color;
    output.uv = input.uv;
    return output;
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

float3 vice_tangent_space_normal(VertexOut input, float3 sampled_normal, bool front_face) {
    const float3 geometric_normal = normalize(input.world_normal) * (front_face ? 1.0 : -1.0);
#if defined(VICE_AUTHORED_TANGENT_STREAM)
    // Only conventional PBR forward surface variant is opted in here;
    // transparent special materials require a separate reviewed path.
    [branch] if (normal_scale == 0.0 && sampled_normal.z > 0.0) return geometric_normal;
    const float3 front_normal = normalize(input.world_normal);
    const float3 tangent_plane = input.world_authored_tangent.xyz -
        front_normal * dot(front_normal, input.world_authored_tangent.xyz);
    const float tangent_length_sq = dot(tangent_plane, tangent_plane);
    if (tangent_length_sq <= 1e-20 || abs(input.world_authored_tangent.w) < 0.5) return geometric_normal;
    const float3 tangent = tangent_plane * rsqrt(tangent_length_sq);
    const float sign = input.world_authored_tangent.w < 0.0 ? -1.0 : 1.0;
    const float3 bitangent = cross(front_normal, tangent) * sign;
    const float face = front_face ? 1.0 : -1.0;
    return normalize((tangent * sampled_normal.x * normal_scale +
                      bitangent * sampled_normal.y * normal_scale +
                      front_normal * sampled_normal.z) * face);
#else
    const float3 position_dx = ddx(input.world_position);
    const float3 position_dy = ddy(input.world_position);
    const float2 uv_dx = ddx(input.uv);
    const float2 uv_dy = ddy(input.uv);
    // Keep derivatives and virtual page feedback unconditional. With no lateral
    // perturbation and positive tangent Z, normalization returns the mesh normal.
    [branch] if (normal_scale == 0.0 && sampled_normal.z > 0.0) return geometric_normal;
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
    return normalize(tangent * sampled_normal.x * normal_scale +
                     bitangent * sampled_normal.y * normal_scale +
                     geometric_normal * sampled_normal.z);
#endif
}

// Opaque ribbon prototype. The local +U axis supplies the strand direction;
// the existing interpolants are sufficient and no vertex/material ABI changes.
float3 vice_ribbon_strand_axis(VertexOut input, float3 normal) {
    const float2 dx = ddx(input.uv);
    const float2 dy = ddy(input.uv);
    const float determinant = dx.x * dy.y - dx.y * dy.x;
    if (determinant * determinant <= 1e-8 * dot(dx, dx) * dot(dy, dy))
        return float3(0.0, 0.0, 0.0);
    const float handedness = determinant < 0.0 ? -1.0 : 1.0;
    const float3 u_axis = (ddx(input.world_position) * dy.y -
                           ddy(input.world_position) * dx.y) * handedness;
    const float3 tangent = u_axis - normal * dot(normal, u_axis);
    const float squared = dot(tangent, tangent);
    return squared > 1e-20 ? tangent * rsqrt(max(squared, 1e-20)) : float3(0.0, 0.0, 0.0);
}

float3 vice_surface_normal(VertexOut input, bool front_face) {
    return vice_tangent_space_normal(input, normal_texture.Sample(material_sampler, input.uv).xyz * 2.0 - 1.0,
        front_face);
}

// The cooker stores irradiance. The diffuse BRDF contributes the reciprocal of PI.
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
    out float3 weighted_specular
) {
    weighted_specular = 0.0;
    const float4 metadata = environment_metadata;
    [branch] if (metadata.w <= 0.0 || metadata.x <= 0.0) return 0.0;
    const float3 projected = vice_box_project_direction(
        model_position,
        reflection_direction,
        environment_probe_from_model_0,
        environment_probe_half_extents_0,
        environment_probe_rotation_0
    );
    float3 diffuse_irradiance = 0.0;
    // Uniformly black diffuse input on glass and the clearcoat lobe.
    [branch] if (any(albedo != 0.0)) {
        diffuse_irradiance = environment_irradiance_0.SampleLevel(
            environment_sampler, vice_environment_uv(normal, metadata.y), 0.0).rgb / VICE_PI;
    }
    const float3 specular = environment_specular_0.SampleLevel(
        environment_sampler,
        vice_environment_uv(projected, metadata.y),
        saturate(roughness_value) * metadata.z
    ).rgb;
    const float2 brdf = environment_brdf_0.Sample(
        environment_sampler,
        float2(saturate(normal_view), saturate(roughness_value))
    ).rg;
    const float3 fresnel = f0 * brdf.x + brdf.y;
    const float3 kd = (1.0 - f0) * (1.0 - saturate(metallic_value));
    const float3 diffuse = diffuse_irradiance * kd * albedo * occlusion;
    weighted_specular = specular * fresnel * metadata.x * metadata.w;
    return (diffuse + specular * fresnel) * metadata.x * metadata.w;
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
    float occlusion
) {
    float3 unused_specular;
    return vice_environment_source_0(
        model_position, normal, reflection_direction, f0, albedo, metallic_value,
        normal_view, roughness_value, occlusion, unused_specular
    );
}

float3 vice_environment_source_1(
    float3 model_position,
    float3 normal,
    float3 reflection_direction,
    float3 f0,
    float3 albedo,
    float metallic_value,
    float normal_view,
    float roughness_value,
    float occlusion,
    out float3 weighted_specular
) {
    weighted_specular = 0.0;
    const float4 metadata = environment_secondary_metadata;
    [branch] if (metadata.w <= 0.0 || metadata.x <= 0.0) return 0.0;
    const float3 projected = vice_box_project_direction(
        model_position,
        reflection_direction,
        environment_probe_from_model_1,
        environment_probe_half_extents_1,
        environment_probe_rotation_1
    );
    float3 diffuse_irradiance = 0.0;
    // Uniformly black diffuse input on glass and the clearcoat lobe.
    [branch] if (any(albedo != 0.0)) {
        diffuse_irradiance = environment_irradiance_1.SampleLevel(
            environment_sampler, vice_environment_uv(normal, metadata.y), 0.0).rgb / VICE_PI;
    }
    const float3 specular = environment_specular_1.SampleLevel(
        environment_sampler,
        vice_environment_uv(projected, metadata.y),
        saturate(roughness_value) * metadata.z
    ).rgb;
    const float2 brdf = environment_brdf_1.Sample(environment_sampler, float2(saturate(normal_view), saturate(roughness_value))).rg;
    const float3 fresnel = f0 * brdf.x + brdf.y;
    const float3 kd = (1.0 - f0) * (1.0 - saturate(metallic_value));
    const float3 diffuse = diffuse_irradiance * kd * albedo * occlusion;
    weighted_specular = specular * fresnel * metadata.x * metadata.w;
    return (diffuse + specular * fresnel) * metadata.x * metadata.w;
}

float3 vice_environment_source_1(
    float3 model_position,
    float3 normal,
    float3 reflection_direction,
    float3 f0,
    float3 albedo,
    float metallic_value,
    float normal_view,
    float roughness_value,
    float occlusion
) {
    float3 unused_specular;
    return vice_environment_source_1(
        model_position, normal, reflection_direction, f0, albedo, metallic_value,
        normal_view, roughness_value, occlusion, unused_specular
    );
}

float3 vice_environment_source_2(
    float3 model_position,
    float3 normal,
    float3 reflection_direction,
    float3 f0,
    float3 albedo,
    float metallic_value,
    float normal_view,
    float roughness_value,
    float occlusion,
    out float3 weighted_specular
) {
    weighted_specular = 0.0;
    const float4 metadata = environment_tertiary_metadata;
    [branch] if (metadata.w <= 0.0 || metadata.x <= 0.0) return 0.0;
    const float3 projected = vice_box_project_direction(
        model_position,
        reflection_direction,
        environment_probe_from_model_2,
        environment_probe_half_extents_2,
        environment_probe_rotation_2
    );
    float3 diffuse_irradiance = 0.0;
    // Uniformly black diffuse input on glass and the clearcoat lobe.
    [branch] if (any(albedo != 0.0)) {
        diffuse_irradiance = environment_irradiance_2.SampleLevel(
            environment_sampler, vice_environment_uv(normal, metadata.y), 0.0).rgb / VICE_PI;
    }
    const float3 specular = environment_specular_2.SampleLevel(
        environment_sampler,
        vice_environment_uv(projected, metadata.y),
        saturate(roughness_value) * metadata.z
    ).rgb;
    const float2 brdf = environment_brdf_2.Sample(environment_sampler, float2(saturate(normal_view), saturate(roughness_value))).rg;
    const float3 fresnel = f0 * brdf.x + brdf.y;
    const float3 kd = (1.0 - f0) * (1.0 - saturate(metallic_value));
    const float3 diffuse = diffuse_irradiance * kd * albedo * occlusion;
    weighted_specular = specular * fresnel * metadata.x * metadata.w;
    return (diffuse + specular * fresnel) * metadata.x * metadata.w;
}

float3 vice_environment_source_2(
    float3 model_position,
    float3 normal,
    float3 reflection_direction,
    float3 f0,
    float3 albedo,
    float metallic_value,
    float normal_view,
    float roughness_value,
    float occlusion
) {
    float3 unused_specular;
    return vice_environment_source_2(
        model_position, normal, reflection_direction, f0, albedo, metallic_value,
        normal_view, roughness_value, occlusion, unused_specular
    );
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

float vice_ribbon_ggx(float3 normal, float3 strand, float3 half_vector,
                      float3 view_direction, float3 light_direction, float alpha) {
    const float3 across = cross(normal, strand);
    // Keep the roughness-area product close to its isotropic value.
    const float2 rough = clamp(alpha * float2(0.65, 1.0 / 0.65), 0.015, 1.0);
    const float normal_view = saturate(dot(normal, view_direction));
    const float normal_light = saturate(dot(normal, light_direction));
    const float3 half_scaled = float3(dot(strand, half_vector) / rough.x,
        dot(across, half_vector) / rough.y, saturate(dot(normal, half_vector)));
    const float denom = dot(half_scaled, half_scaled);
    const float distribution = 1.0 / max(VICE_PI * rough.x * rough.y * denom * denom, 1e-8);
    const float3 v = float3(rough.x * dot(view_direction, strand),
        rough.y * dot(view_direction, across), normal_view);
    const float3 l = float3(rough.x * dot(light_direction, strand),
        rough.y * dot(light_direction, across), normal_light);
    return distribution * 0.5 / max(normal_light * length(v) + normal_view * length(l), 1e-5);
}

float3 fresnel_schlick(float cosine, float3 f0) {
    return f0 + (1.0 - f0) * pow(1.0 - saturate(cosine), 5.0);
}

float4x4 directional_shadow_matrix(uint cascade_index) {
    if (cascade_index == 0) return shadow_view_projection;
    if (cascade_index == 1) return shadow_view_projection_1;
    if (cascade_index == 2) return shadow_view_projection_2;
    return shadow_view_projection_3;
}

float directional_shadow_depth(uint cascade_index, float2 uv) {
    if (cascade_index == 0) {
        return directional_shadow_map.Sample(directional_shadow_sampler, uv);
    }
    if (cascade_index == 1) {
        return directional_shadow_map_1.Sample(directional_shadow_sampler, uv);
    }
    if (cascade_index == 2) {
        return directional_shadow_map_2.Sample(directional_shadow_sampler, uv);
    }
    return directional_shadow_map_3.Sample(directional_shadow_sampler, uv);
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

float directional_shadow_visibility(
    float2 pixel_position,
    float3 world_position,
    float3 world_normal
) {
    if (shadow_metadata.x < 0.5) return 1.0;
    if (shadow_camera_forward.w > 0.5) {
        return saturate(
            directional_shadow_map.Load(int3(int2(pixel_position), 0))
        );
    }

    const float world_depth = max(
        dot(world_position - camera_position.xyz, shadow_camera_forward.xyz),
        0.0
    );
    if (world_depth > shadow_cascade_splits.w) return 1.0;

    const uint cascade_index = directional_shadow_cascade(world_depth);
    const float primary_visibility = directional_shadow_cascade_visibility(
        cascade_index, world_position, world_normal
    );
    if (cascade_index + 1 >= VICE_SHADOW_CASCADE_COUNT) return primary_visibility;

    const float split_far = directional_shadow_split(cascade_index);
    const float split_near = cascade_index == 0 ? 0.0 : directional_shadow_split(cascade_index - 1);
    const float transition_width = max(
        (split_far - split_near) * VICE_SHADOW_TRANSITION_FRACTION,
        0.0001
    );
    const float blend = saturate(
        (world_depth - (split_far - transition_width)) / transition_width
    );
    if (blend <= 0.0) return primary_visibility;

    const float secondary_visibility = directional_shadow_cascade_visibility(
        cascade_index + 1, world_position, world_normal
    );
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
        if (face == 0) return point_shadow_map_0_0.Sample(directional_shadow_sampler, uv);
        if (face == 1) return point_shadow_map_0_1.Sample(directional_shadow_sampler, uv);
        if (face == 2) return point_shadow_map_0_2.Sample(directional_shadow_sampler, uv);
        if (face == 3) return point_shadow_map_0_3.Sample(directional_shadow_sampler, uv);
        if (face == 4) return point_shadow_map_0_4.Sample(directional_shadow_sampler, uv);
        return point_shadow_map_0_5.Sample(directional_shadow_sampler, uv);
    }
    if (face == 0) return point_shadow_map_1_0.Sample(directional_shadow_sampler, uv);
    if (face == 1) return point_shadow_map_1_1.Sample(directional_shadow_sampler, uv);
    if (face == 2) return point_shadow_map_1_2.Sample(directional_shadow_sampler, uv);
    if (face == 3) return point_shadow_map_1_3.Sample(directional_shadow_sampler, uv);
    if (face == 4) return point_shadow_map_1_4.Sample(directional_shadow_sampler, uv);
    return point_shadow_map_1_5.Sample(directional_shadow_sampler, uv);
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
            const float stored_depth = map.Sample(directional_shadow_sampler, uv + float2((float)x, (float)y) * texel);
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

float point_shadow_visibility(uint slot, float3 model_position) {
    const float4 metadata = point_shadow_metadata(slot);
    if (metadata.x < 0.5 || metadata.z <= 0.0) return 1.0;
    const float4 position = float4(model_position, 1.0);
    const float3 relative_position = slot == 0
        ? mul(point_shadow_model_to_light_0, position).xyz
        : mul(point_shadow_model_to_light_1, position).xyz;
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
    float coat_weight,
    float coat_roughness,
    float3 leaf_transmission,
    bool skin,
    float3 ribbon_strand,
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
    if (attenuation <= 0.0) return float3(0.0, 0.0, 0.0);
    const float3 radiance = light.color_intensity.rgb * light.color_intensity.w * attenuation;
    // Analytic approximation to wider red-channel diffusion. Normalize
    // each cosine lobe over the sphere and leave specular unwrapped.
    const float3 wrap = float3(.32, .145, .086);
    const float3 skin_cosine = max(0.0, incidence + wrap) / ((1.0 + wrap) * (1.0 + wrap));
    if (incidence <= 0.0) {
        if (skin) return .972 * albedo * radiance * skin_cosine / VICE_PI;
        return leaf_transmission * radiance * (saturate(-incidence) / 3.14159265);
    }

    const float3 half_vector = normalize(view_direction + to_light);
    const float normal_view = saturate(dot(normal, view_direction));
    const float half_view = saturate(dot(half_vector, view_direction));
    const float clamped_roughness = clamp(roughness_value, 0.04, 1.0);
    const float alpha = clamped_roughness * clamped_roughness;
    const float3 f0 = lerp(skin ? float3(.028, .028, .028) : float3(.04, .04, .04), albedo, saturate(metallic_value));
    const float3 fresnel = fresnel_schlick(half_view, f0);
    const float distribution = distribution_ggx(normal, half_vector, alpha);
    const float highlight = dot(ribbon_strand, ribbon_strand) > 0.5
        ? vice_ribbon_ggx(normal, ribbon_strand, half_vector, view_direction, to_light, alpha)
        : distribution * visibility_smith_ggx(normal_view, normal_light, alpha);
    const float3 specular = highlight * fresnel;
    const float3 kd = (1.0 - fresnel) * (1.0 - saturate(metallic_value));
    float3 diffuse = max(kd * albedo - leaf_transmission, 0.0) / VICE_PI;
    reflected_specular = specular;
    if (coat_weight > 0.0) {
        const float3 dielectric = float3(.04, .04, .04);
        const float coat_alpha = coat_roughness * coat_roughness;
        const float3 coat_specular = distribution_ggx(normal, half_vector, coat_alpha) *
            visibility_smith_ggx(normal_view, normal_light, coat_alpha) *
            fresnel_schlick(half_view, dielectric);
        const float coat_transmission = (1.0 - fresnel_schlick(normal_view, dielectric).x) *
                                        (1.0 - fresnel_schlick(normal_light, dielectric).x);
        const float coat_attenuation = lerp(1.0, coat_transmission, coat_weight);
        diffuse *= coat_attenuation;
        reflected_specular = reflected_specular * coat_attenuation + coat_specular * coat_weight;
    }
    reflected_specular *= radiance * normal_light;
    return diffuse * radiance * (skin ? skin_cosine : normal_light.xxx);
}

float vice_ray_ambient_occlusion_visibility(float2 pixel_position) {
    if (ambient_occlusion_metadata.x < 0.5) return 1.0;
    return saturate(
        ray_ambient_occlusion_visibility_texture.Load(int3(int2(pixel_position), 0))
    );
}

float3 vice_screen_space_reflection_specular(
    float2 pixel_position,
    float3 raster_specular,
    float3 fresnel,
    float roughness_value,
    float metallic_value
) {
    if (ambient_occlusion_metadata.y < 0.5) return raster_specular;
    const float fade = 1.0 - smoothstep(0.28, 0.48, roughness_value);
    if (fade <= 0.0) return raster_specular;
    const float4 reflection = screen_space_reflection_radiance.Load(int3(int2(pixel_position), 0));
    const float3 weighted = max(reflection.rgb, 0.0) * fresnel;
    return lerp(raster_specular, weighted, saturate(reflection.a) * fade);
}

float4 vice_sample_base_color(VertexOut input) {
    return base_color_texture.Sample(material_sampler, input.uv) * base_color * float4(input.color, 1);
}


// Thin sheets reflect diffuse irradiance from the front hemisphere and
// transmit part of their diffuse energy from the opposite hemisphere.
// Only sample the irradiance lobes; reusing the full IBL evaluator here
// would double-count Fresnel and specular radiance.
float3 vice_probe_irradiance(float3 direction) {
    float3 e = 0.0;
    if (environment_metadata.x * environment_metadata.w > 0.0)
        e += environment_irradiance_0.SampleLevel(environment_sampler,
            vice_environment_uv(direction, environment_metadata.y), 0).rgb *
            (environment_metadata.x * environment_metadata.w);
    if (environment_secondary_metadata.x * environment_secondary_metadata.w > 0.0)
        e += environment_irradiance_1.SampleLevel(environment_sampler,
            vice_environment_uv(direction, environment_secondary_metadata.y), 0).rgb *
            (environment_secondary_metadata.x * environment_secondary_metadata.w);
    if (environment_tertiary_metadata.x * environment_tertiary_metadata.w > 0.0)
        e += environment_irradiance_2.SampleLevel(environment_sampler,
            vice_environment_uv(direction, environment_tertiary_metadata.y), 0).rgb *
            (environment_tertiary_metadata.x * environment_tertiary_metadata.w);
    return e / VICE_PI;
}

float4 vice_shade_coated_surface(VertexOut input, float4 base_sample, float4 orm, float3 normal,
                                 float coat_weight, float coat_roughness, bool thin_foliage, bool skin,
                                 float3 ribbon_strand, bool masked_ribbon = false) {
    const float3 emissive_sample = emissive_texture.Sample(material_sampler, input.uv).rgb;
    const float3 view_direction = normalize(camera_position.xyz - input.world_position);
    const float normal_view = saturate(dot(normal, view_direction));
    const float roughness_value = saturate(roughness * orm.g);
    const float metallic_value = thin_foliage ? 0.0 : saturate(metallic * orm.b);
    // Thin foliage stores optical thickness in blue. The pigment
    // attenuates transmitted light as it crosses the leaf.
    const float optical_depth = lerp(.40, 2.15, saturate(orm.b));
    const float3 leaf_transmission = thin_foliage
        ? min(.96 * saturate(base_sample.rgb),
              .55 * sqrt(saturate(base_sample.rgb)) * exp(-optical_depth * float3(1.35, .67, 2.10)))
        : float3(0.0, 0.0, 0.0);
    const float occlusion = saturate(orm.r);
    const float3 f0 = lerp(skin ? float3(.028, .028, .028) : float3(.04, .04, .04), base_sample.rgb, metallic_value);
    const float3 reflection_direction = reflect(-view_direction, normal);

    const uint lighting_view = (uint)ambient_occlusion_metadata.w;
    if (lighting_view == 1) return base_sample;
    if (lighting_view == 2) return float4(normal, base_sample.a);
    if (lighting_view == 3) return float4(roughness_value, metallic_value, occlusion, base_sample.a);
    if (lighting_view == 11) return float4(input.position.zzz, base_sample.a);
    if (lighting_view == 13) {
        return ambient_occlusion_metadata.y >= 0.5 && !thin_foliage && !masked_ribbon
            ? screen_space_reflection_radiance.Load(int3(int2(input.position.xy), 0))
            : float4(0.0, 0.0, 0.0, base_sample.a);
    }
    // A foliage fragment in the blend pass does not own the opaque camera depth.
    const float ray_ao = (thin_foliage || masked_ribbon) ? 1.0
        : vice_ray_ambient_occlusion_visibility(input.position.xy);
    if (lighting_view == 9) return float4(ray_ao.xxx, base_sample.a);
    if (lighting_view == 7) return float4(0.0, 0.0, 0.0, base_sample.a);

    const float3 diffuse_albedo = max(base_sample.rgb - leaf_transmission, 0.0);
    float3 specular_0, specular_1, specular_2;
    float3 environment = vice_environment_source_0(
        input.model_position, normal, reflection_direction, f0, diffuse_albedo, metallic_value, normal_view, roughness_value, occlusion, specular_0
    );
    environment += vice_environment_source_1(
        input.model_position, normal, reflection_direction, f0, diffuse_albedo, metallic_value, normal_view, roughness_value, occlusion, specular_1
    );
    environment += vice_environment_source_2(
        input.model_position, normal, reflection_direction, f0, diffuse_albedo, metallic_value, normal_view, roughness_value, occlusion, specular_2
    );
    const float3 raster_specular = specular_0 + specular_1 + specular_2;
    const float2 specular_brdf = environment_brdf_0.Sample(
        environment_sampler, float2(saturate(normal_view), saturate(roughness_value))
    ).rg;
    const float3 specular_fresnel = f0 * specular_brdf.x + specular_brdf.y;
    if (!thin_foliage && !masked_ribbon) {
        environment += vice_screen_space_reflection_specular(
            input.position.xy, raster_specular, specular_fresnel, roughness_value, metallic_value
        ) - raster_specular;
    }

    if (thin_foliage) {
        // The front IBL lobe already removed (1-F0)*transmission.
        // Return exactly that share; a uniform sky must conserve diffuse energy.
        environment += vice_probe_irradiance(-normal) *
            ((1.0 - f0) * leaf_transmission * occlusion);
    }

    float3 coat_environment = 0.0;
    float coat_attenuation = 1.0;
    if (coat_weight > 0.0) {
        const float3 dielectric = float3(.04, .04, .04);
        const float transmission = (1.0 - fresnel_schlick(normal_view, dielectric).x) * .96;
        const float3 coat = vice_environment_source_0(
            input.model_position, normal, reflection_direction, dielectric, 0,
            1.0, normal_view, coat_roughness, occlusion
        ) + vice_environment_source_1(
            input.model_position, normal, reflection_direction, dielectric, 0,
            1.0, normal_view, coat_roughness, occlusion
        ) + vice_environment_source_2(
            input.model_position, normal, reflection_direction, dielectric, 0,
            1.0, normal_view, coat_roughness, occlusion
        );
        coat_attenuation = lerp(1.0, transmission, coat_weight);
        coat_environment = coat * coat_weight;
        environment = environment * coat_attenuation + coat_environment;
    }
    const float3 emissive = emissive_sample * emissive_color.rgb * emissive_intensity;
    if (lighting_view == 8 || lighting_view == 10 || lighting_view == 12) {
        const float3 specular_environment =
            vice_environment_source_0(input.model_position, normal, reflection_direction,
                f0, 0.0, metallic_value, normal_view, roughness_value, occlusion) +
            vice_environment_source_1(input.model_position, normal, reflection_direction,
                f0, 0.0, metallic_value, normal_view, roughness_value, occlusion) +
            vice_environment_source_2(input.model_position, normal, reflection_direction,
                f0, 0.0, metallic_value, normal_view, roughness_value, occlusion);
        const float3 layered_specular = (thin_foliage || masked_ribbon
            ? specular_environment
            : vice_screen_space_reflection_specular(
                input.position.xy, specular_environment, f0, roughness_value, metallic_value
            )) * coat_attenuation + coat_environment;
        return float4((lighting_view == 10 ? layered_specular : environment - layered_specular)
                      * ray_ao, base_sample.a);
    }
    float3 direct_diffuse = 0.0;
    float3 direct_specular = 0.0;
    float directional_visibility = 1.0;
    for (uint i=0;i<min((uint)light_metadata.x,VICE_MAX_LIGHTS);++i) {
        float3 specular_sample;
        const float3 diffuse_sample = evaluate_light(lights[i], input.world_position, normal, view_direction,
            base_sample.rgb, metallic_value, roughness_value, coat_weight, coat_roughness, leaf_transmission, skin,
            ribbon_strand, specular_sample);
        // Preserve the shadow inspection even when the BRDF contributes zero.
        [branch] if (lighting_view != 6 && all(diffuse_sample == 0.0) && all(specular_sample == 0.0)) continue;
        float visibility = 1.0;
        if (shadow_metadata.x > .5 && i == (uint)shadow_metadata.y) {
            visibility = directional_shadow_visibility(input.position.xy, input.world_position, input.world_normal);
            directional_visibility = visibility;
        } else if (point_shadow_metadata_0.x > .5 && i == (uint)point_shadow_metadata_0.y) {
            visibility = point_shadow_visibility(0, input.model_position);
        } else if (point_shadow_metadata_1.x > .5 && i == (uint)point_shadow_metadata_1.y) {
            visibility = point_shadow_visibility(1, input.model_position);
        }
        direct_diffuse += visibility * diffuse_sample;
        direct_specular += visibility * specular_sample;
    }
    if (lighting_view == 4) return float4(direct_diffuse, base_sample.a);
    if (lighting_view == 5) return float4(direct_specular, base_sample.a);
    if (lighting_view == 6) return float4(directional_visibility.xxx, base_sample.a);
    float3 surface = environment * ray_ao + direct_diffuse + direct_specular + emissive;
    if (atmosphere_secondary.z >= 0.5) {
        const float3 camera_relative = mul(
            atmosphere_camera_from_model,
            float4(input.model_position, 1.0)
        ).xyz;
        const float distance_to_camera = length(camera_relative);
        if (distance_to_camera > 0.0001) {
            const float optical_depth = vice_height_fog_optical_depth(
                camera_position.y, input.world_position.y, distance_to_camera
            );
            const float transmittance = exp(-optical_depth);
            const float3 aerial_radiance = vice_aerial_radiance(
                normalize(camera_relative)
            );
            surface = surface * transmittance + aerial_radiance * (1.0 - transmittance);
        }
    }
    return float4(surface, base_sample.a);
}

float4 vice_shade_surface(VertexOut input, float4 base_sample, float4 orm, float3 normal) {
    return vice_shade_coated_surface(input, base_sample, orm, normal, 0.0, .12, false, false, float3(0.0, 0.0, 0.0));
}

#if defined(VICE_AUTHORED_TANGENT_STREAM)
float4 vice_surface_fs(VertexOut input, bool front_face : SV_IsFrontFace) : SV_Target0 {
    return vice_shade_surface(input, vice_sample_base_color(input),
        orm_texture.Sample(material_sampler, input.uv), vice_surface_normal(input, front_face));
}
#else
float4 vice_surface_fs(VertexOut input) : SV_Target0 {
    return vice_shade_surface(input, vice_sample_base_color(input),
        orm_texture.Sample(material_sampler, input.uv), vice_surface_normal(input, true));
}
#endif

// The opt-in automotive material binds linear coat weight and perceptual
// roughness in RG of the emission slot. It has no separate emission lobe.
float4 vice_automotive_fs(VertexOut input) : SV_Target0 {
    const float2 coat = emissive_texture.Sample(material_sampler, input.uv).rg;
    return vice_shade_coated_surface(input, vice_sample_base_color(input),
        orm_texture.Sample(material_sampler, input.uv), vice_surface_normal(input, true),
        saturate(coat.x), clamp(coat.y, .055, 1.0), false, false, float3(0.0, 0.0, 0.0));
}

float2 vice_skin_encode_normal(float3 normal) {
    normal /= max(1.0e-6, abs(normal.x) + abs(normal.y) + abs(normal.z));
    const float2 sign_xy = float2(normal.x < 0.0 ? -1.0 : 1.0, normal.y < 0.0 ? -1.0 : 1.0);
    const float2 oct = normal.z < 0.0 ? (1.0 - abs(normal.yx)) * sign_xy : normal.xy;
    return oct * .5 + .5;
}

float4 vice_skin_receiver_guide_fs(VertexOut input) : SV_Target0 {
    // The direct opaque skin shader uses this same authored-facing normal.
    const float3 normal = vice_surface_normal(input, true);
    const float4 orm = orm_texture.Sample(material_sampler, input.uv);
    // w<0 marks a valid skin receiver. Traced diffuse reads xy, not w.
    return float4(vice_skin_encode_normal(normal), roughness * orm.g, -1.0);
}

// Both explicit forward receivers use the same depth-equal normal guide and the
// existing traced diffuse history. The choice of BRDF is independent of GI.
float4 vice_forward_diffuse_receiver(VertexOut input, bool skin_brdf) {
    const float4 base = vice_sample_base_color(input);
    const float4 orm = orm_texture.Sample(material_sampler, input.uv);
    const float3 normal = vice_surface_normal(input, true);
    const float4 shaded = vice_shade_coated_surface(input, base, orm, normal,
        0.0, .12, false, skin_brdf, float3(0.0, 0.0, 0.0));
    const uint view = (uint)ambient_occlusion_metadata.w;
    if (ambient_occlusion_metadata.z < .5 ||
        (view != 0 && view != 7 && view != 8 && view != 12)) return shaded;
    const int3 pixel = int3(int2(input.position.xy), 0);
    if (skin_receiver_guide.Load(pixel).w >= -.5) return shaded;
    const float4 traced = skin_ray_radiance.Load(pixel);
    const float reliability = smoothstep(2.0, 18.0, traced.a);
    if (reliability <= 0.0) return shaded;
    // A qualified opaque hit replaces the diffuse probe estimate once, even
    // inside a fully weighted local volume. Preserve direct and specular.
    const float weight = environment_metadata.w + environment_secondary_metadata.w +
                         environment_tertiary_metadata.w;
    if (weight <= 0.0) return shaded;
    const float metal = saturate(metallic * orm.b);
    const float3 f0 = lerp(skin_brdf ? float3(.028,.028,.028) : float3(.04,.04,.04), base.rgb, metal);
    const float3 response = (1.0 - f0) * (1.0 - metal) * base.rgb * (saturate(orm.r) * reliability);
    const float3 reflected_bounce = max(traced.rgb, 0.0) * (weight * response);
    if (view == 7) return float4(reflected_bounce, base.a);
    const float3 replaced = vice_probe_irradiance(normal) * response *
        vice_ray_ambient_occlusion_visibility(input.position.xy);
    if (view == 8) return float4(max(0.0, shaded.rgb - replaced), base.a);
    if (view == 12) return float4(max(0.0, shaded.rgb - replaced) + reflected_bounce, base.a);
    float transmittance = 1.0;
    if (atmosphere_secondary.z >= .5) {
        const float3 camera_relative = mul(atmosphere_camera_from_model, float4(input.model_position, 1.0)).xyz;
        const float density = max(atmosphere_parameters.w, 0.0);
        transmittance = exp(-vice_height_fog_optical_depth(
            camera_position.y, input.world_position.y, length(camera_relative)
        ));
    }
    return float4(max(0.0, shaded.rgb + (reflected_bounce - replaced) * transmittance), base.a);
}

float4 vice_skin_fs(VertexOut input) : SV_Target0 {
    return vice_forward_diffuse_receiver(input, true);
}

// Explicit ordinary opaque V3 receiver. Does not enable skin wrap, SSS,
// or any special roughness. Old vice_surface_fs materials stay unchanged.
float4 vice_opaque_bounce_fs(VertexOut input) : SV_Target0 {
    return vice_forward_diffuse_receiver(input, false);
}

// Prototype entry only. No other material selects it. Environment
// IBL remains isotropic; this is an opaque ribbon lobe, not a fiber model.
float4 vice_hair_ribbon_fs(VertexOut input) : SV_Target0 {
    const float3 normal = vice_surface_normal(input, true);
    const float3 strand = vice_ribbon_strand_axis(input, normal);
    return vice_shade_coated_surface(input, vice_sample_base_color(input),
        orm_texture.Sample(material_sampler, input.uv), normal,
        0.0, .12, false, false, strand);
}

// A plane-parallel dielectric slab. The forward pass transmits the scene
// directly behind the pane and adds box-projected environment reflection.
float4 vice_shade_glass_slab(VertexOut input, bool room_surface, bool room_mapped, float3 room_radiance) {
    const float4 tint = vice_sample_base_color(input);
    const float3 normal = vice_surface_normal(input, true);
    const float3 eye = normalize(camera_position.xyz - input.world_position);
    const float cosine = saturate(dot(normal, eye));
    const float ior = 1.5;
    const float refracted_cosine = sqrt(1.0 - (1.0 - cosine * cosine) / (ior * ior));
    const float s = (cosine - ior * refracted_cosine) / (cosine + ior * refracted_cosine);
    const float p = (ior * cosine - refracted_cosine) / (ior * cosine + refracted_cosine);
    const float interface_reflectance = 0.5 * (s * s + p * p);

    // The legacy alpha channel supplies neutral single-pass extinction.
    // Repeated internal reflections sum to a geometric series.
    const float medium_transmission = pow(1.0 - saturate(tint.a), rcp(refracted_cosine));
    const float internal_bounce = interface_reflectance * medium_transmission;
    const float through = 1.0 - interface_reflectance;
    const float transmission = through * through * medium_transmission /
        max(1.0 - internal_bounce * internal_bounce, 1e-5);
    const float slab_reflectance = interface_reflectance + transmission * internal_bounce;
    const float coverage = max(1.0 - transmission, 1e-5);

    const float surface_roughness = saturate(roughness * orm_texture.Sample(material_sampler, input.uv).g);
    const uint inspection = (uint)ambient_occlusion_metadata.w;
    if (inspection == 1) return float4(tint.rgb, coverage);
    if (inspection == 2) return float4(normal, coverage);
    if (inspection == 3) return float4(surface_roughness, 0.0, 1.0, coverage);
    if (inspection == 11) return float4(input.position.zzz, coverage);
    if (inspection != 0 && inspection != 8 && inspection != 10)
        return float4(0.0, 0.0, 0.0, coverage);

    const float3 direction = reflect(-eye, normal);
    // Approximate the slab's split-sum lobe with its normal-incidence
    // reflectance. Correct it to the transport term at the actual view angle.
    const float slab_f0 = 2.0 * 0.04 / (1.0 + 0.04);
    const float3 f0 = slab_f0.xxx;
    const float3 reference_albedo = inspection == 8 ? 1.0 : 0.0;
    const float3 reflected =
        vice_environment_source_0(input.model_position, normal, direction,
            f0, reference_albedo, 0.0, cosine, surface_roughness, 1.0) +
        vice_environment_source_1(input.model_position, normal, direction,
            f0, reference_albedo, 0.0, cosine, surface_roughness, 1.0) +
        vice_environment_source_2(input.model_position, normal, direction,
            f0, reference_albedo, 0.0, cosine, surface_roughness, 1.0);
    const float3 screened = reflected;
    if (inspection == 8) return float4(screened / coverage, coverage);
    const float3 reflection = screened * (slab_reflectance / fresnel_schlick(cosine, f0).r);
    if (room_mapped && inspection == 0) {
        // The room is behind the pane. Its nonnegative radiance replaces the
        // background, attenuated by the same slab transport as real glazing.
        return float4(reflection + transmission * tint.rgb * room_radiance, 1.0);
    }
    const float3 emission = inspection == 0 && !room_surface ?
        emissive_texture.Sample(material_sampler, input.uv).rgb * emissive_color.rgb * emissive_intensity : 0.0;
    return float4((reflection + emission) / coverage, coverage);
}

float4 vice_architectural_glass_fs(VertexOut input, bool front_face : SV_IsFrontFace) : SV_Target0 {
    if (!front_face) discard;
    return vice_shade_glass_slab(input, false, false, 0.0);
}


struct ViceColoredGlassOutput {
    float4 radiance : SV_Target0;
    float4 transmission : SV_Target1;
};

// One sorted HDR draw. Color blends as R + T_rgb * D; alpha tracks
// scalar coverage for the existing temporal resolve. Only this opt-in
// entry interprets authored base RGB as single-pass transmittance.
ViceColoredGlassOutput vice_evaluate_thin_glass(
    VertexOut input, bool front_face, bool imported
) {
    // The imported dielectric uses the otherwise-unused metallic scalar only
    // as the cooker's typed thin_glass_two_sided bit. Legacy stock stays one-sided.
    if (!front_face && !(imported && metallic == 1.0)) discard;
    const float4 tint = base_color_texture.Sample(material_sampler, input.uv) * base_color;
    // Opt-in import keeps linear glTF coverage separate from material transport:
    // RGBA base contains authored RGB + coverage, ORM R contains transmission,
    // G contains roughness, B selects alpha blend (zero means opaque coverage).
    const float4 optical = imported
        ? orm_texture.Sample(material_sampler, input.uv) : float4(0.0, 1.0, 0.0, 1.0);
    const float alpha_coverage = (imported && optical.b > 0.5) ? saturate(tint.a) : 1.0;
    if (imported && alpha_coverage <= 0.0) discard;
    // Flip the entire tangent frame for the other side of the same thin sheet.
    const float3 normal = vice_surface_normal(input, front_face);
    const float3 eye = normalize(camera_position.xyz - input.world_position);
    const float cosine = saturate(dot(normal, eye));
    const float ior = 1.5;
    const float refracted_cosine = sqrt(1.0 - (1.0 - cosine * cosine) / (ior * ior));
    const float s = (cosine - ior * refracted_cosine) / (cosine + ior * refracted_cosine);
    const float p = (ior * cosine - refracted_cosine) / (ior * cosine + refracted_cosine);
    const float f = 0.5 * (s * s + p * p);
    const float source_transmission = imported ? saturate(optical.r) : (1.0 - saturate(tint.a));
    const float3 medium = pow(source_transmission * saturate(tint.rgb), rcp(refracted_cosine));
    const float3 bounce = f * medium;
    const float through = 1.0 - f;
    const float3 layer_transmission = (through * through) * medium / max(1.0 - bounce * bounce, 1e-5);
    const float3 transmission = imported ? lerp(1.0.xxx, layer_transmission, alpha_coverage) : layer_transmission;
    const float3 layer_reflectance = f + layer_transmission * bounce;
    const float3 reflectance = imported ? layer_reflectance * alpha_coverage : layer_reflectance;
    const float coverage = saturate(1.0 - dot(transmission, float3(.2126, .7152, .0722)));
    const float mapped_roughness = imported ? optical.g : orm_texture.Sample(material_sampler, input.uv).g;
    const float surface_roughness = saturate(roughness * mapped_roughness);
    const uint inspection = (uint)ambient_occlusion_metadata.w;
    float3 outgoing = 0.0;
    if (inspection == 1) outgoing = tint.rgb * coverage;
    else if (inspection == 2) outgoing = normal * coverage;
    else if (inspection == 3) outgoing = float3(surface_roughness, 0.0, 1.0) * coverage;
    else if (inspection == 11) outgoing = input.position.zzz * coverage;
    else if (inspection == 0 || inspection == 8 || inspection == 10) {
        const float3 direction = reflect(-eye, normal);
        const float3 f0 = (2.0 * 0.04 / (1.0 + 0.04)).xxx;
        const float3 reference_albedo = inspection == 8 ? 1.0 : 0.0;
        const float3 reflected =
            vice_environment_source_0(input.model_position, normal, direction,
                f0, reference_albedo, 0.0, cosine, surface_roughness, 1.0) +
            vice_environment_source_1(input.model_position, normal, direction,
                f0, reference_albedo, 0.0, cosine, surface_roughness, 1.0) +
            vice_environment_source_2(input.model_position, normal, direction,
                f0, reference_albedo, 0.0, cosine, surface_roughness, 1.0);
        const float3 screened = reflected;
        outgoing = inspection == 8 ? (imported ? screened * alpha_coverage : screened)
                                   : screened * (reflectance / fresnel_schlick(cosine, f0).r);
        if (inspection == 0) {
            outgoing += emissive_texture.Sample(material_sampler, input.uv).rgb *
                emissive_color.rgb * emissive_intensity * alpha_coverage;
        }
    }
    ViceColoredGlassOutput result;
    result.radiance = float4(outgoing, coverage);
    result.transmission = float4(transmission, 1.0);
    return result;
}

ViceColoredGlassOutput vice_colored_architectural_glass_fs(
    VertexOut input, bool front_face : SV_IsFrontFace
) { return vice_evaluate_thin_glass(input, front_face, false); }

// Same transparent forward pass for every view. No camera-dependent pane
// material selected; the viewing normal supplies the natural Fresnel change.
ViceColoredGlassOutput vice_imported_thin_glass_fs(
    VertexOut input, bool front_face : SV_IsFrontFace
) { return vice_evaluate_thin_glass(input, front_face, true); }

// Each front-facing quad supplies one chart with u across the pane
// and v from ceiling (0) to floor (1). No scene rays or extra geometry.
bool vice_window_room_hit(VertexOut input, out float3 hit, out float footprint, out float2 room_shape) {
    hit = 0.5;
    room_shape = 1.0;
    const float2 uv_dx = ddx(input.uv);
    const float2 uv_dy = ddy(input.uv);
    footprint = max(length(uv_dx), length(uv_dy));
    const float3 p_dx = ddx(input.world_position);
    const float3 p_dy = ddy(input.world_position);
    const float determinant = uv_dx.x * uv_dy.y - uv_dx.y * uv_dy.x;
    if (abs(determinant) < 1e-10 || abs(determinant) <= 1e-4 * length(uv_dx) * length(uv_dy) ||
        any(input.uv < -0.001) || any(input.uv > 1.001))
        return false;

    const float3 tangent = (p_dx * uv_dy.y - p_dy * uv_dx.y) / determinant;
    const float3 bitangent = (p_dy * uv_dx.x - p_dx * uv_dy.x) / determinant;
    const float width = length(tangent);
    const float height = length(bitangent);
    if (width < 0.001 || height < 0.001 || abs(dot(tangent, bitangent)) > 0.10 * width * height)
        return false;

    const float3 inward = normalize(input.world_position - camera_position.xyz);
    const float facing = -dot(inward, normalize(input.world_normal));
    if (facing < 0.03) return false;

    // The source cooker encodes depth / width in the otherwise unused metallic
    // slot of this dedicated version-5 fragment. Geometry normal, not micro
    // normal, defines the room; reflections still use the normal texture.
    room_shape = float2(height / width, lerp(0.25, 4.0, saturate(metallic)));
    const float depth = width * room_shape.y;
    const float3 ray = float3(dot(inward, tangent) / (width * width),
                             dot(inward, bitangent) / (height * height), facing / depth);
    const float2 start = saturate(input.uv);
    const float2 exits = lerp(-start, 1.0 - start, step(0.0, ray.xy));
    const float2 signs = lerp(float2(-1.0, -1.0), float2(1.0, 1.0), step(0.0, ray.xy));
    const float2 side_distances = exits / (signs * max(abs(ray.xy), 1e-7));
    // A parallel axis has no exit, including if it lies right on the pane edge.
    const float back = rcp(ray.z);
    const float t = min(back, min(abs(ray.x) < 1e-7 ? back : side_distances.x,
                                  abs(ray.y) < 1e-7 ? back : side_distances.y));
    hit = saturate(float3(start, 0.0) + ray * t);
    return true;
}

float3 vice_window_room_radiance(float3 hit, float footprint, float2 room_shape, float2 uv, float pane_tint) {
    // A constant tint per pane allows many variants to share a material and draw.
    // White vertices retain the original seeded fixture, including its radiance.
    uint seed = (uint)round(saturate(emissive_color.a) * 65535.0);
    uint pane = (uint)round(255.0 * (1.0 - saturate(pane_tint)));
    seed ^= pane * 0x27d4eb2du;
    seed = (seed ^ 0x9E3779B9u) * 0x85EBCA6Bu;
    seed ^= seed >> 13u;
    const float tint = float(seed & 255u) / 255.0;
    const float light = ((seed >> 8u) & 3u) == 0u ? 0.07 : lerp(0.75, 1.0, tint);
    const float detail = 1.0 - smoothstep(0.025, 0.15, footprint);

    const bool floor = hit.y > 0.999;
    const bool ceiling = hit.y < 0.001;
    const float shade = floor ? 0.34 : (ceiling ? 0.72 : lerp(0.56, 0.82, hit.z));
    const float2 lamp = (hit.xz - float2(lerp(0.43, 0.57, tint), 0.56)) * float2(1.8, 3.6);
    const float ceiling_glow = ceiling ? 1.0 - smoothstep(0.16, 0.30, dot(lamp, lamp)) : 0.0;
    const float near_edge = min(min(hit.x, 1.0 - hit.x), min(hit.y, 1.0 - hit.y));
    const float back_corner = hit.z > 0.999 ? lerp(0.68, 1.0, smoothstep(0.0, 0.15, near_edge)) : 1.0;
    const float3 from_center = float3(hit.x - 0.5, (0.5 - hit.y) * room_shape.x, (hit.z - 0.5) * room_shape.y);
    const float2 panorama_uv = vice_environment_uv(from_center, 0.0);
    // A 1x1 white texture is the default. Explicit LOD keeps pano seams and
    // box-face transitions from producing unbounded screen gradients.
    uint pano_width, pano_height;
    emissive_texture.GetDimensions(pano_width, pano_height);
    const float filtering = pane != 0u ? 0.31 : 1.0;
    const float lod = max(0.0, log2(max(1.0, footprint * filtering * float(max(pano_width, pano_height)))));
    const float3 panorama = emissive_texture.SampleLevel(material_sampler, panorama_uv, lod).rgb;
    const float room = lerp(0.61, shade * back_corner + 0.44 * ceiling_glow, detail);
    float3 interior = room * light * panorama;
    if (pane != 0u) {
        // A roller shade sits just behind the glazing. Filter both its edge and
        // the recessed frame with the UV footprint to prevent distant flicker.
        float lowered = ((seed >> 6u) & 3u) == 0u ? 0.0 : tint * tint * 0.81;
        float aa = clamp(footprint, 0.002, 0.15);
        float shade_mask = 1.0 - smoothstep(lowered - aa, lowered + aa, uv.y);
        float reveal = min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y));
        float frame = lerp(1.0, smoothstep(0.0, max(aa, 0.027), reveal), detail);
        float3 fabric = float3(0.45, 0.41, 0.36) * (0.11 + light * 0.57);
        interior = lerp(interior, fabric, shade_mask) * lerp(0.23, 1.0, frame);
    }
    return interior * emissive_color.rgb * emissive_intensity;
}

float4 vice_window_room_fs(VertexOut input, bool front_face : SV_IsFrontFace) : SV_Target0 {
    if (!front_face) discard;
    float3 hit;
    float footprint;
    float2 room_shape;
    if (!vice_window_room_hit(input, hit, footprint, room_shape)) {
        // Malformed charts and extreme grazing angles still get valid optical
        // glazing. A room panorama is not an emissive mask for this fallback.
        return vice_shade_glass_slab(input, true, false, 0.0);
    }
    return vice_shade_glass_slab(input, true, true, vice_window_room_radiance(hit, footprint, room_shape, input.uv, input.color.b));
}

float4 vice_thin_foliage_fs(VertexOut input, bool front_face : SV_IsFrontFace) : SV_Target0 {
    const float4 orm = orm_texture.Sample(material_sampler, input.uv);
    return vice_shade_coated_surface(input, vice_sample_base_color(input), orm,
        vice_surface_normal(input, front_face), 0.0, .12, true, false, float3(0.0, 0.0, 0.0));
}

// Matching alpha_coverage 0.5 in the base texture cook stabilizes the
// silhouette area across mip transitions. Derivatives soften subpixel edges
// without introducing a frame-dependent discard pattern.
float vice_smoothed_mask(float alpha) {
    const float edge = min(0.5, max(1.0 / 255.0, 0.5 * fwidth(alpha)));
    return smoothstep(0.5 - edge, 0.5 + edge, alpha);
}

float4 vice_masked_foliage_fs(VertexOut input, bool front_face : SV_IsFrontFace) : SV_Target0 {
    float4 color = vice_sample_base_color(input);
    color.a = vice_smoothed_mask(color.a);
    return vice_shade_coated_surface(input, color, orm_texture.Sample(material_sampler, input.uv),
        vice_surface_normal(input, front_face), 0.0, .12, true, false, float3(0.0, 0.0, 0.0));
}

float4 vice_masked_hair_card_fs(VertexOut input, bool front_face : SV_IsFrontFace) : SV_Target0 {
    float4 color = vice_sample_base_color(input);
    color.a = vice_smoothed_mask(color.a);
    const float3 normal = vice_surface_normal(input, front_face);
    return vice_shade_coated_surface(input, color, orm_texture.Sample(material_sampler, input.uv),
        normal, 0.0, .12, false, false, vice_ribbon_strand_axis(input, normal), true);
}

// A material instance supplies a continuous depth field in vertex red, wave
// slopes in its normal map, and the medium color and extinction in base_color.
static const float VICE_WATER_IOR = 1.333;

float vice_water_fresnel(float incident, float transmitted) {
    const float s = (incident - VICE_WATER_IOR * transmitted) /
                    (incident + VICE_WATER_IOR * transmitted);
    const float p = (VICE_WATER_IOR * incident - transmitted) /
                    (VICE_WATER_IOR * incident + transmitted);
    return 0.5 * (s * s + p * p);
}

float2 vice_water_rain_slope(float2 uv, float phase) {
    // One independent impact per cell per clock second. Keep rings inside
    // their cells and damp both the start and end of each impact.
    const float2 grid = uv * 10.0;
    const float2 cell = floor(grid);
    const float2 seed = frac(sin(float2(dot(cell, float2(127.1, 311.7)),
                                        dot(cell, float2(269.5, 183.3)))) * 43758.5453);
    const float clock = phase * 64.0 + seed.x;
    const float age = frac(clock);
    const float event = floor(clock) - (clock >= 64.0 ? 64.0 : 0.0);
    const float2 center = 0.5 + (frac(seed + event * float2(0.618034, 0.414214)) - 0.5) * 0.30;
    const float2 offset = frac(grid) - center;
    const float radius = length(offset);
    const float wave = radius - 0.30 * age;
    const float footprint = max(length(ddx(grid)), length(ddy(grid)));
    const float attenuation = 1.0 - smoothstep(0.028, 0.075, footprint);
    const float envelope = (1.0 - smoothstep(0.012, 0.048, abs(wave))) *
                           smoothstep(0.0, 0.08, age) * (1.0 - smoothstep(0.42, 0.92, age));
    return offset / max(radius, 0.001) * (0.23 * cos(wave * 124.0) * envelope * attenuation);
}

float3 vice_water_normal(VertexOut input, float depth_metres, bool raining) {
    const float phase = atmosphere_secondary.w;
    const float2 uv = input.uv;
    const float2 crossed = float2(-uv.y, uv.x);
    const float2 broad = normal_texture.Sample(material_sampler, uv + phase * float2(3.0, 1.0)).xy * 2.0 - 1.0;
    const float2 fine = normal_texture.Sample(material_sampler, crossed * 2.17 + phase * float2(-2.0, 5.0)).xy * 2.0 - 1.0;
    const float2 capillary = normal_texture.Sample(material_sampler, uv * 5.41 + phase * float2(7.0, -3.0)).xy * 2.0 - 1.0;
    const float shore = smoothstep(0.0, 0.48, depth_metres);
    const float2 wind = (0.55 * broad + 0.33 * float2(fine.y, -fine.x)) * shore
                      + 0.12 * capillary;
    const float2 impact = raining ? vice_water_rain_slope(uv, phase) : 0.0;
    const float2 slope = wind + impact * smoothstep(0.0, 0.12, depth_metres);
    return vice_tangent_space_normal(input, float3(slope, 1.0), true);
}

// Water's Fresnel is integrated explicitly. The ordinary PBR probe helper
// already applies a Schlick split-sum factor and would replace that response.
float3 vice_water_environment(
    Texture2D<float4> irradiance_map, Texture2D<float4> reflection_map,
    float4 metadata, float4x4 probe_from_model, float4 probe_extents, float4 probe_rotation,
    float3 model_position, float3 normal, float3 reflection_direction, float roughness_value,
    float reflectance, float3 scattering, out float3 reflected_radiance
) {
    reflected_radiance = 0.0;
    if (metadata.x <= 0.0 || metadata.w <= 0.0) return 0.0;
    const float3 projected = vice_box_project_direction(
        model_position, reflection_direction, probe_from_model, probe_extents, probe_rotation);
    const float weight = metadata.x * metadata.w;
    const float3 irradiance = irradiance_map.Sample(
        environment_sampler, vice_environment_uv(normal, metadata.y)).rgb;
    reflected_radiance = reflection_map.SampleLevel(
        environment_sampler, vice_environment_uv(projected, metadata.y),
        roughness_value * metadata.z).rgb * (reflectance * weight);
    return irradiance * scattering * (weight / VICE_PI);
}

float4 vice_shade_water(VertexOut input, bool raining) {
    const float3 geometric_normal = normalize(input.world_normal);
    const float3 view = normalize(camera_position.xyz - input.world_position);
    const float depth_metres = 4.0 * saturate(input.color.r);
    const float3 normal = vice_water_normal(input, depth_metres, raining);
    const float incident = saturate(dot(normal, view));
    const float transmitted = sqrt(1.0 - (1.0 - incident * incident) / (VICE_WATER_IOR * VICE_WATER_IOR));
    const float reflectance = vice_water_fresnel(incident, transmitted);
    const float4 medium = base_color_texture.Sample(material_sampler, input.uv) * base_color;
    const float extinction_per_metre = 4.0 * saturate(medium.a);
    const float transmittance = exp(-extinction_per_metre * depth_metres / transmitted);
    const float surface_transmission = (1.0 - reflectance) * transmittance;
    const float opacity = 1.0 - surface_transmission;
    const float3 reflection = reflect(-view, normal);
    // Fine slopes at grazing incidence can point into the water. Keep those
    // reflected rays in the upper hemisphere of the mean water surface.
    const float3 sky_ray = normalize(reflection + geometric_normal * max(0.002 - dot(reflection, geometric_normal), 0.0));
    const float3 scattering = (1.0 - reflectance) * (1.0 - transmittance) * max(medium.rgb, 0.0);
    const float wave_roughness = saturate(roughness * orm_texture.Sample(material_sampler, input.uv).g);
    float3 reflection_0, reflection_1, reflection_2;
    const float3 environment_diffuse =
        vice_water_environment(environment_irradiance_0, environment_specular_0,
            environment_metadata, environment_probe_from_model_0, environment_probe_half_extents_0,
            environment_probe_rotation_0, input.model_position, normal, sky_ray, wave_roughness,
            reflectance, scattering, reflection_0) +
        vice_water_environment(environment_irradiance_1, environment_specular_1,
            environment_secondary_metadata, environment_probe_from_model_1, environment_probe_half_extents_1,
            environment_probe_rotation_1, input.model_position, normal, sky_ray, wave_roughness,
            reflectance, scattering, reflection_1) +
        vice_water_environment(environment_irradiance_2, environment_specular_2,
            environment_tertiary_metadata, environment_probe_from_model_2, environment_probe_half_extents_2,
            environment_probe_rotation_2, input.model_position, normal, sky_ray, wave_roughness,
            reflectance, scattering, reflection_2);
    const float3 reflected_radiance = reflection_0 + reflection_1 + reflection_2;
    const uint lighting_view = (uint)ambient_occlusion_metadata.w;
    if (lighting_view == 1) return float4(medium.rgb, 1.0);
    if (lighting_view == 2) return float4(normal, 1.0);
    if (lighting_view == 3) return float4(wave_roughness, 0.0, 1.0, 1.0);
    if (lighting_view == 8) return float4(environment_diffuse, 1.0);
    if (lighting_view == 10) return float4(reflected_radiance, 1.0);
    if (lighting_view != 0) return float4(0.0, 0.0, 0.0, 1.0);
    const float3 environment = environment_diffuse + reflected_radiance;
    const float3 emission = emissive_texture.Sample(material_sampler, input.uv).rgb *
                            emissive_color.rgb * emissive_intensity * opacity;
    // The v5 material path uses straight alpha and preserves opaque depth.
    return float4((environment + emission) / max(opacity, 1e-5), opacity);
}

float4 vice_water_surface_fs(VertexOut input) : SV_Target0 {
    return vice_shade_water(input, false);
}

float4 vice_rain_water_surface_fs(VertexOut input) : SV_Target0 {
    return vice_shade_water(input, true);
}
