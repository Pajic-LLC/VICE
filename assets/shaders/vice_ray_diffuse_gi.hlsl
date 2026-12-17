static const float VICE_PI = 3.14159265358979323846;
static const float VICE_BACKGROUND_DEPTH = 0.999999;
static const uint VICE_INVALID_SCENE_INSTANCE = 0xFFFFFFFFu;

cbuffer DiffuseGiFrame : register(b0, space0) {
    float4 camera_position_near;
    float4 camera_forward_far;
    float4 camera_right_tan_half_fov;
    float4 camera_up_aspect;
    float4 target_size_jitter;
    float4 trace_parameters;
    float4 environment_parameters;
};

RaytracingAccelerationStructure SceneTlas : register(t0, space0);
Texture2D<float> CameraDepth : register(t1, space0);
Texture2D<float4> SurfaceGuide : register(t2, space0);
Texture2D<float4> EnvironmentSpecular : register(t3, space0);
StructuredBuffer<uint> SceneInstanceIndices : register(t4, space0);
SamplerState EnvironmentSampler : register(s0, space0);
RWTexture2D<float4> DiffuseGiRadiance : register(u0, space0);

struct DiffuseGiHit {
    float3 world_position;
    uint instance_id_plus_one;
};
RWStructuredBuffer<DiffuseGiHit> DiffuseGiHits : register(u1, space0);

cbuffer WorldRayReuseFrame : register(b1, space0) {
    // epoch, flags (1 = forced trace, 2 = invalidate read), group count X, instrument
    uint4 reuse_parameters;
};
struct WorldMiss {
    uint3 origin_bits;
    uint epoch;
    uint3 direction_bits;
    uint unused;
};
static const uint VICE_MISS_CACHE_CAPACITY = 131072u;
RWStructuredBuffer<WorldMiss> WorldMisses : register(u2, space0);
RWStructuredBuffer<uint2> WorldRayCounts : register(u3, space0);
groupshared uint world_traced;
groupshared uint world_reused;

uint vice_hash_u32(uint value) {
    value ^= value >> 16u;
    value *= 0x7FEB352Du;
    value ^= value >> 15u;
    value *= 0x846CA68Bu;
    value ^= value >> 16u;
    return value;
}

float vice_hash_unit(uint value) {
    return float(vice_hash_u32(value) & 0x00FFFFFFu) / 16777216.0;
}

float vice_linear_depth(float device_depth) {
    const float near_plane = camera_position_near.w;
    const float far_plane = camera_forward_far.w;
    const float denominator = far_plane - saturate(device_depth) * (far_plane - near_plane);
    return denominator > 0.0 ? (near_plane * far_plane) / denominator : 0.0;
}

float3 vice_world_position(uint2 pixel, float device_depth) {
    const float2 target_size = target_size_jitter.xy;
    const float2 uv = (float2(pixel) + 0.5) / target_size;
    const float ndc_x = uv.x * 2.0 - 1.0 - target_size_jitter.z;
    const float ndc_y = 1.0 - uv.y * 2.0 - target_size_jitter.w;
    const float right_scale = ndc_x * camera_up_aspect.w * camera_right_tan_half_fov.w;
    const float up_scale = ndc_y * camera_right_tan_half_fov.w;
    const float3 camera_ray = camera_forward_far.xyz +
        camera_right_tan_half_fov.xyz * right_scale + camera_up_aspect.xyz * up_scale;
    return camera_position_near.xyz + camera_ray * vice_linear_depth(device_depth);
}

float vice_sign_not_zero(float value) {
    return value >= 0.0 ? 1.0 : -1.0;
}

float3 vice_decode_octahedral_normal(float2 encoded) {
    float2 folded = saturate(encoded) * 2.0 - 1.0;
    float3 normal = float3(folded, 1.0 - abs(folded.x) - abs(folded.y));
    if (normal.z < 0.0) {
        const float old_x = normal.x;
        normal.x = (1.0 - abs(normal.y)) * vice_sign_not_zero(old_x);
        normal.y = (1.0 - abs(old_x)) * vice_sign_not_zero(normal.y);
    }
    return normalize(normal);
}

