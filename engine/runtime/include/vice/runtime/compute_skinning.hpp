#pragma once

#include <vice/presentation/assets.hpp>
#include <vice/render/mesh_asset.hpp>
#include <vice/render/rhi.hpp>

namespace vice::runtime::experimental {

// Immutable, CPU-validated inputs. Binding code must not overwrite the dispatch
// constants, palette or output until their owning submission slot retires.
struct SkinDispatch {
    std::uint32_t vertices{}, joints{}, pad0{}, pad1{};
};
static_assert(sizeof(SkinDispatch) == 16);
static_assert(sizeof(render::MeshVertex) == 44 && sizeof(presentation::SkinWeights) == 48);
static_assert(offsetof(presentation::SkinWeights, weights) == 16);
static_assert(offsetof(render::MeshVertex, normal) == 24 && offsetof(render::MeshVertex, uv) == 36);
static_assert(sizeof(math::Mat4) == 64 && std::endian::native == std::endian::little);

// Encodes without submitting or waiting. For evaluation only: the caller must
// inspect the validity stream before treating output as a usable posed mesh.
// The color/UV words of the immutable binding are carried through unchanged.
inline bool encode_skin_deformation(render::CommandList& commands, render::ComputePipeline& pipeline,
        SkinDispatch dispatch, render::Buffer& constants, render::Buffer& binding, render::Buffer& weights,
        render::Buffer& palette, render::Buffer& vertices, render::Buffer& validity) {
    using namespace render;
    if (!dispatch.vertices || dispatch.vertices > presentation::max_skin_vertices ||
        !dispatch.joints || dispatch.joints > 128 || dispatch.pad0 || dispatch.pad1) return false;
    Buffer* const streams[]{&constants,&binding,&weights,&palette,&vertices,&validity};
    for (unsigned i = 0; i < 6; ++i)
        for (unsigned j = i + 1; j < 6; ++j)
            if (&streams[i]->binding_buffer() ==
                &streams[j]->binding_buffer()) return false;
    const auto vbytes = sizeof(MeshVertex)*dispatch.vertices, wbytes = sizeof(presentation::SkinWeights)*dispatch.vertices;
    const auto pbytes = sizeof(math::Mat4)*dispatch.joints, flagbytes = sizeof(std::uint32_t)*dispatch.vertices;
    const auto fits = [](const Buffer& b, BufferUsage use, std::size_t bytes) {return b.size()>=bytes && has_usage(b.usage(),use);};
    if (!fits(constants,BufferUsage::uniform,sizeof(dispatch)) || !fits(binding,BufferUsage::storage,vbytes) ||
        !fits(weights,BufferUsage::storage,wbytes) || !fits(palette,BufferUsage::storage,pbytes) ||
        !fits(vertices,BufferUsage::storage,vbytes) || !fits(validity,BufferUsage::storage,flagbytes)) return false;
    const auto key=[](ShaderRegisterClass c,unsigned reg){return ShaderBindingKey{.register_class=c,.binding=reg};};
    using enum ShaderRegisterClass;
    return constants.write(0,std::as_bytes(std::span{&dispatch,1})) &&
           commands.set_compute_pipeline(pipeline) &&
           commands.set_compute_constant_buffer(key(constant_buffer,0),constants,0,sizeof(dispatch)) &&
           commands.set_compute_buffer(key(shader_resource,0),binding,{.size=vbytes,.structure_stride=4}) &&
           commands.set_compute_buffer(key(shader_resource,1),weights,{.size=wbytes,.structure_stride=4}) &&
           commands.set_compute_buffer(key(shader_resource,2),palette,{.size=pbytes,.structure_stride=16}) &&
           commands.set_compute_storage_buffer(key(unordered_access,0),vertices,{.size=vbytes,.structure_stride=4}) &&
           commands.set_compute_storage_buffer(key(unordered_access,1),validity,{.size=flagbytes,.structure_stride=4}) &&
           commands.dispatch({.group_count_x=(dispatch.vertices+63U)/64U,.group_count_y=1,.group_count_z=1});
}

} // namespace vice::runtime::experimental
