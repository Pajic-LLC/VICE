#pragma once

#include <vice/render/rhi.hpp>

#include <array>
#include <string_view>

namespace vice::runtime::detail {

inline constexpr render::ShaderBindingKey taa_constants_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};

inline constexpr render::ShaderBindingKey taa_current_color_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};
inline constexpr render::ShaderBindingKey taa_history_color_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 1,
    .space = 0,
    .array_element = 0,
};
inline constexpr render::ShaderBindingKey taa_motion_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 2,
    .space = 0,
    .array_element = 0,
};
inline constexpr render::ShaderBindingKey taa_current_depth_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 3,
    .space = 0,
    .array_element = 0,
};
inline constexpr render::ShaderBindingKey taa_previous_depth_binding{
    .register_class = render::ShaderRegisterClass::shader_resource,
    .binding = 4,
    .space = 0,
    .array_element = 0,
};
inline constexpr render::ShaderBindingKey taa_linear_sampler_binding{
    .register_class = render::ShaderRegisterClass::sampler,
    .binding = 0,
    .space = 0,
    .array_element = 0,
};
inline constexpr render::ShaderBindingKey taa_point_sampler_binding{
    .register_class = render::ShaderRegisterClass::sampler,
    .binding = 1,
    .space = 0,
    .array_element = 0,
};

inline constexpr std::array taa_fragment_resources{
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
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 3,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::shader_resource,
        .binding = 4,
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
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::sampler,
        .binding = 1,
        .space = 0,
        .count = 1,
        .unbounded = false,
    },
};

inline constexpr std::string_view taa_hlsl_source = R"(
cbuffer TaaFrame : register(b0) {
    float4 taa_data0;
    float4 taa_data1;
    float4 depth_range_tolerance;
    float4 current_jitter;
};
Texture2D<float4> current_color : register(t0);
Texture2D<float4> history_color : register(t1);
Texture2D<float4> motion_vectors : register(t2);
Texture2D<float> current_depth : register(t3);
Texture2D<float> previous_depth : register(t4);
SamplerState linear_sampler : register(s0);
SamplerState point_sampler : register(s1);

struct TaaVertexOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

TaaVertexOut vice_runtime_taa_vs(uint vertex_id : SV_VertexID) {
    const float2 uvs[3] = {
        float2(0.0, 0.0),
        float2(2.0, 0.0),
        float2(0.0, 2.0)
    };
    TaaVertexOut output;
    output.uv = uvs[vertex_id];
    output.position = float4(
        output.uv.x * 2.0 - 1.0,
        1.0 - output.uv.y * 2.0,
        0.0,
        1.0
    );
    return output;
}

