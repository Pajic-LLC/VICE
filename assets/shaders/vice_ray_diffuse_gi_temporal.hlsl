cbuffer DiffuseGiTemporalConstants : register(b0, space0) {
    float4 target_size_history;
    float4 rejection_parameters;
};

Texture2D<float4> CurrentDiffuseGi : register(t0, space0);
Texture2D<float4> HistoryDiffuseGi : register(t1, space0);
Texture2D<float4> MotionVectors : register(t2, space0);
Texture2D<float> CurrentDepth : register(t3, space0);
Texture2D<float> PreviousDepth : register(t4, space0);
RWTexture2D<float4> ResolvedDiffuseGi : register(u0, space0);

static const float VICE_GI_BACKGROUND_DEPTH = 0.999999;

[numthreads(8, 8, 1)]
void vice_ray_diffuse_gi_temporal_cs(uint3 dispatch_id : SV_DispatchThreadID) {
    const uint2 target_size = uint2(target_size_history.xy);
    const uint2 pixel = dispatch_id.xy;
    if (pixel.x >= target_size.x || pixel.y >= target_size.y) return;

    const float4 current_sample = CurrentDiffuseGi.Load(int3(pixel, 0));
    const float3 current = max(current_sample.rgb, 0.0);
    const float current_alpha = saturate(current_sample.a);
    const float center_depth = CurrentDepth.Load(int3(pixel, 0));
    if (center_depth >= VICE_GI_BACKGROUND_DEPTH || target_size_history.z < 0.5) {
        ResolvedDiffuseGi[pixel] = float4(current, current_alpha);
        return;
    }

    const float4 motion = MotionVectors.Load(int3(pixel, 0));
    const float2 velocity = motion.xy;
    if (motion.a < 0.5 || motion.z <= 0.0) {
        ResolvedDiffuseGi[pixel] = float4(current, current_alpha);
        return;
    }
    const float2 uv = (float2(pixel) + 0.5) / float2(target_size);
    const float2 history_uv = uv - velocity;
    if (history_uv.x < 0.0 || history_uv.x > 1.0 ||
        history_uv.y < 0.0 || history_uv.y > 1.0) {
        ResolvedDiffuseGi[pixel] = float4(current, current_alpha);
        return;
    }

    const float2 history_position = history_uv * float2(target_size) - 0.5;
    const int2 history_base = int2(floor(history_position));
    const float2 fraction = frac(history_position);
    const float near_plane = rejection_parameters.z;
    const float far_plane = rejection_parameters.w;
    float4 history_sum = 0.0;
    float history_support = 0.0;
    // Reconstruct the subpixel history footprint using only samples on the
    // reprojected surface. This avoids rounding jumps and cross-edge bleeding.
    [unroll]
    for (int y = 0; y <= 1; ++y) {
        [unroll]
        for (int x = 0; x <= 1; ++x) {
            const int2 tap = history_base + int2(x, y);
            const float weight = (x == 0 ? 1.0 - fraction.x : fraction.x) *
                                 (y == 0 ? 1.0 - fraction.y : fraction.y);
            if (weight <= 0.0 || any(tap < 0) || any(tap >= int2(target_size))) continue;

            const float previous_z = PreviousDepth.Load(int3(tap, 0));
            const float previous_distance = near_plane * far_plane /
                max(far_plane - previous_z * (far_plane - near_plane), near_plane);
            // Motion Z carries the expected previous view distance.
            if (previous_z >= VICE_GI_BACKGROUND_DEPTH ||
                abs(motion.z - previous_distance) > rejection_parameters.x * motion.z) continue;

            const float4 tap_sample = HistoryDiffuseGi.Load(int3(tap, 0));
            if (tap_sample.a <= 0.0) continue;
            history_sum += tap_sample * weight;
            history_support += weight;
        }
    }
    if (history_support < 0.5) {
        ResolvedDiffuseGi[pixel] = float4(current, current_alpha);
        return;
    }
    const float4 history_sample = history_sum / history_support;
    if (current_alpha <= 0.0) {
        ResolvedDiffuseGi[pixel] = float4(history_sample.rgb, history_sample.a * history_support * .75);
        return;
    }

    float3 neighborhood_min = current;
    float3 neighborhood_max = current;
    [unroll]
    for (int y = -1; y <= 1; ++y) {
        [unroll]
        for (int x = -1; x <= 1; ++x) {
            const int2 sample_pixel = clamp(
                int2(pixel) + int2(x, y),
                int2(0, 0),
                int2(target_size) - 1
            );
            const float sample_depth = CurrentDepth.Load(int3(sample_pixel, 0));
            const float depth_scale = far_plane - center_depth * (far_plane - near_plane);
            if (abs(sample_depth - center_depth) * (far_plane - near_plane) >
                rejection_parameters.x * depth_scale) continue;
            const float4 sample = CurrentDiffuseGi.Load(int3(sample_pixel, 0));
            if (sample.a <= 0.0) continue;
            const float3 sample_radiance = max(sample.rgb, 0.0);
            neighborhood_min = min(neighborhood_min, sample_radiance);
            neighborhood_max = max(neighborhood_max, sample_radiance);
        }
    }

    const float motion_pixels = length(velocity * float2(target_size));
    // At rest the local extrema of this one noisy sample are not valid bounds
    // for the accumulated estimate. Reintroduce clamping for moving history.
    const float3 prior = max(history_sample.rgb, 0.0);
    const float3 clipped = clamp(prior, neighborhood_min, neighborhood_max);
    const float3 history = lerp(prior, clipped, saturate((motion_pixels - 1.5) * 0.25));
    const float motion_factor = saturate(1.0 - length(velocity) * rejection_parameters.y);
    const float cap = min(64.0, rcp(max(1.0 - target_size_history.w, 0.015625)));
    // Motion lowers the accumulation budget rather than discarding a fraction
    // of every already-validated sample at every frame of continuous motion.
    const float retained_samples = min(history_sample.a * history_support,
                                       max(cap * motion_factor - current_alpha, 0.0));
    const float count = current_alpha + retained_samples;
    const float3 resolved = max(lerp(current, history, retained_samples / count), 0.0);
    ResolvedDiffuseGi[pixel] = float4(resolved, count);
}
