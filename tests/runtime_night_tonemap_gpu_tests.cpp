
// GPU test of the production runtime metering and tone-mapping shaders (ADR 0063).
// Extracts both shaders from scene_legacy.inc and renders an HDR scene made of
// emissive window patches (~150 nits) and a pale surface lit by the night sky.
#include <vice/render/rhi.hpp>
#include <vice/runtime/emissive.hpp>
#include <vice/runtime/environment_debug.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace vice;
using namespace vice::render;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "night tonemap GPU test failed: " << message << '\n';
    std::exit(1);
}

struct Rgba { float r, g, b, a; };
float luma(Rgba p) { return 0.2126F*p.r + 0.7152F*p.g + 0.0722F*p.b; }
float sat(Rgba p) {
    const float mx=std::max({p.r,p.g,p.b}), mn=std::min({p.r,p.g,p.b});
    return mx>0.0F ? (mx-mn)/mx : 0.0F;
}
float maxc(Rgba p) { return std::max({p.r,p.g,p.b}); }
void print(std::string_view label, Rgba p) {
    std::cerr << label << " = " << p.r << ',' << p.g << ',' << p.b << ',' << p.a
              << " sat=" << sat(p) << '\n';
}

std::string extract(const std::string& source, const std::string& name) {
    const std::string marker = name + " = R\"(";
    const auto begin = source.find(marker);
    require(begin != std::string::npos, "production shader found: " + name);
    const auto start = begin + marker.size();
    const auto end = source.find(")\";", start);
    require(end != std::string::npos, "production shader terminated");
    return source.substr(start, end-start);
}

ShaderBindingKey key(ShaderRegisterClass c, std::uint32_t b) {
    return ShaderBindingKey{.register_class=c,.binding=b};
}

std::vector<Rgba> read_texture(Device& device, Texture& texture) {
    const bool metal = device.backend() == Backend::metal;
    constexpr std::array resources{
        ShaderResourceBindingDesc{.register_class = ShaderRegisterClass::shader_resource, .binding = 0U},
        ShaderResourceBindingDesc{.register_class = ShaderRegisterClass::unordered_access, .binding = 0U},
    };
    constexpr std::string_view hlsl = R"(
Texture2D<float4> image : register(t0);
RWStructuredBuffer<float4> result : register(u0);
[numthreads(8,8,1)] void read_image(uint3 id : SV_DispatchThreadID) {
    uint w, h;
    image.GetDimensions(w, h);
    if (id.x >= w || id.y >= h) return;
    result[id.y * w + id.x] = image.Load(int3(id.xy, 0));
}
)";
    constexpr std::string_view msl = R"(
#include <metal_stdlib>
using namespace metal;
kernel void read_image(
    texture2d<float, access::read> image [[texture(0)]],
    device float4* result [[buffer(0)]],
    uint2 id [[thread_position_in_grid]]
) {
    if (id.x >= image.get_width() || id.y >= image.get_height()) return;
    result[id.y * image.get_width() + id.x] = image.read(id);
}
)";
    auto shader = device.create_shader_module(ShaderModuleDesc{
        .stage = ShaderStage::compute,
        .language = metal ? ShaderSourceLanguage::metal : ShaderSourceLanguage::hlsl,
        .source = metal ? msl : hlsl,
        .resources = resources,
        .entry_point = "read_image",
        .debug_name = "Shadow witness readback shader",
    });
    require(shader != nullptr, "shadow witness readback shader compiles");
    auto pipeline = device.create_compute_pipeline(ComputePipelineDesc{
        .compute_shader = shader.get(),
        .thread_group_size = {8U, 8U, 1U},
        .debug_name = "Shadow witness readback pipeline",
    });
    const std::size_t count = static_cast<std::size_t>(texture.width()) * texture.height();
    const std::size_t bytes = count * sizeof(Rgba);
    auto storage = device.create_buffer({
        .size = bytes,
        .usage = BufferUsage::storage | BufferUsage::copy_source,
        .memory = MemoryLocation::gpu_only,
        .debug_name = "Shadow witness readback storage",
    });
    auto readback = device.create_buffer({
        .size = bytes,
        .usage = BufferUsage::copy_destination,
        .memory = MemoryLocation::gpu_to_cpu,
        .debug_name = "Shadow witness readback buffer",
    });
    require(pipeline && storage && readback, "shadow witness readback resources allocate");
    auto commands = device.create_command_list();
    require(commands != nullptr && commands->set_compute_pipeline(*pipeline), "readback command list");
    require(commands->set_compute_texture({.register_class = ShaderRegisterClass::shader_resource, .binding = 0U}, texture),
        "readback texture bind");
    require(commands->set_compute_storage_buffer(
        {.register_class = ShaderRegisterClass::unordered_access, .binding = 0U}, *storage,
        {.offset = 0U, .size = bytes, .structure_stride = sizeof(Rgba)}), "readback buffer bind");
    require(commands->dispatch({
        .group_count_x = (texture.width() + 7U) / 8U,
        .group_count_y = (texture.height() + 7U) / 8U,
        .group_count_z = 1U}), "readback dispatch");
    require(commands->copy_buffer(*storage, 0U, *readback, 0U, bytes), "readback copy");
    const auto submission = device.submit(std::move(commands));
    require(submission != invalid_submission && device.wait_for_submission(submission), "readback completion");
    std::vector<Rgba> out(count);
    require(readback->read(0U, std::as_writable_bytes(std::span{out})), "readback CPU read");
    return out;
}

