#pragma once
#include <string_view>
namespace vice::runtime::detail {
inline constexpr std::string_view gpu_shadow_hlsl_source = R"(
#pragma pack_matrix(column_major)
float4 vice_shadow_clear_vs(uint id: SV_VertexID) : SV_Position {
    return float4(id==1 ? 3.0 : -1.0, id==2 ? 3.0 : -1.0, 1.0, 1.0);
}
cbuffer ShadowFrame : register(b0) {
    float4x4 view_projection;
};
StructuredBuffer<float4x4> instance_models : register(t1);
StructuredBuffer<uint> compacted_instance_indices : register(t2);
struct VertexIn {
    float3 position : POSITION0;
};
float4 vice_runtime_gpu_shadow_vs(VertexIn input, uint instance_id : SV_InstanceID) : SV_Position {
    const uint scene_instance = compacted_instance_indices[instance_id];
    const float4 world_position = mul(
        instance_models[scene_instance],
        float4(input.position, 1.0)
    );
    return mul(view_projection, world_position);
}

struct MaskedVertexIn {
    float3 position : POSITION0;
    float2 uv : TEXCOORD0;
};
struct MaskedDepthVertex {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};
MaskedDepthVertex vice_runtime_masked_shadow_vs(MaskedVertexIn input, uint instance_id : SV_InstanceID) {
    MaskedDepthVertex output;
    const uint scene_instance = compacted_instance_indices[instance_id];
    const float4 world_position = mul(instance_models[scene_instance], float4(input.position, 1.0));
    output.position = mul(view_projection, world_position);
    output.uv = input.uv;
    return output;
}
cbuffer MaskColor : register(b1) { float4 base_color; };
Texture2D<float4> opacity_source : register(t0);
SamplerState opacity_sampler : register(s0);
void vice_runtime_masked_shadow_fs(MaskedDepthVertex input) {
    clip(opacity_source.Sample(opacity_sampler, input.uv).a * base_color.a - 0.5);
}

)";

inline constexpr std::string_view gpu_shadow_metal_source = R"(
#include <metal_stdlib>
using namespace metal;
vertex float4 vice_shadow_clear_vs(uint id [[vertex_id]]) {
    return float4(id==1 ? 3.0 : -1.0, id==2 ? 3.0 : -1.0, 1.0, 1.0);
}
struct ShadowFrame {
    float4x4 view_projection;
};
struct VertexIn {
    float3 position [[attribute(11)]];
};
vertex float4 vice_runtime_gpu_shadow_vs(
    VertexIn input [[stage_in]],
    constant ShadowFrame& frame [[buffer(0)]],
    device const float4x4* instance_models [[buffer(1)]],
    device const uint* compacted_instance_indices [[buffer(2)]],
    uint instance_id [[instance_id]]) {
    const uint scene_instance = compacted_instance_indices[instance_id];
    // Match the color/motion shaders and HLSL: transform the vertex to world
    // first. (VP * model) * vertex rounds differently from VP * (model * vertex)
    // and can reject visible color/motion fragments against prepass depth.
    const float4 world_position = instance_models[scene_instance] * float4(input.position, 1.0);
    return frame.view_projection * world_position;
}

struct MaskedVertexIn {
    float3 position [[attribute(11)]];
    float2 uv [[attribute(14)]];
};
struct MaskedDepthVertex {
    float4 position [[position]];
    float2 uv;
};
vertex MaskedDepthVertex vice_runtime_masked_shadow_vs(
    MaskedVertexIn input [[stage_in]],
    constant ShadowFrame& frame [[buffer(0)]],
    device const float4x4* instance_models [[buffer(1)]],
    device const uint* compacted_instance_indices [[buffer(2)]],
    uint instance_id [[instance_id]]) {
    const uint scene_instance = compacted_instance_indices[instance_id];
    const float4 world_position = instance_models[scene_instance] * float4(input.position, 1.0);
    return {frame.view_projection * world_position, input.uv};
}
fragment void vice_runtime_masked_shadow_fs(
    MaskedDepthVertex input [[stage_in]],
    constant float4& base_color [[buffer(1)]],
    texture2d<float> opacity_source [[texture(0)]],
    sampler opacity_sampler [[sampler(0)]]) {
    if (opacity_source.sample(opacity_sampler, input.uv).a * base_color.a < 0.5) {
        discard_fragment();
    }
}

)";

}