float4 vice_runtime_taa_fs(TaaVertexOut input) : SV_Target0 {
    const float2 texel = taa_data0.xy;
    const float base_history_weight = taa_data0.z;
    const float relative_tolerance = taa_data0.w;
    const float2 depth_range = depth_range_tolerance.xy;
    const bool history_valid = taa_data1.x > 0.5;
    const float motion_rejection = taa_data1.y;
    const float2 uv = input.uv;
    float4 current = current_color.SampleLevel(linear_sampler, uv, 0.0);
    // Match the translucent sample to the unjittered output grid only near
    // real coverage edges. Opaque pixels and uniform glass are unaffected.
    // Do not drag a neighboring cutout into freshly uncovered pixels.
    if (depth_range_tolerance.w > 0.5 && current.a > 0.0 &&
        any(current_jitter.xy != 0.0)) {
        const float4 aligned = current_color.SampleLevel(linear_sampler, uv + current_jitter.xy, 0.0);
        const float coverage_edge = saturate((abs(current.a - aligned.a) - 1.0 / 255.0) * 32.0);
        const float visible_coverage = saturate(current.a * 8.0);
        current.rgb = lerp(current.rgb, aligned.rgb, coverage_edge * visible_coverage);
    }
    if (!history_valid) return current;

    const float4 motion = motion_vectors.SampleLevel(point_sampler, uv, 0.0);
    // Scene depth is stored on the jittered sample grid. Resolved history is
    // accumulated on the output pixel grid, where projection jitter is not motion.
    const float2 velocity = motion.xy - (motion.a > 0.5 ? taa_data1.zw : float2(0.0, 0.0));
    const float2 history_uv = uv - velocity;
    const float2 previous_depth_uv = uv - motion.xy;
    if (any(history_uv < 0.0) || any(history_uv > 1.0) ||
        any(previous_depth_uv < 0.0) || any(previous_depth_uv > 1.0)) {
        return current;
    }

    const float current_z = current_depth.SampleLevel(point_sampler, uv, 0.0);
    const float previous_z = previous_depth.SampleLevel(point_sampler, previous_depth_uv, 0.0);
    // Compare the reprojected surface in metres. Device depth is nearly
    // flat at distance, where a fixed clip-space threshold accepts walls
    // behind a just-disoccluded piece of furniture.
    const bool current_background = current_z >= .999999;
    const bool previous_background = previous_z >= .999999;
    if (current_background != previous_background) return current;
    if (!current_background) {
        const float numerator = depth_range.x * depth_range.y;
        const float denominator_scale = depth_range.y - depth_range.x;
        const float previous_distance = numerator / max(depth_range.y - previous_z * denominator_scale, 1e-5);
        const float expected_distance = motion.a > 0.5 ? motion.z :
            numerator / max(depth_range.y - current_z * denominator_scale, 1e-5);
        const float tolerance = max(depth_range_tolerance.z, relative_tolerance * expected_distance);
        if (expected_distance <= 0.0 || abs(expected_distance - previous_distance) > tolerance) return current;
    }

    float3 neighborhood_min = current.rgb;
    float3 neighborhood_max = current.rgb;
    [unroll]
    for (int y = -1; y <= 1; ++y) {
        [unroll]
        for (int x = -1; x <= 1; ++x) {
            const float2 sample_uv = uv + float2((float)x, (float)y) * texel;
            const float3 sample_color = current_color.SampleLevel(
                point_sampler,
                sample_uv,
                0.0
            ).rgb;
            neighborhood_min = min(neighborhood_min, sample_color);
            neighborhood_max = max(neighborhood_max, sample_color);
        }
    }

    // Reconstruct reprojected history with cubic weights so repeated
    // fractional-pixel reprojection does not progressively blur the image.
    const float2 center = floor(history_uv / texel - 0.5) + 0.5;
    const float2 f = history_uv / texel - center;
    const float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    const float2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    const float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    const float2 w3 = f * f * (-0.5 + 0.5 * f);
    const float2 middle = w1 + w2;
    const float2 uv_middle = (center + w2 / middle) * texel;
    const float2 uv_low = (center - 1.0) * texel;
    const float2 uv_high = (center + 2.0) * texel;
    const float weight_center = middle.x * middle.y;
    const float weight_left = w0.x * middle.y;
    const float weight_right = w3.x * middle.y;
    const float weight_top = middle.x * w0.y;
    const float weight_bottom = middle.x * w3.y;
    const float weight_sum = weight_center + weight_left + weight_right + weight_top + weight_bottom;
    const float3 history_color_filtered = (
        history_color.SampleLevel(linear_sampler, uv_middle, 0.0).rgb * weight_center +
        history_color.SampleLevel(linear_sampler, float2(uv_low.x, uv_middle.y), 0.0).rgb * weight_left +
        history_color.SampleLevel(linear_sampler, float2(uv_high.x, uv_middle.y), 0.0).rgb * weight_right +
        history_color.SampleLevel(linear_sampler, float2(uv_middle.x, uv_low.y), 0.0).rgb * weight_top +
        history_color.SampleLevel(linear_sampler, float2(uv_middle.x, uv_high.y), 0.0).rgb * weight_bottom
    ) / weight_sum;
    const float3 history = clamp(history_color_filtered, neighborhood_min, neighborhood_max);
    const float motion_factor = saturate(1.0 - length(velocity) * motion_rejection);
    float history_weight = base_history_weight * motion_factor;
    if (depth_range_tolerance.w > 0.5) {
        // The opaque motion field may reproject the background through a
        // moving translucent silhouette. Use present and historical coverage
        // to shorten the lifetime of that mixed history, including trailing
        // pixels where the current coverage is already zero.
        const float previous_coverage = history_color.SampleLevel(linear_sampler, history_uv, 0.0).a;
        const float coverage = saturate(max(current.a, previous_coverage));
        const float coverage_change = abs(current.a - previous_coverage);
        const float movement = saturate(length(velocity / texel) * 0.65);
        const float reactivity = max(0.60 * coverage * movement,
            coverage_change * (0.35 + 0.65 * movement));
        history_weight *= 1.0 - saturate(reactivity);
    }
    return float4(lerp(current.rgb, history, history_weight), current.a);
}
)";

