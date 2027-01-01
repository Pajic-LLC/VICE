#pragma once

#include <vice/render/rhi.hpp>

#include <array>
#include <string_view>

namespace vice::runtime::detail {

constexpr render::ShaderBindingKey bloom_constants_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey bloom_source_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

// Previous frame's adapted exposure (1x1), bound for highlight extraction so
// the bloom threshold follows the eye's adaptation. Daylight stays unchanged.
constexpr render::ShaderBindingKey bloom_exposure_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 2,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey bloom_texture_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 1,
    .space = 0,
    .array_element = 0,
};

constexpr render::ShaderBindingKey bloom_sampler_binding{
    .register_class = render::ShaderRegisterClass::sampler,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

static constexpr std::array bloom_single_fragment_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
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
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::sampler,
        .binding = 0,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
};

static constexpr std::array bloom_extract_fragment_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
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
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::sampler,
        .binding = 0,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
};

static constexpr std::array bloom_composite_fragment_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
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
        .binding = 2,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::sampler,
        .binding = 0,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
};

inline constexpr std::string_view bloom_hlsl_source = R"(
cbuffer BloomFrame : register(b0) {
    float4 bloom_data0;
    float4 bloom_data1;
};
Texture2D<float4> source_color : register(t0);
Texture2D<float4> bloom_color : register(t1);
Texture2D<float4> bloom_exposure : register(t2);
SamplerState bloom_sampler : register(s0);

struct BloomVertexOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

BloomVertexOut vice_runtime_bloom_vs(uint vertex_id : SV_VertexID) {
    const float2 uvs[3] = {
        float2(0.0, 0.0),
        float2(2.0, 0.0),
        float2(0.0, 2.0)
    };
    BloomVertexOut output;
    output.uv = uvs[vertex_id];
    output.position = float4(
        output.uv.x * 2.0 - 1.0,
        1.0 - output.uv.y * 2.0,
        0.0,
        1.0
    );
    return output;
}

float3 vice_bloom_extract(float3 color, float glare_exposure) {
    color = max(color, 0.0);
    const float brightness = max(color.r, max(color.g, color.b));
    const float configured = max(bloom_data0.z, 0.0);
    // Dark-adapted eyes see glare around sources well below the daylight
    // threshold. Scale relative to the configured threshold so authored
    // settings keep their proportions: default 1.35 falls to 0.25 at night.
    const float night = saturate((glare_exposure - 1.72) / (8.0 - 1.72));
    const float threshold = configured * lerp(1.0, 0.25 / 1.35, night);
    const float knee = max(threshold * saturate(bloom_data0.w), 0.00001);
    float soft = brightness - threshold + knee;
    soft = clamp(soft, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee + 0.00001);
    const float contribution = max(brightness - threshold, soft);
    return color * (contribution / max(brightness, 0.00001));
}

// Exposure-relative extraction. The threshold applies to displayed brightness
// (HDR * adapted exposure), and the extracted excess is divided back into HDR
// so the later tonemap exposure scales it once. While exposure stays inside the
// daylight range (<= 1.72) the factor is 1 and the result is identical to the
// raw-HDR threshold. At night the adapted exposure lifts the moon disc and
// bright points over the threshold, giving a subtle glare.
float vice_bloom_glare_exposure() {
    const float adapted = bloom_exposure.Load(int3(0, 0, 0)).x;
    if (!(adapted > 1.72)) return 1.0;
    return min(adapted, 128.0);
}

float4 vice_runtime_bloom_extract_fs(BloomVertexOut input) : SV_Target0 {
    const float glare_exposure = vice_bloom_glare_exposure();
    const float3 color = source_color.Sample(bloom_sampler, input.uv).rgb * glare_exposure;
    return float4(vice_bloom_extract(color, glare_exposure) / glare_exposure, 1.0);
}

