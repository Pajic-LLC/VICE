cbuffer RayShadowFrame : register(b0, space0) {
    float4 camera_position_near;
    float4 camera_forward_far;
    float4 camera_right_tan_half_fov;
    float4 camera_up_aspect;
    float4 light_direction_bias;
    float4 target_size_jitter;
};

RaytracingAccelerationStructure SceneTlas : register(t0, space0);
Texture2D<float> CameraDepth : register(t1, space0);
RWTexture2D<float> ShadowVisibility : register(u0, space0);

float trace_shadow_visibility(float3 surface, float3 direction, float bias, float reach) {
    RayDesc ray;
    ray.Origin = surface + direction * bias;
    ray.Direction = direction;
    ray.TMin = bias;
    ray.TMax = reach;

    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> query;
    query.TraceRayInline(SceneTlas, RAY_FLAG_NONE, 0xFF, ray);
    while (query.Proceed()) {
    }
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return 1.0;

    // A very near back-facing hit can be the ray exiting the receiver's
    // curved mesh at the shadow terminator. Retry this case without its
    // short exit hits, while keeping front faces and every other instance.
    const float near_escape_distance = 0.015;
    if (query.CommittedTriangleFrontFace() || query.CommittedRayT() >= near_escape_distance) {
        return 0.0;
    }

    const uint exit_instance = query.CommittedInstanceIndex();
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_NON_OPAQUE> retry;
    retry.TraceRayInline(SceneTlas, RAY_FLAG_NONE, 0xFF, ray);
    while (retry.Proceed()) {
        if (retry.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE &&
            (retry.CandidateInstanceIndex() != exit_instance ||
             retry.CandidateTriangleFrontFace() ||
             retry.CandidateTriangleRayT() >= near_escape_distance)) {
            retry.CommitNonOpaqueTriangleHit();
        }
    }
    return retry.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 0.0 : 1.0;
}

bool reconstruct_shadow_receiver(uint2 pixel, out float3 world_position, out float bias) {
    world_position = 0.0;
    bias = 0.0;
    const float device_depth = CameraDepth.Load(int3(pixel, 0));
    if (device_depth >= 0.999999) return false;

    const float near_plane = camera_position_near.w;
    const float far_plane = camera_forward_far.w;
    const float depth = saturate(device_depth);
    const float denominator = far_plane - depth * (far_plane - near_plane);
    if (denominator <= 0.000001) return false;
    const float axial_depth = (near_plane * far_plane) / denominator;

    const float2 uv = (float2(pixel) + 0.5) / target_size_jitter.xy;
    float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    ndc -= target_size_jitter.zw;

    const float tan_half_fov = camera_right_tan_half_fov.w;
    const float aspect = camera_up_aspect.w;
    const float3 camera_ray =
        camera_forward_far.xyz +
        camera_right_tan_half_fov.xyz * (ndc.x * aspect * tan_half_fov) +
        camera_up_aspect.xyz * (ndc.y * tan_half_fov);
    world_position = camera_position_near.xyz + camera_ray * axial_depth;
    bias = max(light_direction_bias.w, axial_depth * 0.00001);
    return true;
}

uint shadow_sample_hash(uint value) {
    value ^= value >> 16;
    value *= 0x7feb352d;
    value ^= value >> 15;
    return value;
}

float3 sample_sun_direction(uint2 pixel, float3 toward_light) {
    if (all(target_size_jitter.zw == 0.0)) return toward_light;

    // Sample one position on the solar disc per pixel. Each 2x2 block covers
    // all quadrants, and the camera jitter cycles the sample as TAA accumulates.
    const float sun_radius = 0.004675;
    // Recover the leading three base-two Halton digits from projection jitter.
    const float halton_x = target_size_jitter.z * target_size_jitter.x * .5 + .5;
    const uint frame_phase = min((uint)(saturate(halton_x) * 8.0 + 0.0001), 7u);
    const uint tile_seed = shadow_sample_hash((pixel.x >> 1) + (pixel.y >> 1) * 65537u);
    const uint quadrant = ((pixel.x & 1u) + (pixel.y & 1u) * 2u + frame_phase + tile_seed) & 3u;
    const float2 samples[4] = {
        float2(0.923880, 0.382683), float2(-0.382683, 0.923880),
        float2(-0.923880, -0.382683), float2(0.382683, -0.923880)
    };
    const float radius = sun_radius * (((frame_phase ^ tile_seed) & 4u) == 0u ? 0.50 : 0.866025);
    const float3 axis = abs(toward_light.y) < 0.99 ? float3(0, 1, 0) : float3(1, 0, 0);
    const float3 tangent = normalize(cross(axis, toward_light));
    const float3 bitangent = cross(toward_light, tangent);
    const float2 sample_offset = samples[quadrant] * radius;
    return normalize(toward_light + tangent * sample_offset.x + bitangent * sample_offset.y);
}

[numthreads(8, 8, 1)]
void vice_directional_ray_shadow_cs(uint3 dispatch_thread_id : SV_DispatchThreadID) {
    const uint2 pixel = dispatch_thread_id.xy;
    const uint2 target_size = uint2(target_size_jitter.xy);
    if (any(pixel >= target_size)) return;

    float3 world_position;
    float surface_bias;
    if (!reconstruct_shadow_receiver(pixel, world_position, surface_bias)) {
        ShadowVisibility[pixel] = 1.0;
        return;
    }

    const float3 direction = sample_sun_direction(pixel, normalize(light_direction_bias.xyz));
    ShadowVisibility[pixel] = trace_shadow_visibility(
        world_position, direction, surface_bias, max(camera_forward_far.w, 1.0));
}
