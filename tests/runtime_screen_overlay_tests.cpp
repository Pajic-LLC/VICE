#include "../engine/runtime/src/screen_overlay_pass.hpp"
#include <cassert>
#include <limits>
#include <vector>

using namespace vice;
using namespace vice::runtime;
namespace {
struct Buffer final:render::Buffer {
    std::uint64_t bytes=0;
    std::vector<std::byte>* data;
    Buffer(std::uint64_t size,std::vector<std::byte>& out):bytes(size),data(&out){}
    std::uint64_t size()const noexcept override{return bytes;}
    render::BufferUsage usage()const noexcept override{return render::BufferUsage::vertex;}
    render::MemoryLocation memory_location()const noexcept override{return render::MemoryLocation::cpu_to_gpu;}
    bool write(std::uint64_t off,std::span<const std::byte> src)override{
        assert(off==0 && src.size()<=bytes);data->assign(src.begin(),src.end());return true;
    }
    bool read(std::uint64_t,std::span<std::byte>)override{return false;}
};
struct Shader final:render::ShaderModule {
    render::ShaderStage value;
    explicit Shader(render::ShaderStage v):value(v){}
    render::ShaderStage stage()const noexcept override{return value;}
};
struct Pipeline final:render::GraphicsPipeline {
    render::PrimitiveTopology topology()const noexcept override{return render::PrimitiveTopology::triangle_list;}
};
struct Device final:render::Device{
    render::Backend kind;
    unsigned shaders=0,buffers=0,pipelines=0;
    std::vector<std::byte> uploaded;
    bool fail_shader=false;
    explicit Device(render::Backend v):kind(v){}
    render::Backend backend()const noexcept override{return kind;}
    render::DeviceCapabilities capabilities()const noexcept override{return {};}
    std::unique_ptr<render::Buffer> create_buffer(const render::BufferDesc& d)override{
        ++buffers;assert(d.size==module::screen_overlay_capacity*6*sizeof(OverlayVertex));return std::make_unique<Buffer>(d.size,uploaded);
    }
    std::unique_ptr<render::Texture> create_texture(const render::TextureDesc&)override{assert(false);return {};}
    std::unique_ptr<render::Sampler> create_sampler(const render::SamplerDesc&)override{assert(false);return {};}
    std::unique_ptr<render::ShaderModule> create_shader_module(const render::ShaderModuleDesc& d)override{
        ++shaders;assert(render::is_valid(d)&&d.resources.empty());
        assert(d.language==(kind==render::Backend::metal?render::ShaderSourceLanguage::metal:render::ShaderSourceLanguage::hlsl));
        assert(d.entry_point==(d.stage==render::ShaderStage::vertex?"vice_screen_overlay_vs":"vice_screen_overlay_fs"));
        if(fail_shader)return {};
        return std::make_unique<Shader>(d.stage);
    }
    std::unique_ptr<render::ShaderModule> create_shader_module(const render::ShaderBinaryDesc&)override{assert(false);return {};}
    std::unique_ptr<render::GraphicsPipeline> create_graphics_pipeline(const render::GraphicsPipelineDesc& d)override{
        ++pipelines;assert(render::is_valid(d)&&d.blend==render::BlendMode::alpha&&!d.write_alpha);
        assert(!d.depth.test_enabled&&!d.depth.write_enabled&&d.cull_mode==render::CullMode::none);
        assert(d.color_format==render::TextureFormat::bgra8_unorm&&d.vertex_buffers.size()==1&&d.vertex_buffers.front().stride==sizeof(OverlayVertex));
        return std::make_unique<Pipeline>();
    }
    std::unique_ptr<render::CommandList> create_command_list()override{assert(false);return {};}
    render::SubmissionId submit(std::unique_ptr<render::CommandList>)override{assert(false);return {};}
    render::SubmissionId completed_submission()const noexcept override{return {};}
    bool wait_for_submission(render::SubmissionId)override{return false;}
    bool wait_idle()override{return false;}
    std::unique_ptr<render::Swapchain> create_swapchain(platform::Window&)override{assert(false);return {};}
};
struct List final:render::CommandList{
    unsigned pipeline=0,buffer=0,draws=0,vertices=0;
    bool copy_buffer(render::Buffer&,std::uint64_t,render::Buffer&,std::uint64_t,std::uint64_t)override{return false;}
    bool begin_render_pass(render::Swapchain&,const render::RenderPassDesc&)override{return false;}
    bool begin_render_pass(render::Texture&,const render::RenderPassDesc&)override{return false;}
    bool begin_depth_render_pass(render::Texture&,float,bool)override{return false;}
    bool set_viewport(const render::Viewport&)override{return false;}
    bool set_scissor_rect(const render::ScissorRect&)override{return false;}
    bool set_graphics_pipeline(render::GraphicsPipeline&)override{++pipeline;return true;}
    bool set_vertex_buffer(std::uint32_t slot,render::Buffer& v,std::uint64_t off)override{assert(slot==0&&off==0&&v.usage()==render::BufferUsage::vertex);++buffer;return true;}
    bool set_graphics_constant_buffer(const render::ShaderBindingKey&,render::Buffer&,std::uint64_t,std::uint64_t)override{return false;}
    bool set_graphics_buffer(const render::ShaderBindingKey&,render::Buffer&,const render::BufferViewDesc&)override{return false;}
    bool set_graphics_storage_buffer(const render::ShaderBindingKey&,render::Buffer&,const render::BufferViewDesc&)override{return false;}
    bool set_graphics_texture(const render::ShaderBindingKey&,render::Texture&)override{return false;}
    bool set_graphics_storage_texture(const render::ShaderBindingKey&,render::Texture&)override{return false;}
    bool set_graphics_sampler(const render::ShaderBindingKey&,render::Sampler&)override{return false;}
    bool draw(std::uint32_t n,std::uint32_t instances,std::uint32_t first,std::uint32_t base)override{assert(instances==1&&first==0&&base==0);++draws;vertices=n;return true;}
    bool end_render_pass()override{return false;}
    bool present(render::Swapchain&)override{return false;}
};
module::ScreenOverlayRect fixture_rect(float right=.75F,float radius=.5F) {
    return {.left=.25F,.top=.25F,.right=right,.bottom=.5F,.corner_fraction=radius,.color={.8F,.2F,.1F,.7F}};
}
}
int main(){
    static_assert(module::frame_v1_pre_overlay_extent==32);
    module::Frame f;f.overlay[0]=fixture_rect();f.overlay_count=1;
    assert(!module::screen_overlay_available(f)&&copy_screen_overlay(f).count==0);
    f.overlay_capacity=module::screen_overlay_capacity;
    const auto extent=f.size;
    f.size=module::frame_v1_pre_overlay_extent;
    assert(copy_screen_overlay(f).count==0);
    f.size=extent;
    const auto good=copy_screen_overlay(f);
    assert(good.count==1&&good.rects[0].color.alpha==.7F);
    f.overlay[0].right=.5F;assert(good.rects[0].right==.75F); // owned copy
    f.overlay_count=module::screen_overlay_capacity+1;assert(copy_screen_overlay(f).count==0);
    f.overlay_count=2;f.overlay[1]=fixture_rect();f.overlay[1].color.red=std::numeric_limits<float>::quiet_NaN();
    assert(copy_screen_overlay(f).count==0);
    f.overlay[1]=fixture_rect();f.overlay[1].corner_fraction=.6F;assert(copy_screen_overlay(f).count==0);
    f.overlay[1]=fixture_rect(1.1F);assert(copy_screen_overlay(f).count==0);
    f.overlay[1]=fixture_rect();f.overlay[1].bottom=.25F;assert(copy_screen_overlay(f).count==0);
    const auto mesh=make_overlay_mesh(good,1000,500);
    assert(mesh.count==6&&mesh.vertices[0].local_px[0]==-251.F&&mesh.vertices[0].local_px[1]==-63.5F);
    assert(mesh.vertices[0].ndc[0]<-.5F&&mesh.vertices[0].ndc[1]>.5F);
    assert(mesh.vertices[5].ndc[0]>.5F&&mesh.vertices[5].ndc[1]<0.F);
    assert(mesh.vertices[0].shape_px[2]==62.5F);
    assert(make_overlay_mesh(good,500,1000).vertices[0].shape_px[2]==125.F);
    assert(make_overlay_mesh(good,0,500).count==0);
    auto many=good;many.count=module::screen_overlay_capacity;many.rects.fill(fixture_rect());
    many.rects[0].color.alpha=0;many.rects[1].color.red=.1F;
    const auto batch=make_overlay_mesh(many,1920,1080);
    assert(batch.count==6*(module::screen_overlay_capacity-1)&&batch.vertices[0].rgba[0]==.1F&&batch.vertices[6].rgba[0]==.8F);
    // Portable charge track/fill and focus marker. Screen anchor is a
    // deliberately supplied neutral screen point, never fake projection.
    ScreenOverlay hud;hud.count=4;
    hud.rects[0]={.left=.25F,.top=.85F,.right=.75F,.bottom=.88F,.corner_fraction=.5F,.color={.05F,.05F,.05F,.8F}};
    hud.rects[1]=hud.rects[0];hud.rects[1].right=.5F;hud.rects[1].color={1,.7F,.2F,1};
    hud.rects[2]={.left=.59F,.top=.38F,.right=.61F,.bottom=.39F,.color={1,1,1,1}};
    hud.rects[3]=hud.rects[2];hud.rects[3].top=.41F;hud.rects[3].bottom=.42F;
    const auto hud_mesh=make_overlay_mesh(hud,1000,500);
    assert(hud_mesh.count==24&&hud_mesh.vertices[0].shape_px[0]==250.F&&hud_mesh.vertices[6].shape_px[0]==125.F);
    assert(hud_mesh.vertices[0].rgba[0]==.05F&&hud_mesh.vertices[6].rgba[0]==1.F);
    assert(hud_mesh.vertices[12].ndc[1]>hud_mesh.vertices[18].ndc[1]);
    for(auto backend:{render::Backend::metal,render::Backend::direct3d12}){
        Device d(backend);List list;detail::ScreenOverlayPass pass;
        const auto format=render::TextureFormat::bgra8_unorm;
        assert(pass.prepare(d,format,1280,720)&&pass.draw(list));
        assert(!d.shaders&&!d.buffers&&!d.pipelines&&!list.draws);
        pass.set(many);assert(pass.prepare(d,format,1280,720)&&pass.draw(list));
        assert(d.shaders==2&&d.pipelines==1&&d.buffers==1&&list.draws==1&&list.vertices==batch.count);
        const auto expected=make_overlay_mesh(many,1280,720);
        const auto expected_bytes=std::as_bytes(expected.view());
        assert(std::ranges::equal(d.uploaded,expected_bytes));
        assert(pass.prepare(d,format,1280,720)&&pass.draw(list)&&list.draws==1);
        pass.set(good);assert(pass.prepare(d,format,640,360)&&pass.draw(list));
        assert(d.shaders==2&&d.buffers==1&&list.draws==2&&list.vertices==6);
        auto invalid=good;invalid.count=33;pass.set(invalid);
        assert(pass.prepare(d,format,640,360)&&pass.draw(list)&&list.draws==2);
        pass.set(good);assert(!pass.prepare(d,render::TextureFormat::rgba8_unorm_srgb,640,360)&&pass.draw(list)&&list.draws==2);
        Device broken(backend);broken.fail_shader=true;detail::ScreenOverlayPass unsupported;
        unsupported.set(good);assert(!unsupported.prepare(broken,format,640,360)&&unsupported.draw(list)&&list.draws==2);
    }
}
