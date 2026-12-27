#include "depth_shaders.hpp"
#include "directional_shadow_tile_clear.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <span>

namespace {
using namespace vice::render;
using namespace vice::runtime::detail;
void require(bool okay,const char* what) { if(!okay) { std::cerr<<what<<'\n';std::exit(1); } }
constexpr unsigned extent=64U;
}
int main() {
    auto d=Device::create();require(d!=nullptr,"native device");
    const bool metal=d->backend()==Backend::metal;
    auto vs=d->create_shader_module({.stage=ShaderStage::vertex,
        .language=metal?ShaderSourceLanguage::metal:ShaderSourceLanguage::hlsl,
        .source=metal?gpu_shadow_metal_source:gpu_shadow_hlsl_source,.resources={},
        .entry_point="vice_shadow_clear_vs",.debug_name="Actual tile repair vertex"});
    require(vs!=nullptr,"production repair shader compiles");
    GraphicsPipelineDesc desc{};desc.vertex_shader=vs.get();desc.fragment_shader=nullptr;
    desc.color_format=TextureFormat::undefined;desc.cull_mode=CullMode::none;
    desc.depth={.format=TextureFormat::depth32_float,.test_enabled=true,.write_enabled=true,.compare=CompareOp::always};
    auto clear=d->create_graphics_pipeline(desc);desc.depth.compare=CompareOp::less;
    auto depth=d->create_graphics_pipeline(desc);require(clear && depth,"native depth pipelines");
    auto map=d->create_texture({.width=extent,.height=extent,.format=TextureFormat::depth32_float,
        .usage=TextureUsage::depth_attachment|TextureUsage::sampled,.debug_name="Neutral depth map"});
    require(map!=nullptr,"native depth map");
    constexpr ShaderBindingKey srv{.register_class=ShaderRegisterClass::shader_resource,.binding=0U};
    constexpr ShaderBindingKey uav{.register_class=ShaderRegisterClass::unordered_access,.binding=0U};
    constexpr std::array resources{ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::shader_resource,.binding=0U},
                                  ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::unordered_access,.binding=0U}};
    constexpr std::string_view cs_d3d=R"(
Texture2D<float> image:register(t0); RWStructuredBuffer<float> outDepth:register(u0);
[numthreads(8,8,1)] void probe(uint3 t:SV_DispatchThreadID) { outDepth[t.y*64+t.x]=image.Load(int3(t.xy,0)); })";
    constexpr std::string_view cs_metal=R"(
#include <metal_stdlib>
using namespace metal;
kernel void probe(depth2d<float> image [[texture(0)]], device float* outDepth [[buffer(0)]], uint2 t [[thread_position_in_grid]]) {
    constexpr sampler point(coord::normalized,address::clamp_to_edge,filter::nearest);
    outDepth[t.y*64+t.x]=image.sample(point,(float2(t)+0.5f)/64.f,level(0));
})";
    auto cs=d->create_shader_module({.stage=ShaderStage::compute,.language=metal?ShaderSourceLanguage::metal:ShaderSourceLanguage::hlsl,
        .source=metal?cs_metal:cs_d3d,.resources=resources,.entry_point="probe",.debug_name="Neutral shadow depth read"});
    require(cs!=nullptr,"native comparison shader");
    auto compute=d->create_compute_pipeline({.compute_shader=cs.get(),.thread_group_size={8,8,1},.debug_name="Read depth"});
    constexpr auto bytes=extent*extent*sizeof(float);
    auto out=d->create_buffer({.size=bytes,.usage=BufferUsage::storage|BufferUsage::copy_source,.memory=MemoryLocation::gpu_only,.debug_name="Neutral shadow samples"});
    auto src=d->create_buffer({.size=bytes,.usage=BufferUsage::copy_destination,.memory=MemoryLocation::gpu_to_cpu,.debug_name="Neutral shadow readback"});
    require(compute && out && src,"readback resources");
    using Image=std::array<float,extent*extent>;
    auto frame=[&](unsigned state) {
        auto c=d->create_command_list();require(c!=nullptr,"commands");
        require(c->begin_depth_render_pass(*map,1.F,state!=1U) &&
                c->set_viewport({.width=64.F,.height=64.F}),"begin depth render");
        if(state==1U) {
            // Both footprints must clear: the old near occluder revealed a static
            // medium-depth blocker; the new one lies in another quadrant.
            const auto tiles=(ShadowTiles{3}<<9U)|(ShadowTiles{3}<<17U)|(ShadowTiles{3}<<45U)|(ShadowTiles{3}<<53U);
            require(clear_directional_shadow_tiles(*c,*clear,tiles,extent),"production partial-depth repair");
        }
        require(c->set_graphics_pipeline(*depth),"draw pipeline");
        auto shape=[&](ScissorRect r,float z) {
            require(c->set_viewport({.width=64.F,.height=64.F,.min_depth=0.F,.max_depth=z}) &&
                    c->set_scissor_rect(r) && c->draw(3U),"rectangular occluder");
        };
        // An unrelated distant occluder is intentionally NOT replayed during partial repair.
        if(state!=1U) shape({.x=49,.y=1,.width=10,.height=7},.375F);
        shape({.x=2,.y=3,.width=30,.height=29},.75F);
        if(state==0U) shape({.x=9,.y=10,.width=12,.height=12},.25F);
        else shape({.x=40,.y=40,.width=10,.height=10},.125F);
        require(c->end_render_pass() && c->set_compute_pipeline(*compute) && c->set_compute_texture(srv,*map) &&
            c->set_compute_storage_buffer(uav,*out,{.offset=0U,.size=bytes,.structure_stride=sizeof(float)}) &&
            c->dispatch({.group_count_x=8,.group_count_y=8,.group_count_z=1}) &&
            c->copy_buffer(*out,0,*src,0,bytes),"native depth observation");
        const auto submit=d->submit(std::move(c));require(submit!=invalid_submission && d->wait_for_submission(submit),"depth work completed");
        Image image{};require(src->read(0,std::as_writable_bytes(std::span{image})),"actual GPU readback");return image;
    };
    const auto old=frame(0U), repaired=frame(1U), full=frame(2U);
    require(old!=full && full==repaired,"all 4096 native repaired depth texels match full redraw");
    require(old[13U*64U+12U]==.25F && full[13U*64U+12U]==.75F &&
            full[44U*64U+44U]==.125F && full[3U*64U+51U]==.375F && full[63U*64U]==1.F,
            "positive occlusion, reveal, movement, untouched blocker and sky controls");
    std::cout<<"PASS native depth repair: restored old footprint, new foreground, retained prior distant depth; all 4096 texels exact\n";
}
