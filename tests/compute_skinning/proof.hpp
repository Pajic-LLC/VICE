#pragma once
#include <vice/runtime/compute_skinning.hpp>
#include <vice/render/shader_asset.hpp>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace skin_proof {
using namespace vice;
using namespace vice::render;
inline void require(bool ok, const char* why) {
    if(!ok) { std::cerr << why << '\n'; std::exit(1); }
}
struct Runner {
    std::unique_ptr<Device> gpu = Device::create();
    CookedShaderLoadResult shader;
    std::unique_ptr<ComputePipeline> pipeline;
    std::size_t compared{};
    float max_position{}, max_normal{};
    explicit Runner(const std::filesystem::path& path) {
        require(bool(gpu),"native device unavailable");
        shader=load_cooked_shader(*gpu,path);
        require(shader && shader.compute_thread_group_size.has_value(),"cooked skin compute shader");
        require(shader.compute_thread_group_size->x==64 && shader.compute_thread_group_size->y==1 &&
                shader.compute_thread_group_size->z==1,"skin compute group size");
        pipeline=gpu->create_compute_pipeline({.compute_shader=shader.module.get(),
            .thread_group_size=*shader.compute_thread_group_size, .debug_name="Skin validation"});
        require(bool(pipeline),"create pipeline");
    }
    void compare(std::span<const MeshVertex> bind,const presentation::Skin& skin,
                 std::span<const math::Mat4> palette,bool expect_valid=true) {
        using runtime::experimental::encode_skin_deformation;
        using runtime::experimental::SkinDispatch;
        const auto n=static_cast<std::uint32_t>(bind.size());
        require(n && skin.vertices.size()==n,"skin topology");
        auto make=[&](std::size_t bytes,BufferUsage usage,MemoryLocation memory) {
            auto b=gpu->create_buffer({.size=bytes,.usage=usage,.memory=memory,.debug_name="Skin proof buffer"});
            require(bool(b),"allocate buffer");return b;
        };
        auto cmds=gpu->create_command_list();require(bool(cmds),"command list");
        std::vector<std::unique_ptr<Buffer>> uploads;
        auto input=[&](auto values){
            auto data=std::as_bytes(values);
            auto staging=make(data.size(),BufferUsage::copy_source,MemoryLocation::cpu_to_gpu);
            auto b=make(data.size(),BufferUsage::storage|BufferUsage::copy_destination,MemoryLocation::gpu_only);
            require(staging->write(0,data) && cmds->copy_buffer(*staging,0,*b,0,data.size()),"stage input");
            uploads.push_back(std::move(staging));return b;
        };
        auto source=input(bind), weights=input(std::span{skin.vertices}), matrices=input(palette);
        auto cb=make(256,BufferUsage::uniform,MemoryLocation::cpu_to_gpu);
        auto output=make(bind.size_bytes(),BufferUsage::vertex|BufferUsage::storage|BufferUsage::copy_source,MemoryLocation::gpu_only);
        auto mask=make(n*sizeof(std::uint32_t),BufferUsage::storage|BufferUsage::copy_source,MemoryLocation::gpu_only);
        auto read=make(bind.size_bytes(),BufferUsage::copy_destination,MemoryLocation::gpu_to_cpu);
        auto maskread=make(mask->size(),BufferUsage::copy_destination,MemoryLocation::gpu_to_cpu);
        SkinDispatch dispatch{n,static_cast<std::uint32_t>(palette.size())};
        require(!encode_skin_deformation(*cmds,*pipeline,dispatch,*cb,*source,*weights,*matrices,*source,*mask),"reject aliased output");
        require(encode_skin_deformation(*cmds,*pipeline,dispatch,*cb,*source,*weights,*matrices,*output,*mask),"encode");
        require(cmds->copy_buffer(*output,0,*read,0,bind.size_bytes()) && cmds->copy_buffer(*mask,0,*maskread,0,mask->size()),"copy");
        auto id=gpu->submit(std::move(cmds));require(id!=invalid_submission && gpu->wait_for_submission(id),"fixture completion");
        std::vector<MeshVertex> result(n);std::vector<std::uint32_t> valid(n);
        require(read->read(0,std::as_writable_bytes(std::span{result})) &&
                maskread->read(0,std::as_writable_bytes(std::span{valid})),"fixture readback");
        std::vector<presentation::SkinVertex> input_vertices,reference;
        for(const auto& v:bind)input_vertices.push_back({{v.position[0],v.position[1],v.position[2]},
                                                          {v.normal[0],v.normal[1],v.normal[2]}});
        const bool cpu_ok=presentation::deform_skin(skin,palette,input_vertices,reference);
        require(cpu_ok==expect_valid,"reference outcome");
        if(!expect_valid) {require(std::ranges::find(valid,0U)!=valid.end(),"invalid output must be marked");return;}
        for(std::size_t i=0;i<bind.size();++i){
            require(valid[i]==1,"GPU invalid pose vertex");
            const auto& r=reference[i];const float p[]={r.position.x,r.position.y,r.position.z};
            const float norm[]={r.normal.x,r.normal.y,r.normal.z};
            for(unsigned c=0;c<3;++c){
                const float dp=std::abs(result[i].position[c]-p[c]),dn=std::abs(result[i].normal[c]-norm[c]);
                require(dp<=1.0e-4F && dn<=1.0e-4F,"deformed position / normalized shading normal differs");
                max_position=std::max(max_position,dp);max_normal=std::max(max_normal,dn);
            }
            require(!std::memcmp(bind[i].color,result[i].color,sizeof(bind[i].color)) &&
                    !std::memcmp(bind[i].uv,result[i].uv,sizeof(bind[i].uv)),"color/UV changed");
        }
        compared+=bind.size();
    }
};
} // namespace skin_proof