float aces(float x) {
    return std::clamp((x*(2.51F*x+0.03F))/(x*(2.43F*x+0.59F)+0.14F),0.0F,1.0F);
}
float srgb(float v) {
    v=std::clamp(v,0.0F,1.0F);
    return v<=0.0031308F ? v*12.92F : 1.055F*std::pow(v,1.0F/2.4F)-0.055F;
}
Rgba original_daylight(Rgba c, float exposure) {
    std::array<float,3> v{c.r*exposure,c.g*exposure,c.b*exposure};
    v[0]*=1.0F+0.035F*0.18F;
    v[2]*=1.0F-0.035F*0.18F;
    for(auto& x:v) x=std::max((x-0.18F)*1.06F+0.18F,0.0F);
    const float l=luma({v[0],v[1],v[2],1});
    for(auto& x:v) x=aces(std::max(l+(x-l)*0.94F,0.0F));
    const float ml=luma({v[0],v[1],v[2],1});
    const float h=std::clamp((ml-0.65F)/0.35F,0.0F,1.0F);
    const float d=h*h*(3.0F-2.0F*h)*0.42F;
    for(auto& x:v) x=srgb(ml+(x-ml)*(1.0F-d));
    return {v[0],v[1],v[2],1};
}

using Frame = std::array<float,24>;

void test_debug_controls() {
    if (!runtime::runtime_environment_debug_compiled) return;
    runtime::RuntimeAstronomySettings astro{};
    runtime::RuntimeEnvironmentDebugController ctrl{};
    std::string diag;
    require(ctrl.bloom_enabled() && ctrl.ibl_scale()==1.0F,"debug defaults");
    require(ctrl.apply_command_json("{\"action\":\"bloom\",\"enabled\":false}",astro,&diag),"live bloom off");
    require(!ctrl.bloom_enabled(),"bloom disabled");
    require(ctrl.apply_command_json("{\"action\":\"bloom\",\"enabled\":true}",astro,&diag),"live bloom on");
    require(ctrl.bloom_enabled(),"bloom enabled");
    require(ctrl.apply_command_json("{\"action\":\"ibl_scale\",\"scale\":0}",astro,&diag),"live IBL off");
    require(ctrl.ibl_scale()==0.0F,"IBL disabled");
    require(!ctrl.apply_command_json("{\"action\":\"ibl_scale\",\"scale\":-1}",astro,&diag),"negative IBL rejected");
    require(ctrl.apply_command_json("{\"action\":\"ibl_scale\",\"auto\":true}",astro,&diag),"live IBL auto");
    require(ctrl.ibl_scale()==1.0F,"IBL restored");

    const auto set=[&](const char* name,const char* value) {
#if defined(_WIN32)
        require(_putenv_s(name,value)==0,"set environment");
#else
        if (*value=='\0') require(unsetenv(name)==0,"unset environment");
        else require(setenv(name,value,1)==0,"set environment");
#endif
    };
    set("VICE_DEBUG_BLOOM","0");
    set("VICE_DEBUG_IBL_SCALE","0.25");
    const bool loaded=ctrl.load_from_environment(astro,&diag);
    set("VICE_DEBUG_BLOOM","");
    set("VICE_DEBUG_IBL_SCALE","");
    require(loaded && diag.empty(),"environment switches load");
    require(!ctrl.bloom_enabled() && std::abs(ctrl.ibl_scale()-0.25F)<1.0e-6F,"environment switches applied");
    std::cerr << "night render debug controls passed\n";
}
} // namespace