float2 vice_environment_uv(float3 direction, float rotation_radians) {
    direction = normalize(direction);
    const float longitude = atan2(direction.z, direction.x) + rotation_radians;
    const float latitude = acos(clamp(direction.y, -1.0, 1.0));
    return float2(frac(longitude / (2.0 * VICE_PI) + 0.5), latitude / VICE_PI);
}

float3 vice_environment_radiance(float3 direction) {
    return max(
        EnvironmentSpecular.SampleLevel(
            EnvironmentSampler,
            vice_environment_uv(direction, environment_parameters.y),
            0.0
        ).rgb,
        0.0
    ) * environment_parameters.x;
}

float3 vice_cosine_hemisphere_direction(float3 normal, uint2 pixel, uint frame_index) {
    normal = normalize(normal);
    const uint pixel_seed = vice_hash_u32(pixel.x ^ vice_hash_u32(pixel.y + 0x9E3779B9u));
    // Scramble the low-discrepancy sequence independently at each pixel.
    const float sequence = float(frame_index & 65535u);
    const float u1 = frac(vice_hash_unit(pixel_seed ^ 0xA511E9B3u) + sequence * 0.7548776662);
    const float u2 = frac(vice_hash_unit(pixel_seed ^ 0x63D83595u) + sequence * 0.5698402910);
    const float radius = sqrt(saturate(u1));
    const float phi = 2.0 * VICE_PI * u2;
    const float3 local = float3(
        radius * cos(phi),
        radius * sin(phi),
        sqrt(max(1.0 - u1, 0.0))
    );
    const float3 helper = abs(normal.z) < 0.999
        ? float3(0.0, 0.0, 1.0)
        : float3(0.0, 1.0, 0.0);
    const float3 tangent = normalize(cross(helper, normal));
    const float3 bitangent = cross(normal, tangent);
    return normalize(tangent * local.x + bitangent * local.y + normal * local.z);
}

uint vice_world_miss_slot(uint3 origin_bits, uint3 direction_bits) {
    uint h = vice_hash_u32(origin_bits.x);
    h = vice_hash_u32(h ^ origin_bits.y);
    h = vice_hash_u32(h ^ origin_bits.z);
    h = vice_hash_u32(h ^ direction_bits.x);
    h = vice_hash_u32(h ^ direction_bits.y);
    return vice_hash_u32(h ^ direction_bits.z) & (VICE_MISS_CACHE_CAPACITY - 1u);
}

