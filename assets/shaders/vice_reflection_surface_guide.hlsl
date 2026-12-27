static const uint VICE_VIRTUAL_TEXTURE_FLAG = 0x80000000u;
static const uint VICE_VIRTUAL_TEXTURE_INDEX_MASK = 0x7fffffffu;
static const uint VICE_VIRTUAL_TEXTURE_TILE_EXTENT = 128u;
static const uint VICE_VIRTUAL_TABLE_WIDTH = 1024u;
static const uint VICE_RESOURCE_UNASSIGNED = 0xffffffffu;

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
};

struct ViceInstanceModel { column_major float4x4 transform; };
StructuredBuffer<ViceInstanceModel> scene_models : register(t0, space0);
StructuredBuffer<uint> visible_scene_instances : register(t1, space0);
StructuredBuffer<uint4> instance_materials : register(t2, space0);
StructuredBuffer<ViceGpuMaterialRecord> material_records : register(t3, space0);
Texture2D<float4> material_textures[] : register(t0, space1);
SamplerState material_samplers[] : register(s0, space1);

struct VertexIn {
    float3 position : POSITION0;
    float3 color : COLOR0;
    float3 normal : NORMAL0;
    float2 uv : TEXCOORD0;
};

struct VertexOut {
    precise float4 position : SV_Position;
    float3 world_position : TEXCOORD0;
    float3 world_normal : TEXCOORD1;
    float2 uv : TEXCOORD2;
    nointerpolation uint scene_instance_index : TEXCOORD3;
};

VertexOut vice_reflection_surface_guide_vs(VertexIn input, uint instance_id : SV_InstanceID) {
    VertexOut output;
    const uint scene_instance_index = visible_scene_instances[instance_id];
    const float4x4 model = scene_models[scene_instance_index].transform;
    const float4 world_position = mul(model, float4(input.position, 1.0));
    output.position = mul(view_projection, world_position);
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
float3 vice_surface_normal(
    VertexOut input,
    ViceGpuMaterialRecord material,
    float2 uv_dx,
    float2 uv_dy,
    bool front_face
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
    const float3 position_dx = ddx(input.world_position);
    const float3 position_dy = ddy(input.world_position);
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

float2 vice_oct_encode(float3 normal) {
    normal = normalize(normal);
    normal /= max(abs(normal.x) + abs(normal.y) + abs(normal.z), 0.000001);
    float2 encoded = normal.xy;
    if (normal.z < 0.0) {
        const float2 sign_value = float2(
            encoded.x >= 0.0 ? 1.0 : -1.0,
            encoded.y >= 0.0 ? 1.0 : -1.0
        );
        encoded = (1.0 - abs(encoded.yx)) * sign_value;
    }
    return encoded * 0.5 + 0.5;
}

float4 vice_reflection_surface_guide_fs(VertexOut input, bool front_face : SV_IsFrontFace) : SV_Target0 {
    const uint material_index = instance_materials[input.scene_instance_index].x;
    const ViceGpuMaterialRecord material = material_records[material_index];
    const float2 uv_dx = ddx(input.uv);
    const float2 uv_dy = ddy(input.uv);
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
    const float3 normal = vice_surface_normal(input, material, uv_dx, uv_dy, front_face);
    const float roughness = saturate(material.roughness * orm.g);
    const float metallic = saturate(material.metallic * orm.b);
    return float4(vice_oct_encode(normal), roughness, metallic);
}