inline constexpr std::string_view taa_metal_source = R"(
#include <metal_stdlib>
using namespace metal;

struct TaaFrame {
    float4 taa_data0;
    float4 taa_data1;
    float4 depth_range_tolerance;
    float4 current_jitter;
};
struct TaaVertexOut {
    float4 position [[position]];
    float2 uv;
};

vertex TaaVertexOut vice_runtime_taa_vs(uint vertex_id [[vertex_id]]) {
    constexpr float2 uvs[3] = {
        float2(0.0, 0.0),
        float2(2.0, 0.0),
        float2(0.0, 2.0)
    };
    TaaVertexOut output;
    output.uv = uvs[vertex_id];
    output.position = float4(
        output.uv.x * 2.0 - 1.0,
        1.0 - output.uv.y * 2.0,
        0.0,
        1.0
    );
    return output;
}

fragment float4 vice_runtime_taa_fs(
    TaaVertexOut input [[stage_in]],
    constant TaaFrame& frame [[buffer(0)]],
    texture2d<float> current_color [[texture(0)]],
    texture2d<float> history_color [[texture(1)]],
    texture2d<float> motion_vectors [[texture(2)]],
    depth2d<float> current_depth [[texture(3)]],
    depth2d<float> previous_depth [[texture(4)]],
    sampler linear_sampler [[sampler(0)]],
    sampler point_sampler [[sampler(1)]]) {
    const float2 texel = frame.taa_data0.xy;
    const float base_history_weight = frame.taa_data0.z;
    const float relative_tolerance = frame.taa_data0.w;
    const float2 depth_range = frame.depth_range_tolerance.xy;
    const bool history_valid = frame.taa_data1.x > 0.5;
    const float motion_rejection = frame.taa_data1.y;
    const float2 uv = input.uv;
    float4 current = current_color.sample(linear_sampler, uv);
    // Match the translucent sample to the unjittered output grid only near
    // real coverage edges. Opaque pixels and uniform glass are unaffected.
    // Do not drag a neighboring cutout into freshly uncovered pixels.
    if (frame.depth_range_tolerance.w > 0.5 && current.a > 0.0 &&
        any(frame.current_jitter.xy != 0.0)) {
        const float4 aligned = current_color.sample(linear_sampler, uv + frame.current_jitter.xy);
        const float coverage_edge = metal::saturate((abs(current.a - aligned.a) - 1.0 / 255.0) * 32.0);
        const float visible_coverage = metal::saturate(current.a * 8.0);
        current.rgb = mix(current.rgb, aligned.rgb, coverage_edge * visible_coverage);
    }
    if (!history_valid) return current;

    const float4 motion = motion_vectors.sample(point_sampler, uv);
    // Scene depth is stored on the jittered sample grid. Resolved history is
    // accumulated on the output pixel grid, where projection jitter is not motion.
    const float2 velocity = motion.xy - (motion.a > 0.5 ? frame.taa_data1.zw : float2(0.0, 0.0));
    const float2 history_uv = uv - velocity;
    const float2 previous_depth_uv = uv - motion.xy;
    if (any(history_uv < 0.0) || any(history_uv > 1.0) ||
        any(previous_depth_uv < 0.0) || any(previous_depth_uv > 1.0)) {
        return current;
    }

    const float current_z = current_depth.sample(point_sampler, uv);
    const float previous_z = previous_depth.sample(point_sampler, previous_depth_uv);
    // Compare the reprojected surface in metres. Device depth is nearly
    // flat at distance, where a fixed clip-space threshold accepts walls
    // behind a just-disoccluded piece of furniture.
    const bool current_background = current_z >= .999999;
    const bool previous_background = previous_z >= .999999;
    if (current_background != previous_background) return current;
    if (!current_background) {
        const float numerator = depth_range.x * depth_range.y;
        const float denominator_scale = depth_range.y - depth_range.x;
        const float previous_distance = numerator / max(depth_range.y - previous_z * denominator_scale, 1e-5);
        const float expected_distance = motion.a > 0.5 ? motion.z :
            numerator / max(depth_range.y - current_z * denominator_scale, 1e-5);
        const float tolerance = max(frame.depth_range_tolerance.z, relative_tolerance * expected_distance);
        if (expected_distance <= 0.0 || abs(expected_distance - previous_distance) > tolerance) return current;
    }

    float3 neighborhood_min = current.rgb;
    float3 neighborhood_max = current.rgb;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const float2 sample_uv = uv + float2(float(x), float(y)) * texel;
            const float3 sample_color = current_color.sample(point_sampler, sample_uv).rgb;
            neighborhood_min = min(neighborhood_min, sample_color);
            neighborhood_max = max(neighborhood_max, sample_color);
        }
    }

    // Reconstruct reprojected history with cubic weights so repeated
    // fractional-pixel reprojection does not progressively blur the image.
    const float2 center = floor(history_uv / texel - 0.5) + 0.5;
    const float2 f = history_uv / texel - center;
    const float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    const float2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    const float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    const float2 w3 = f * f * (-0.5 + 0.5 * f);
    const float2 middle = w1 + w2;
    const float2 uv_middle = (center + w2 / middle) * texel;
    const float2 uv_low = (center - 1.0) * texel;
    const float2 uv_high = (center + 2.0) * texel;
    const float weight_center = middle.x * middle.y;
    const float weight_left = w0.x * middle.y;
    const float weight_right = w3.x * middle.y;
    const float weight_top = middle.x * w0.y;
    const float weight_bottom = middle.x * w3.y;
    const float weight_sum = weight_center + weight_left + weight_right + weight_top + weight_bottom;
    const float3 history_color_filtered = (
        history_color.sample(linear_sampler, uv_middle).rgb * weight_center +
        history_color.sample(linear_sampler, float2(uv_low.x, uv_middle.y)).rgb * weight_left +
        history_color.sample(linear_sampler, float2(uv_high.x, uv_middle.y)).rgb * weight_right +
        history_color.sample(linear_sampler, float2(uv_middle.x, uv_low.y)).rgb * weight_top +
        history_color.sample(linear_sampler, float2(uv_middle.x, uv_high.y)).rgb * weight_bottom
    ) / weight_sum;
    const float3 history = clamp(history_color_filtered, neighborhood_min, neighborhood_max);
    const float motion_factor = saturate(1.0 - length(velocity) * motion_rejection);
    float history_weight = base_history_weight * motion_factor;
    if (frame.depth_range_tolerance.w > 0.5) {
        // The opaque motion field may reproject the background through a
        // moving translucent silhouette. Use present and historical coverage
        // to shorten the lifetime of that mixed history, including trailing
        // pixels where the current coverage is already zero.
        const float previous_coverage = history_color.sample(linear_sampler, history_uv).a;
        const float coverage = metal::saturate(max(current.a, previous_coverage));
        const float coverage_change = abs(current.a - previous_coverage);
        const float movement = metal::saturate(length(velocity / texel) * 0.65);
        const float reactivity = max(0.60 * coverage * movement,
            coverage_change * (0.35 + 0.65 * movement));
        history_weight *= 1.0 - metal::saturate(reactivity);
    }
    return float4(mix(current.rgb, history, history_weight), current.a);
}
)";

} // namespace vice::runtime::detail