int main() {
    test_debug_controls();
    auto device=Device::create();
    require(device!=nullptr,"native render device creates");
    const bool metal=device->backend()==Backend::metal;

    std::ifstream input(std::string(VICE_SOURCE_DIR)+"/engine/runtime/src/scene_legacy.inc");
    std::stringstream buffer;
    buffer<<input.rdbuf();
    const std::string file=buffer.str();
    const std::string production=extract(file,metal?"tone_map_metal_source":"tone_map_hlsl_source");

    // Six vertical strips: dark background, three emissive windows and two pale
    // diffuse samples. Emissive values follow the ADR 0060 scale (250 nits = 1).
    const std::string generator = metal ? R"(
fragment float4 test_scene_fs(ToneMapVertexOut input [[stage_in]], constant ToneMapFrame& frame [[buffer(0)]]) {
    const int strip = int(clamp(input.uv.x * 6.0f, 0.0f, 5.0f));
    const int mode = int(frame.tone_map_data.x);
    const float gradient = 0.9f + 0.1f * input.uv.y;
    float3 c = float3(0.00002f, 0.000025f, 0.00004f);
    if (mode == 0 || mode == 1) {
        if (strip == 1) c = float3(1.0f, 0.75f, 0.35f) * frame.grade_lift.x * gradient;
        if (strip == 2) c = float3(1.0f, 0.75f, 0.35f) * frame.grade_lift.y;
        if (strip == 3) c = float3(0.35f, 0.65f, 1.0f) * frame.grade_lift.y;
        if (strip == 4) c = float3(0.0030f, 0.0030f, 0.0031f);
        if (strip == 5) c = float3(0.0008f, 0.00035f, 0.00012f);
        if (mode == 0 && strip >= 1 && strip <= 3) c = float3(0.00002f, 0.000025f, 0.00004f);
    } else {
        if (strip == 0) c = float3(0.20f, 0.20f, 0.20f);
        if (strip == 1) c = float3(0.41f, 0.3075f, 0.1435f);
        if (strip == 2) c = float3(0.60f, 0.45f, 0.21f);
        if (strip == 3) c = float3(0.21f, 0.39f, 0.60f);
        if (strip == 4) c = float3(0.80f, 0.80f, 0.80f);
        if (strip == 5) c = float3(1.50f, 1.20f, 0.90f);
    }
    return float4(c, 1.0f);
}
)" : R"(
float4 test_scene_fs(ToneMapVertexOut input) : SV_Target0 {
    const int strip = int(clamp(input.uv.x * 6.0, 0.0, 5.0));
    const int mode = int(tone_map_data.x);
    const float gradient = 0.9 + 0.1 * input.uv.y;
    float3 c = float3(0.00002, 0.000025, 0.00004);
    if (mode == 0 || mode == 1) {
        if (strip == 1) c = float3(1.0, 0.75, 0.35) * grade_lift.x * gradient;
        if (strip == 2) c = float3(1.0, 0.75, 0.35) * grade_lift.y;
        if (strip == 3) c = float3(0.35, 0.65, 1.0) * grade_lift.y;
        if (strip == 4) c = float3(0.0030, 0.0030, 0.0031);
        if (strip == 5) c = float3(0.0008, 0.00035, 0.00012);
        if (mode == 0 && strip >= 1 && strip <= 3) c = float3(0.00002, 0.000025, 0.00004);
    } else {
        if (strip == 0) c = float3(0.20, 0.20, 0.20);
        if (strip == 1) c = float3(0.41, 0.3075, 0.1435);
        if (strip == 2) c = float3(0.60, 0.45, 0.21);
        if (strip == 3) c = float3(0.21, 0.39, 0.60);
        if (strip == 4) c = float3(0.80, 0.80, 0.80);
        if (strip == 5) c = float3(1.50, 1.20, 0.90);
    }
    return float4(c, 1.0);
}
)";
    const std::string generated_source=production+generator;
    constexpr std::array resources{
        ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::constant_buffer,.binding=0U},
        ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::shader_resource,.binding=0U},
        ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::shader_resource,.binding=1U},
        ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::sampler,.binding=0U},
    };
    struct Pipe {
        std::unique_ptr<ShaderModule> vs,fs;
        std::unique_ptr<GraphicsPipeline> pipeline;
    };
    const auto make_pipe=[&](const std::string& source,const char* entry,TextureFormat format,bool bind_all) {
        Pipe p;
        const auto language=metal?ShaderSourceLanguage::metal:ShaderSourceLanguage::hlsl;
        p.vs=device->create_shader_module(ShaderModuleDesc{
            .stage=ShaderStage::vertex,.language=language,.source=production,
            .entry_point="vice_runtime_tonemap_vs",.debug_name="Night test vertex"});
        p.fs=device->create_shader_module(ShaderModuleDesc{
            .stage=ShaderStage::fragment,.language=language,.source=source,
            .resources=bind_all?std::span<const ShaderResourceBindingDesc>(resources):std::span<const ShaderResourceBindingDesc>(resources.data(),1),
            .entry_point=entry,.debug_name="Night test fragment"});
        require(p.vs && p.fs,std::string("shader compiles: ")+entry);
        GraphicsPipelineDesc desc;
        desc.vertex_shader=p.vs.get();
        desc.fragment_shader=p.fs.get();
        desc.color_format=format;
        desc.cull_mode=CullMode::none;
        p.pipeline=device->create_graphics_pipeline(desc);
        require(p.pipeline!=nullptr,std::string("pipeline creates: ")+entry);
        return p;
    };
    auto generate=make_pipe(generated_source,"test_scene_fs",TextureFormat::rgba16_float,false);
    auto meter=make_pipe(production,"vice_runtime_meter_fs",TextureFormat::rgba16_float,true);
    auto tone=make_pipe(production,"vice_runtime_tonemap_fs",TextureFormat::bgra8_unorm,true);

    constexpr std::uint32_t width=192U,height=96U;
    const auto texture=[&](std::uint32_t w,std::uint32_t h,TextureFormat format) {
        TextureDesc d;
        d.width=w;d.height=h;d.format=format;
        d.usage=TextureUsage::color_attachment|TextureUsage::sampled|TextureUsage::copy_source;
        auto t=device->create_texture(d);
        require(t!=nullptr,"texture allocates");
        return t;
    };
    auto hdr=texture(width,height,TextureFormat::rgba16_float);
    auto exposure=texture(1U,1U,TextureFormat::rgba16_float);
    auto exposure_next=texture(1U,1U,TextureFormat::rgba16_float);
    auto output=texture(width,height,TextureFormat::bgra8_unorm);
    auto sampler=device->create_sampler(SamplerDesc{});
    require(sampler!=nullptr,"sampler creates");

    const auto draw=[&](Pipe& p,Texture& target,const Frame& frame,Texture* scene,Texture* history) {
        BufferDesc bd;
        bd.size=256U;
        bd.usage=BufferUsage::uniform;
        bd.memory=MemoryLocation::cpu_to_gpu;
        auto constants=device->create_buffer(bd);
        require(constants!=nullptr,"constants allocate");
        require(constants->write(0U,std::as_bytes(std::span{frame})),"constants write");
        auto commands=device->create_command_list();
        require(commands!=nullptr,"command list");
        RenderPassDesc pass;
        require(commands->begin_render_pass(target,pass),"begin pass");
        require(commands->set_viewport(Viewport{.width=static_cast<float>(target.width()),.height=static_cast<float>(target.height())}),"viewport");
        require(commands->set_scissor_rect(ScissorRect{.width=target.width(),.height=target.height()}),"scissor");
        require(commands->set_graphics_pipeline(*p.pipeline),"pipeline bind");
        require(commands->set_graphics_constant_buffer(key(ShaderRegisterClass::constant_buffer,0U),*constants,0U,sizeof(Frame)),"constant bind");
        if(scene && history) {
            require(commands->set_graphics_texture(key(ShaderRegisterClass::shader_resource,0U),*scene),"scene bind");
            require(commands->set_graphics_texture(key(ShaderRegisterClass::shader_resource,1U),*history),"exposure bind");
            require(commands->set_graphics_sampler(key(ShaderRegisterClass::sampler,0U),*sampler),"sampler bind");
        }
        require(commands->draw(3U) && commands->end_render_pass(),"draw");
        const auto submission=device->submit(std::move(commands));
        require(submission!=invalid_submission && device->wait_for_submission(submission),"submission");
    };

    {
        auto commands=device->create_command_list();
        RenderPassDesc clear;
        clear.clear_color=Color{1.0F,0.18F,0.0F,1.0F};
        require(commands && commands->begin_render_pass(*exposure,clear) && commands->end_render_pass(),"initialize exposure");
        const auto submission=device->submit(std::move(commands));
        require(submission!=invalid_submission && device->wait_for_submission(submission),"initialize exposure submit");
    }

    Frame defaults{};
    defaults[0]=1.0F;
    defaults[2]=0.35F;
    defaults[3]=1.50F;
    defaults[8]=1.06F;
    defaults[9]=0.94F;
    defaults[10]=0.035F;
    defaults[16]=defaults[17]=defaults[18]=1.0F;
    defaults[20]=defaults[21]=defaults[22]=1.0F;

    struct Result { std::vector<Rgba> hdr,display; Rgba exposure; };
    const auto render_case=[&](int mode) {
        Frame gen=defaults;
        gen[0]=static_cast<float>(mode);
        gen[12]=runtime::emissive_legacy_from_nits(125.0F);
        gen[13]=runtime::emissive_legacy_from_nits(150.0F);
        draw(generate,*hdr,gen,nullptr,nullptr);
        Frame m=defaults;
        m[0]=0.0F;m[1]=0.0F;m[2]=1.0F;m[3]=1.0F;
        draw(meter,*exposure,m,hdr.get(),exposure_next.get());
        draw(tone,*output,defaults,hdr.get(),exposure.get());
        return Result{read_texture(*device,*hdr),read_texture(*device,*output),read_texture(*device,*exposure)[0]};
    };
    const auto at=[&](const std::vector<Rgba>& image,int strip,std::uint32_t y=48U) {
        const std::uint32_t x=static_cast<std::uint32_t>((static_cast<float>(strip)+0.5F)*static_cast<float>(width)/6.0F);
        return image[static_cast<std::size_t>(y)*width+x];
    };

    const auto field=render_case(0);
    const auto city=render_case(1);
    const auto day=render_case(2);
    print("dark field exposure",field.exposure);
    print("city night exposure",city.exposure);
    print("daylight exposure",day.exposure);
    require(field.exposure.r>40.0F,"dark field adapts strongly");
    require(city.exposure.r<20.0F && city.exposure.r*4.0F<field.exposure.r,"city lights reduce adaptation");

    for(int strip=1;strip<=4;++strip) {
        std::cerr<<"strip "<<strip<<'\n';
        print("  city HDR",at(city.hdr,strip));
        print("  city display",at(city.display,strip));
        print("  field display",at(field.display,strip));
    }
    const auto warm125=at(city.display,1);
    const auto warm150=at(city.display,2);
    const auto cool150=at(city.display,3);
    require(maxc(warm125)<0.97F && maxc(warm150)<0.97F && maxc(cool150)<0.97F,"emissive windows are not flat white");
    require(warm125.r>warm125.g && warm125.g>warm125.b && sat(warm125)>0.2F,"125 nit warm window keeps hue");
    require(warm150.r>warm150.g && warm150.g>warm150.b && sat(warm150)>0.2F,"150 nit warm window keeps hue");
    require(cool150.b>cool150.g && cool150.g>cool150.r && sat(cool150)>0.2F,"150 nit cool window keeps hue");
    require(luma(warm150)>luma(warm125)+0.008F,"different emissive brightness remains distinguishable");
    const auto pale=at(city.display,4);
    require(maxc(pale)<0.97F && maxc(at(field.display,4))<0.97F,"pale night surface does not clip");
    print("city dim surface",at(city.display,5));
    print("field dim surface",at(field.display,5));
    require(maxc(at(city.display,5))<0.97F,"dim city surface does not clip");

    // Continued adaptation keeps the stored night state.
    Frame continued=defaults;
    continued[0]=0.016F;continued[1]=1.0F;continued[2]=1.0F;continued[3]=1.0F;
    // Regenerate the city image because daylight was rendered last.
    Frame gen=defaults;
    gen[0]=1.0F;
    gen[12]=runtime::emissive_legacy_from_nits(125.0F);
    gen[13]=runtime::emissive_legacy_from_nits(150.0F);
    draw(generate,*hdr,gen,nullptr,nullptr);
    draw(meter,*exposure_next,continued,hdr.get(),exposure.get());
    const auto next=read_texture(*device,*exposure_next)[0];
    print("continued city exposure",next);
    require(std::abs(next.r-city.exposure.r)<0.1F && next.b>0.9F,"continued adaptation preserves city exposure and night state");

    require(day.exposure.r>=0.62F-0.002F && day.exposure.r<=1.72F+0.002F && day.exposure.b==0.0F,"daylight retains daylight metering");
    for(int strip=0;strip<6;++strip) {
        const auto actual=at(day.display,strip);
        const auto expected=original_daylight(at(day.hdr,strip),day.exposure.r);
        print(std::string("daylight strip ")+std::to_string(strip),actual);
        require(std::abs(actual.r-expected.r)<=3.0F/255.0F &&
                std::abs(actual.g-expected.g)<=3.0F/255.0F &&
                std::abs(actual.b-expected.b)<=3.0F/255.0F,"daylight matches original tone mapping");
    }
    std::cerr<<"Night tonemap GPU test finished\n";
    return 0;
}
