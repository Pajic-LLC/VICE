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
    std::array<render::ShaderResourceBindingDesc, fallback_fragment_resources.size() + 5> bindings{};
    for (std::size_t i = 0; i < fallback_fragment_resources.size(); ++i) bindings[i] = fallback_fragment_resources[i];
    bindings[fallback_fragment_resources.size()] = {.register_class=render::ShaderRegisterClass::shader_resource,.binding=7,.space=0,.count=1,.unbounded=false};
    bindings[fallback_fragment_resources.size() + 1] = {.register_class=render::ShaderRegisterClass::shader_resource,.binding=8,.space=0,.count=1,.unbounded=false};
    bindings[fallback_fragment_resources.size() + 2] = {.register_class=render::ShaderRegisterClass::shader_resource,.binding=9,.space=0,.count=1,.unbounded=false};
    bindings[fallback_fragment_resources.size() + 3] = {.register_class=render::ShaderRegisterClass::shader_resource,.binding=10,.space=0,.count=1,.unbounded=false};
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
float visibility(float3 world, float ndotl) {
    if(shadow_metadata.x < 0.5) return 1;
    float depth = dot(world-camera_position.xyz,camera_forward.xyz);
    uint cascade = depth > shadow_splits.x ? (depth > shadow_splits.y ? (depth > shadow_splits.z ? 3 : 2) : 1) : 0;
    if(depth > shadow_splits.w) return 1;
    float4 clip = mul(shadow_matrices[cascade],float4(world,1));
    float3 p = clip.xyz / clip.w;
    float2 uv = float2(p.x*.5+.5,.5-p.y*.5);
    if(any(uv<0)||any(uv>1)||p.z<0||p.z>1) return 1;
    float bias = shadow_metadata.w * (1.0 + 2.0*(1.0-ndotl));
    float result=0;
    for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x)
        result += p.z-bias <= shadow_depth(cascade,uv+float2(x,y)*shadow_metadata.z) ? 1.0 : 0.0;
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
        float shadow=(shadow_metadata.x>.5 && i==(uint)shadow_metadata.y) ? visibility(input.world,ndotl) : 1;
        if(shadow_metadata.x>.5 && i==(uint)shadow_metadata.y) directional_visibility=shadow;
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
    if (density > 0.0 && distance_to_camera > 0.0001) {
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
        float sun_intensity = 4.2;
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
float visibility(float3 world,float ndotl,constant SceneFrame& f,depth2d<float> s0,depth2d<float> s1,depth2d<float> s2,depth2d<float> s3,sampler samp) {
    if(f.shadow_metadata.x<.5) return 1;
    float depth=dot(world-f.camera_position.xyz,f.camera_forward.xyz);
    uint cascade=depth>f.shadow_splits.x ? (depth>f.shadow_splits.y ? (depth>f.shadow_splits.z ? 3 : 2) : 1) : 0;
    if(depth>f.shadow_splits.w) return 1;
    float4 clip=f.shadow_matrices[cascade]*float4(world,1);
    float3 p=clip.xyz/clip.w;
    float2 uv=float2(p.x*.5+.5,.5-p.y*.5);
    if(any(uv<0)||any(uv>1)||p.z<0||p.z>1) return 1;
    float bias=f.shadow_metadata.w*(1+2*(1-ndotl));
    float result=0;
    for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x)
        result += p.z-bias<=shadow_depth(cascade,uv+float2(x,y)*f.shadow_metadata.z,s0,s1,s2,s3,samp) ? 1.0 : 0.0;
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
fragment float4 vice_runtime_mesh_fs(VertexOut input [[stage_in]],constant SceneFrame& f [[buffer(0)]],depth2d<float> s0 [[texture(3)]],depth2d<float> s1 [[texture(4)]],depth2d<float> s2 [[texture(5)]],depth2d<float> s3 [[texture(6)]],sampler samp [[sampler(1)]], texture2d<float> env_irradiance [[texture(7)]], texture2d<float> env_specular [[texture(8)]], texture2d<float> env_brdf [[texture(9)]], texture2d<float> ssr_radiance [[texture(10)]], sampler env_sampler [[sampler(2)]]) {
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
        float shadow=(f.shadow_metadata.x>.5 && i==uint(f.shadow_metadata.y)) ? visibility(input.world,ndotl,f,s0,s1,s2,s3,samp) : 1;
        if(f.shadow_metadata.x>.5 && i==uint(f.shadow_metadata.y)) directional_visibility=shadow;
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
    if (density > 0.0f && distance_to_camera > 0.0001f) {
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
        float sun_intensity = 4.2f;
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
    return float4(surface,1);
}
)";
}