// 0 = no eligible ray, 1 = traced, 2 = exact cached miss.
uint vice_trace_diffuse(uint3 dispatch_thread_id, bool world_cache, bool miss_cache) {
    const uint width = (uint)target_size_jitter.x;
    const uint height = (uint)target_size_jitter.y;
    const bool interleaved = environment_parameters.z >= 0.5;
    const bool quarter = environment_parameters.z >= 1.5;
    const uint2 pair = dispatch_thread_id.xy * uint2(interleaved ? 2u : 1u, quarter ? 2u : 1u);
    if (pair.x >= width || pair.y >= height) return 0u;

    // Give each lane one ray, with alternate pixels traced on consecutive
    // frames. Keep full-size outputs for the shared hit history and denoiser.
    const uint frame_index = (uint)trace_parameters.z;
    const bool has_partner = interleaved && pair.x + 1u < width;
    const uint phase = has_partner ? ((pair.y ^ frame_index) & 1u) : 0u;
    // Visit diagonals first. Partial tiles clamp each axis independently.
    const bool second_row = quarter && pair.y + 1u < height;
    const uint row = second_row ? ((frame_index ^ (frame_index >> 1u)) & 1u) : 0u;
    const uint2 pixel = pair + uint2(phase, row);
    const uint linear_index = pixel.y * width + pixel.x;
    DiffuseGiHit hit;
    hit.world_position = float3(0.0, 0.0, 0.0);
    hit.instance_id_plus_one = 0u;
    DiffuseGiHits[linear_index] = hit;
    DiffuseGiRadiance[pixel] = float4(0.0, 0.0, 0.0, 0.0);
    if (has_partner) {
        const uint2 untraced = uint2(pixel.x ^ 1u, pixel.y);
        DiffuseGiHits[untraced.y * width + untraced.x] = hit;
        DiffuseGiRadiance[untraced] = 0.0;
    }

    if (second_row) {
        const uint2 other = uint2(pair.x, pixel.y ^ 1u);
        DiffuseGiHits[other.y * width + other.x] = hit;
        DiffuseGiRadiance[other] = 0.0;
        if (has_partner) {
            DiffuseGiHits[other.y * width + other.x + 1u] = hit;
            DiffuseGiRadiance[other + uint2(1u, 0u)] = 0.0;
        }
    }
    const float device_depth = CameraDepth.Load(int3(pixel, 0));
    if (device_depth < 0.0 || device_depth >= VICE_BACKGROUND_DEPTH ||
        environment_parameters.w < 0.5) return 0u;

    const float4 guide = SurfaceGuide.Load(int3(pixel, 0));
    const float3 normal = vice_decode_octahedral_normal(guide.xy);
    const float3 world_position = vice_world_position(pixel, device_depth);
    // Only the opt-in pair holds one sample across an 8-frame cadence.
    // Control and candidate trace identical rays; default sampling is unchanged.
    const uint sequence = miss_cache ? (frame_index >> 3u) : frame_index;
    const float3 ray_direction = vice_cosine_hemisphere_direction(normal, pixel, sequence);
    if (dot(ray_direction, normal) <= 0.0) return 0u;

    RayDesc ray;
    ray.Origin = world_position + normal * trace_parameters.y;
    ray.Direction = ray_direction;
    ray.TMin = trace_parameters.y;
    ray.TMax = trace_parameters.x;

    uint miss_slot = 0u;
    uint3 origin_bits = 0u;
    uint3 direction_bits = 0u;
    uint epoch = 0u;
    const uint lag = quarter ? 4u : (interleaved ? 2u : 1u);
    uint bank = 0u;
    if (miss_cache && (reuse_parameters.y & 1u) == 0u) {
        epoch = reuse_parameters.x;
        bank = (epoch / lag) & 1u;
        if (epoch > 1u && all(isfinite(ray.Origin)) && all(isfinite(ray.Direction))) {
            origin_bits = asuint(ray.Origin);
            direction_bits = asuint(ray.Direction);
            miss_slot = vice_world_miss_slot(origin_bits, direction_bits);
            // Never read the bank receiving writes this dispatch. Only exact
            // matches from one sampling cycle ago may skip traversal.
            if (epoch > lag + 1u && (reuse_parameters.y & 2u) == 0u &&
                (vice_hash_u32(linear_index ^ frame_index) & 1u) == 0u) {
                const uint slot = (bank ^ 1u) * VICE_MISS_CACHE_CAPACITY + miss_slot;
                const WorldMiss previous = WorldMisses[slot];
                if (previous.epoch == epoch - lag && all(previous.origin_bits == origin_bits) &&
                    all(previous.direction_bits == direction_bits)) {
                    DiffuseGiRadiance[pixel] = float4(vice_environment_radiance(ray_direction), 1.0);
                    return 2u;
                }
            }
        } else {
            epoch = 0u;
        }
    }

    RayQuery<RAY_FLAG_NONE> query;
    query.TraceRayInline(SceneTlas, RAY_FLAG_NONE, 0xFF, ray);
    while (query.Proceed()) {
    }

    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) {
        // Cosine-weighted sampling estimates irradiance divided by PI directly.
        DiffuseGiRadiance[pixel] = float4(vice_environment_radiance(ray_direction), 1.0);
        if (miss_cache && epoch > 1u) {
            const uint slot = bank * VICE_MISS_CACHE_CAPACITY + miss_slot;
            uint prior;
            InterlockedExchange(WorldMisses[slot].epoch, epoch, prior);
            if (prior != epoch) {
                WorldMisses[slot].origin_bits = origin_bits;
                WorldMisses[slot].direction_bits = direction_bits;
            }
        }
        return 1u;
    }

    // The ray is occluded. Keep its weight but distinguish missing hit
    // radiance from a resolved hit that is genuinely black.
    DiffuseGiRadiance[pixel] = float4(0.0, 0.0, 0.0, -1.0);

    // Preserve VICE's persistent 24-bit instance identity for validation/debugging,
    // but resolve Runtime scene data only through the TLAS array index map.
    const uint persistent_instance_id = query.CommittedInstanceID();
    const uint tlas_instance_index = query.CommittedInstanceIndex();
    const float hit_t = query.CommittedRayT();
    if (persistent_instance_id > (uint)trace_parameters.w || hit_t < ray.TMin || hit_t > ray.TMax) return 1u;

    uint scene_index_count = 0u;
    uint scene_index_stride = 0u;
    SceneInstanceIndices.GetDimensions(scene_index_count, scene_index_stride);
    if (scene_index_stride != 4u || tlas_instance_index >= scene_index_count) return 1u;

    const uint scene_instance_index = SceneInstanceIndices[tlas_instance_index];
    if (scene_instance_index == VICE_INVALID_SCENE_INSTANCE) return 1u;

    hit.world_position = ray.Origin + ray.Direction * hit_t;
    hit.instance_id_plus_one = scene_instance_index + 1u;
    // The paired world-history variant uses the payload's last word as a
    // surface tag. Never substitute this payload for the normal scene index.
    if (world_cache) {
        const uint side = query.CommittedTriangleFrontFace() ? 0u : 1u;
        hit.instance_id_plus_one = max(1u, vice_hash_u32(persistent_instance_id) ^
            vice_hash_u32(query.CommittedPrimitiveIndex() * 2u + side + 0x9e3779b9u));
    }
    DiffuseGiHits[linear_index] = hit;
    return 1u;
}