float4 vice_runtime_bloom_blur_fs(BloomVertexOut input) : SV_Target0 {
    const float2 direction = bloom_data1.yz;
    const float2 texel = bloom_data0.xy * direction;
    float3 color = source_color.Sample(bloom_sampler, input.uv).rgb * 0.2270270270;
    color += source_color.Sample(bloom_sampler, input.uv + texel * 1.3846153846).rgb * 0.3162162162;
    color += source_color.Sample(bloom_sampler, input.uv - texel * 1.3846153846).rgb * 0.3162162162;
    color += source_color.Sample(bloom_sampler, input.uv + texel * 3.2307692308).rgb * 0.0702702703;
    color += source_color.Sample(bloom_sampler, input.uv - texel * 3.2307692308).rgb * 0.0702702703;
    // At night, add a wider scattering lobe around bright points. Daylight
    // retains the original narrow kernel exactly.
    const float adapted = bloom_exposure.Load(int3(0, 0, 0)).x;
    if (adapted > 1.72) {
        const float night = saturate((adapted - 1.72) / (8.0 - 1.72));
        float3 wide = source_color.Sample(bloom_sampler, input.uv).rgb * 0.20;
        wide += (source_color.Sample(bloom_sampler, input.uv + texel * 2.0).rgb +
                 source_color.Sample(bloom_sampler, input.uv - texel * 2.0).rgb) * 0.17;
        wide += (source_color.Sample(bloom_sampler, input.uv + texel * 4.5).rgb +
                 source_color.Sample(bloom_sampler, input.uv - texel * 4.5).rgb) * 0.12;
        wide += (source_color.Sample(bloom_sampler, input.uv + texel * 7.0).rgb +
                 source_color.Sample(bloom_sampler, input.uv - texel * 7.0).rgb) * 0.07;
        wide += (source_color.Sample(bloom_sampler, input.uv + texel * 10.0).rgb +
                 source_color.Sample(bloom_sampler, input.uv - texel * 10.0).rgb) * 0.04;
        color = lerp(color, wide, 0.5 * night);
    }
    return float4(max(color, 0.0), 1.0);
}

float4 vice_runtime_bloom_composite_fs(BloomVertexOut input) : SV_Target0 {
    const float3 scene = max(source_color.Sample(bloom_sampler, input.uv).rgb, 0.0);
    const float3 bloom = max(bloom_color.Sample(bloom_sampler, input.uv).rgb, 0.0);
    return float4(scene + bloom * max(bloom_data1.x, 0.0), 1.0);
}
)";

inline constexpr std::string_view bloom_metal_source = R"(
#include <metal_stdlib>
using namespace metal;

struct BloomFrame {
    float4 bloom_data0;
    float4 bloom_data1;
};

struct BloomVertexOut {
    float4 position [[position]];
    float2 uv;
};

vertex BloomVertexOut vice_runtime_bloom_vs(uint vertex_id [[vertex_id]]) {
    constexpr float2 uvs[3] = {
        float2(0.0, 0.0),
        float2(2.0, 0.0),
        float2(0.0, 2.0)
    };
    BloomVertexOut output;
    output.uv = uvs[vertex_id];
    output.position = float4(
        output.uv.x * 2.0 - 1.0,
        1.0 - output.uv.y * 2.0,
        0.0,
        1.0
    );
    return output;
}

float3 vice_bloom_extract(float3 color, constant BloomFrame& frame, float glare_exposure) {
    color = max(color, float3(0.0));
    const float brightness = max(color.r, max(color.g, color.b));
    const float configured = max(frame.bloom_data0.z, 0.0);
    const float night = clamp((glare_exposure - 1.72f) / (8.0f - 1.72f), 0.0f, 1.0f);
    const float threshold = configured * mix(1.0f, 0.25f / 1.35f, night);
    const float knee = max(threshold * clamp(frame.bloom_data0.w, 0.0, 1.0), 0.00001);
    float soft = brightness - threshold + knee;
    soft = clamp(soft, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee + 0.00001);
    const float contribution = max(brightness - threshold, soft);
    return color * (contribution / max(brightness, 0.00001));
}

