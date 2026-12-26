cbuffer ViceRayAmbientOcclusionTemporalConstants : register(b0) {
    float4 target_size_history;
    // Relative metric depth tolerance, motion rejection, camera near, camera far.
    float4 rejection_parameters;
};

Texture2D<float> current_visibility : register(t0);
Texture2D<float> history_visibility : register(t1);
Texture2D<float4> motion_vectors : register(t2);
Texture2D<float> current_depth : register(t3);
Texture2D<float> previous_depth : register(t4);
RWTexture2D<float> resolved_visibility : register(u0);

static const float VICE_AO_BACKGROUND_DEPTH = 0.999999;

bool vice_ao_valid_depth(float depth) {
    return isfinite(depth) && depth >= 0.0 && depth < VICE_AO_BACKGROUND_DEPTH;
}

float vice_ao_view_distance(float device_depth) {
    const float near_plane = rejection_parameters.z;
    const float far_plane = rejection_parameters.w;
    return near_plane * far_plane /
        max(far_plane - device_depth * (far_plane - near_plane), near_plane);
}

bool vice_ao_depth_accept(float expected_distance, float sampled_distance) {
    const float tolerance = clamp(rejection_parameters.x * expected_distance, 0.015, 0.20);
    return abs(expected_distance - sampled_distance) <= tolerance;
}

[numthreads(8, 8, 1)]
void vice_ray_ambient_occlusion_temporal_cs(uint3 dispatch_id : SV_DispatchThreadID) {
    const uint2 target_size = uint2(target_size_history.xy);
    const uint2 pixel = dispatch_id.xy;
    if (pixel.x >= target_size.x || pixel.y >= target_size.y) return;

    const float center_depth = current_depth.Load(int3(pixel, 0));
    if (!vice_ao_valid_depth(center_depth)) {
        resolved_visibility[pixel] = 1.0;
        return;
    }

    const float raw_current = current_visibility.Load(int3(pixel, 0));
    if (!isfinite(raw_current)) {
        resolved_visibility[pixel] = 1.0;
        return;
    }
    const float current = saturate(raw_current);
    if (target_size_history.z < 0.5) {
        resolved_visibility[pixel] = current;
        return;
    }

    // Motion Z contains the expected previous view-space distance of this
    // exact surface, not its current depth. Motion A marks valid geometry.
    const float4 motion = motion_vectors.Load(int3(pixel, 0));
    if (!all(isfinite(motion)) || motion.a < 0.5 || motion.z <= 0.0) {
        resolved_visibility[pixel] = current;
        return;
    }
    const float2 velocity = motion.xy;
    const float2 uv = (float2(pixel) + 0.5) / float2(target_size);
    const float2 history_uv = uv - velocity;
    if (history_uv.x < 0.0 || history_uv.x > 1.0 ||
        history_uv.y < 0.0 || history_uv.y > 1.0) {
        resolved_visibility[pixel] = current;
        return;
    }

    // Like the diffuse GI resolve, reconstruct the subpixel footprint
    // using only history taps that match this reprojected surface in metres.
    // Do not round across silhouettes or accept distant unrelated depths
    // simply because nonlinear device Z has compressed them near one.
    const float2 history_position = history_uv * float2(target_size) - 0.5;
    const int2 history_base = int2(floor(history_position));
    const float2 fraction = frac(history_position);
    float history_sum = 0.0;
    float history_support = 0.0;
    [unroll]
    for (int y = 0; y <= 1; ++y) {
        [unroll]
        for (int x = 0; x <= 1; ++x) {
            const int2 tap = history_base + int2(x, y);
            const float weight = (x == 0 ? 1.0 - fraction.x : fraction.x) *
                                 (y == 0 ? 1.0 - fraction.y : fraction.y);
            if (weight <= 0.0 || any(tap < 0) || any(tap >= int2(target_size))) continue;
            const float previous_z = previous_depth.Load(int3(tap, 0));
            if (!vice_ao_valid_depth(previous_z) ||
                !vice_ao_depth_accept(motion.z, vice_ao_view_distance(previous_z))) continue;
            const float tap_visibility = history_visibility.Load(int3(tap, 0));
            if (!isfinite(tap_visibility)) continue;
            history_sum += saturate(tap_visibility) * weight;
            history_support += weight;
        }
    }
    if (history_support < 0.5) {
        resolved_visibility[pixel] = current;
        return;
    }

    const float center_distance = vice_ao_view_distance(center_depth);
    float neighborhood_min = current;
    float neighborhood_max = current;
    [unroll]
    for (int y = -1; y <= 1; ++y) {
        [unroll]
        for (int x = -1; x <= 1; ++x) {
            const int2 sample_pixel = int2(pixel) + int2(x, y);
            if (any(sample_pixel < 0) || any(sample_pixel >= int2(target_size))) continue;
            const float sample_depth = current_depth.Load(int3(sample_pixel, 0));
            if (!vice_ao_valid_depth(sample_depth) ||
                !vice_ao_depth_accept(center_distance, vice_ao_view_distance(sample_depth))) continue;
            const float raw_sample = current_visibility.Load(int3(sample_pixel, 0));
            if (!isfinite(raw_sample)) continue;
            const float sample_visibility = saturate(raw_sample);
            neighborhood_min = min(neighborhood_min, sample_visibility);
            neighborhood_max = max(neighborhood_max, sample_visibility);
        }
    }

    float history = saturate(history_sum / history_support);
    history = clamp(history, neighborhood_min, neighborhood_max);
    const float motion_factor = saturate(1.0 - length(velocity) * rejection_parameters.y);
    const float history_weight = saturate(target_size_history.w) * motion_factor * history_support;
    resolved_visibility[pixel] = saturate(lerp(current, history, history_weight));
}