[numthreads(8, 8, 1)]
void vice_ray_diffuse_gi_interleaved_cs(uint3 dispatch_thread_id : SV_DispatchThreadID) {
    vice_trace_diffuse(dispatch_thread_id, false, false);
}

[numthreads(8, 8, 1)]
void vice_world_trace_cs(uint3 dispatch_thread_id : SV_DispatchThreadID) {
    vice_trace_diffuse(dispatch_thread_id, true, false);
}

[numthreads(8, 8, 1)]
void vice_world_ray_reuse_cs(
    uint3 tid : SV_DispatchThreadID,
    uint3 group : SV_GroupID,
    uint lane : SV_GroupIndex
) {
    // One disjoint clear on allocation/reset. No other lane reads or
    // populates the table in the same dispatch.
    const uint group_index = group.y * reuse_parameters.z + group.x;
    if (reuse_parameters.x == 1u && (reuse_parameters.y & 1u) == 0u) {
        uint entries, stride;
        WorldMisses.GetDimensions(entries, stride);
        const uint height = (uint)target_size_jitter.y;
        const uint count_x = reuse_parameters.z * ((height + 7u) / 8u);
        for (uint i = group_index * 64u + lane; i < entries; i += count_x * 64u)
            WorldMisses[i] = (WorldMiss)0;
    }
    const uint outcome = vice_trace_diffuse(tid, false, true);
    if (reuse_parameters.w != 0u) {
        if (lane == 0u) {
            world_traced = 0u;
            world_reused = 0u;
        }
        GroupMemoryBarrierWithGroupSync();
        if (outcome == 1u) InterlockedAdd(world_traced, 1u);
        if (outcome == 2u) InterlockedAdd(world_reused, 1u);
        GroupMemoryBarrierWithGroupSync();
        if (lane == 0u) WorldRayCounts[group_index] = uint2(world_traced, world_reused);
    }
}