float vice_bloom_glare_exposure(texture2d<float> bloom_exposure) {
    const float adapted = bloom_exposure.read(uint2(0)).x;
    if (!(adapted > 1.72f)) return 1.0f;
    return min(adapted, 128.0f);
}

fragment float4 vice_runtime_bloom_extract_fs(
    BloomVertexOut input [[stage_in]],
    constant BloomFrame& frame [[buffer(0)]],
    texture2d<float> source_color [[texture(0)]],
    texture2d<float> bloom_exposure [[texture(2)]],
    sampler bloom_sampler [[sampler(0)]]) {
    const float glare_exposure = vice_bloom_glare_exposure(bloom_exposure);
    const float3 color = source_color.sample(bloom_sampler, input.uv).rgb * glare_exposure;
    return float4(vice_bloom_extract(color, frame, glare_exposure) / glare_exposure, 1.0);
}

fragment float4 vice_runtime_bloom_blur_fs(
    BloomVertexOut input [[stage_in]],
    constant BloomFrame& frame [[buffer(0)]],
    texture2d<float> source_color [[texture(0)]],
    texture2d<float> bloom_exposure [[texture(2)]],
    sampler bloom_sampler [[sampler(0)]]) {
    const float2 direction = frame.bloom_data1.yz;
    const float2 texel = frame.bloom_data0.xy * direction;
    float3 color = source_color.sample(bloom_sampler, input.uv).rgb * 0.2270270270;
    color += source_color.sample(bloom_sampler, input.uv + texel * 1.3846153846).rgb * 0.3162162162;
    color += source_color.sample(bloom_sampler, input.uv - texel * 1.3846153846).rgb * 0.3162162162;
    color += source_color.sample(bloom_sampler, input.uv + texel * 3.2307692308).rgb * 0.0702702703;
    color += source_color.sample(bloom_sampler, input.uv - texel * 3.2307692308).rgb * 0.0702702703;
    const float adapted = bloom_exposure.read(uint2(0)).x;
    if (adapted > 1.72f) {
        const float night = clamp((adapted - 1.72f) / (8.0f - 1.72f), 0.0f, 1.0f);
        float3 wide = source_color.sample(bloom_sampler, input.uv).rgb * 0.20f;
        wide += (source_color.sample(bloom_sampler, input.uv + texel * 2.0f).rgb +
                 source_color.sample(bloom_sampler, input.uv - texel * 2.0f).rgb) * 0.17f;
        wide += (source_color.sample(bloom_sampler, input.uv + texel * 4.5f).rgb +
                 source_color.sample(bloom_sampler, input.uv - texel * 4.5f).rgb) * 0.12f;
        wide += (source_color.sample(bloom_sampler, input.uv + texel * 7.0f).rgb +
                 source_color.sample(bloom_sampler, input.uv - texel * 7.0f).rgb) * 0.07f;
        wide += (source_color.sample(bloom_sampler, input.uv + texel * 10.0f).rgb +
                 source_color.sample(bloom_sampler, input.uv - texel * 10.0f).rgb) * 0.04f;
        color = mix(color, wide, 0.5f * night);
    }
    return float4(max(color, float3(0.0)), 1.0);
}

fragment float4 vice_runtime_bloom_composite_fs(
    BloomVertexOut input [[stage_in]],
    constant BloomFrame& frame [[buffer(0)]],
    texture2d<float> source_color [[texture(0)]],
    texture2d<float> bloom_color [[texture(1)]],
    texture2d<float> bloom_exposure [[texture(2)]],
    sampler bloom_sampler [[sampler(0)]]) {
    const float3 scene = max(source_color.sample(bloom_sampler, input.uv).rgb, float3(0.0));
    const float3 bloom = max(bloom_color.sample(bloom_sampler, input.uv).rgb, float3(0.0));
    return float4(scene + bloom * max(frame.bloom_data1.x, 0.0), 1.0);
}
)";

} // namespace vice::runtime::detail
