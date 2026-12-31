#include <vice/render/environment_asset.hpp>
#include <vice/tools/environment_cooker.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifndef VICE_ENVIRONMENT_CPU_ONLY
#include "../engine/runtime/src/environment_pipeline.hpp"
#include <vice/render/rhi.hpp>
#include <vice/runtime/runtime.hpp>
#include <vice/runtime/scene.hpp>
#include <chrono>
#include <filesystem>
#include <system_error>
#endif

namespace {
using namespace vice;
using RGBA = std::array<float,4>;
constexpr float gray = 184.F/1024.F; // exact neutral RGBE radiance, approximately 18% gray
constexpr std::uint32_t W=32U,H=16U,levels=6U;
constexpr std::array<float,6> roughnesses{0.F,.1F,.2F,.4F,.6F,1.F};
constexpr std::array<std::array<float,2>,2> positions{{{15.5F/32.F,7.5F/16.F},{23.5F/32.F,7.5F/16.F}}};
void require(bool condition, std::string_view why) {
    if (!condition) { std::cerr << "Environment color test: " << why << '\n'; std::exit(1); }
}

struct Cooked { render::EnvironmentAsset asset; std::vector<std::byte> bytes; };
Cooked make_environment(bool directional) {
    const std::string manifest =
        std::string{"vice-environment 1\nid 924f9321-3503-4e00-ae6a-00000000000"} +
        (directional ? "2\n" : "1\n") +
        "image \"studio.hdr\"\ncolor_space linear\n" +
        (directional ? "scope local\n" : "scope global\nbackground_intensity 1\n") +
        "intensity 1\nrotation_degrees 0\nirradiance_size 8 4\nspecular_size 32 16\n"
        "specular_mips 6\nbrdf_lut_size 8\nsamples 128\n";
    auto parsed = tools::environment_cooker::parse_source_manifest(manifest);
    require(parsed.source.has_value(), parsed.diagnostics);
    std::string image = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 16 +X 32\n";
    const std::array<char,4> neutral{char(184),char(184),char(184),char(126)};
    const std::array<char,4> bright{char(128),char(64),char(32),char(132)}; // 8,4,2 radiance
    for(std::uint32_t y=0;y<H;++y) for(std::uint32_t x=0;x<W;++x) {
        const auto& pixel = directional && x>=14U && x<=16U && y>=6U && y<=8U ? bright : neutral;
        image.append(pixel.data(),pixel.size());
    }
    const auto pixels = std::as_bytes(std::span{image.data(),image.size()});
    auto cooked=tools::environment_cooker::cook(*parsed.source,pixels);
    require(cooked.success,cooked.diagnostics);
    auto decoded=render::decode_environment_asset(cooked.bytes);
    require(decoded.asset.has_value(),decoded.diagnostics);
    return {std::move(*decoded.asset),std::move(cooked.bytes)};
}

float read_half(std::span<const std::byte> bytes, std::size_t offset) {
    require(offset+1U<bytes.size(),"half-float payload bounds");
    const unsigned bits=std::to_integer<unsigned>(bytes[offset]) |
        (std::to_integer<unsigned>(bytes[offset+1U])<<8U);
    const unsigned exponent=(bits>>10U)&31U, mantissa=bits&1023U;
    require(exponent!=31U,"prefilter/lut must remain finite");
    const float value=exponent==0U ? std::ldexp(static_cast<float>(mantissa)/1024.F,-14) :
        std::ldexp(1.F+static_cast<float>(mantissa)/1024.F,static_cast<int>(exponent)-15);
    return bits&0x8000U ? -value : value;
}
RGBA rgba(std::span<const std::byte> bytes,std::size_t pixel) {
    RGBA result{};
    for(std::size_t c=0;c<4U;++c) result[c]=read_half(bytes,pixel*8U+c*2U);
    return result;
}

std::uint32_t mip_extent(std::uint32_t extent,std::uint32_t level) { return std::max(1U,extent>>level); }

// Independent CPU bilinear reconstruction of the exact cooked RGBA16F texels;
// native runtime environment sampler repeats longitude and clamps latitude.
RGBA sample_level(std::span<const std::byte> bytes,std::uint32_t width,std::uint32_t height,
                  std::uint32_t mip,float u,float v) {
    std::size_t base=0U;
    for(std::uint32_t i=0;i<mip;++i) base+=static_cast<std::size_t>(mip_extent(width,i))*mip_extent(height,i);
    const auto w=mip_extent(width,mip),h=mip_extent(height,mip);
    const float fx=u*static_cast<float>(w)-.5F,fy=v*static_cast<float>(h)-.5F;
    const int x0=static_cast<int>(std::floor(fx)),y0=static_cast<int>(std::floor(fy));
    const float sx=fx-static_cast<float>(x0),sy=fy-static_cast<float>(y0);
    auto at=[&](int x,int y) {
        const auto wi=static_cast<int>(w),hi=static_cast<int>(h);
        const auto ix=static_cast<std::size_t>((x%wi+wi)%wi);
        const auto iy=static_cast<std::size_t>(std::clamp(y,0,hi-1));
        return rgba(bytes,base+iy*w+ix);
    };
    const auto a=at(x0,y0),b=at(x0+1,y0),c=at(x0,y0+1),d=at(x0+1,y0+1);
    RGBA result{};
    for(std::size_t i=0;i<4U;++i) result[i]=std::lerp(std::lerp(a[i],b[i],sx),std::lerp(c[i],d[i],sx),sy);
    return result;
}
RGBA sample_specular(const render::EnvironmentAsset& a,float roughness,float u,float v) {
    const float lod=roughness*static_cast<float>(a.specular_mip_levels-1U);
    const auto low=static_cast<std::uint32_t>(std::floor(lod));
    const auto high=std::min(low+1U,a.specular_mip_levels-1U);
    const auto l=sample_level(a.specular_rgba16f,a.specular_width,a.specular_height,low,u,v);
    const auto h=sample_level(a.specular_rgba16f,a.specular_width,a.specular_height,high,u,v);
    RGBA result{};
    for(std::size_t i=0;i<4U;++i) result[i]=std::lerp(l[i],h[i],lod-static_cast<float>(low));
    return result;
}

std::array<RGBA,14> expected_samples(const render::EnvironmentAsset& asset) {
    std::array<RGBA,14> result{};
    for(std::size_t p=0;p<positions.size();++p) for(std::size_t r=0;r<roughnesses.size();++r)
        result[p*6U+r]=sample_specular(asset,roughnesses[r],positions[p][0],positions[p][1]);
    result[12]=sample_level(asset.irradiance_rgba16f,asset.irradiance_width,asset.irradiance_height,0U,.5F,.5F);
    result[13]=sample_level(asset.brdf_lut_rgba16f,asset.brdf_lut_size,asset.brdf_lut_size,0U,.5F,.5F);
    return result;
}
void cpu_contract(const Cooked& neutral,const Cooked& bright) {
    require(neutral.asset.specular_mip_levels==levels && bright.asset.specular_mip_levels==levels,
        "complete six-level prefilter chain");
    for(std::size_t i=0;i<neutral.asset.specular_rgba16f.size()/8U;++i) {
        const auto c=rgba(neutral.asset.specular_rgba16f,i);
        for(std::size_t k=0;k<3U;++k) require(std::abs(c[k]-gray)<.001F,
            "constant scene-linear radiance survives every GGX roughness mip");
        require(c[3]==1.F,"valid alpha");
    }
    const auto n=expected_samples(neutral.asset),d=expected_samples(bright.asset);
    for(std::size_t k=0;k<3U;++k) require(std::abs(n[12][k]/std::numbers::pi_v<float>-gray)<.001F,
        "unit irradiance divided by PI returns the neutral radiance");
    require(d[0][0]>6.5F && d[0][1]>3.F && d[0][2]>1.5F,"mip-zero sharp colored source survives");
    require(d[5][0]<d[0][0]*.6F,"rough source lobe loses localized peak");
    require(d[11][0]>d[6][0]+.02F,"rough lobe spreads energy outside source");
    require(n[13][0]>0.F && n[13][0]<1.2F && n[13][1]>=0.F && n[13][1]<1.1F,"finite BRDF integration weights");
    std::cout << "Cooked HDR: gray=" << n[0][0] << " rough=" << n[5][0]
              << " peak=" << d[0][0] << " rough peak=" << d[5][0]
              << " shoulder sharp=" << d[6][0] << " shoulder rough=" << d[11][0]
              << " diffuse/pi=" << n[12][0]/std::numbers::pi_v<float> << '\n';
}

#ifndef VICE_ENVIRONMENT_CPU_ONLY
using namespace render;

ShaderBindingKey key(ShaderRegisterClass type,std::uint32_t binding=0U) { return {.register_class=type,.binding=binding}; }

// Native shader-source readback is intentionally neutral, works on Metal and
// Direct3D 12 even when the optional offline shader converter is absent.
template<std::size_t Count>
std::array<RGBA,Count> native_probe(Device& device,std::string_view msl,std::string_view hlsl,
    std::span<const ShaderResourceBindingDesc> resources,std::span<Texture* const> textures,Sampler* sampler) {
    const bool metal=device.backend()==Backend::metal;
    auto shader=device.create_shader_module(ShaderModuleDesc{
        .stage=ShaderStage::compute,.language=metal?ShaderSourceLanguage::metal:ShaderSourceLanguage::hlsl,
        .source=metal?msl:hlsl,.resources=resources,.entry_point="witness",
        .debug_name="Neutral environment and display witness"});
    require(shader!=nullptr,"native neutral compute compiles");
    auto pipeline=device.create_compute_pipeline(ComputePipelineDesc{
        .compute_shader=shader.get(),.thread_group_size={1,1,1},.debug_name="Native color witness"});
    constexpr auto bytes=Count*sizeof(RGBA);
    auto output=device.create_buffer({.size=bytes,.usage=BufferUsage::storage|BufferUsage::copy_source,
        .memory=MemoryLocation::gpu_only,.debug_name="Native color sample storage"});
    auto readback=device.create_buffer({.size=bytes,.usage=BufferUsage::copy_destination,
        .memory=MemoryLocation::gpu_to_cpu,.debug_name="Native color CPU readback"});
    require(pipeline && output && readback,"actual native witness resources");
    auto commands=device.create_command_list();
    require(commands && commands->set_compute_pipeline(*pipeline),"native witness command");
    for(std::uint32_t i=0;i<textures.size();++i)
        require(textures[i] && commands->set_compute_texture(key(ShaderRegisterClass::shader_resource,i),*textures[i]),"native texture binding");
    if(sampler)require(commands->set_compute_sampler(key(ShaderRegisterClass::sampler),*sampler),"native sampler binding");
    require(commands->set_compute_storage_buffer(key(ShaderRegisterClass::unordered_access),*output,
        {.offset=0U,.size=bytes,.structure_stride=sizeof(RGBA)}) &&
        commands->dispatch({.group_count_x=static_cast<std::uint32_t>(Count),.group_count_y=1U,.group_count_z=1U}) &&
        commands->copy_buffer(*output,0U,*readback,0U,bytes),"actual native compute and copy");
    const auto submission=device.submit(std::move(commands));
    require(submission!=invalid_submission && device.wait_for_submission(submission),"native GPU completion");
    std::array<RGBA,Count> result{};
    require(readback->read(0U,std::as_writable_bytes(std::span{result})),"CPU read actual native values");
    return result;
}

void native_environment(Device& device,const std::filesystem::path& root,const Cooked& neutral,const Cooked& bright) {
    std::string diagnostics;
    runtime::detail::RuntimeEnvironment environment;
    const bool loaded=environment.initialize(device,root,&diagnostics);
    require(loaded,diagnostics);
    constexpr std::array resources{
        ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::shader_resource,.binding=0},
        ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::shader_resource,.binding=1},
        ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::shader_resource,.binding=2},
        ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::sampler,.binding=0},
        ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::unordered_access,.binding=0}};
    constexpr std::string_view hlsl=R"(
Texture2D<float4> irr:register(t0); Texture2D<float4> spec:register(t1); Texture2D<float4> lut:register(t2);
SamplerState s:register(s0); RWStructuredBuffer<float4> result:register(u0);
[numthreads(1,1,1)]void witness(uint3 t:SV_DispatchThreadID){
 uint i=t.x;
 if(i==12){result[i]=irr.SampleLevel(s,float2(.5,.5),0);return;}
 if(i==13){result[i]=lut.SampleLevel(s,float2(.5,.5),0);return;}
 const float r[6]={0,.1,.2,.4,.6,1};
 float2 uv=float2(i<6?15.5/32.:23.5/32.,7.5/16.);
 result[i]=spec.SampleLevel(s,uv,r[i%6]*5.);
})";
    constexpr std::string_view msl=R"(
#include <metal_stdlib>
using namespace metal;
kernel void witness(texture2d<float> irr [[texture(0)]],texture2d<float> spec [[texture(1)]],
 texture2d<float> lut [[texture(2)]],sampler s [[sampler(0)]],device float4* result [[buffer(0)]],
 uint i [[thread_position_in_grid]]){
 if(i==12){result[i]=irr.sample(s,float2(.5f),level(0.f));return;}
 if(i==13){result[i]=lut.sample(s,float2(.5f),level(0.f));return;}
 const float r[6]={0,.1f,.2f,.4f,.6f,1};
 float2 uv=float2(i<6?15.5f/32.f:23.5f/32.f,7.5f/16.f);
 result[i]=spec.sample(s,uv,level(r[i%6]*5.f));
})";
    for(const auto* fixture:{&neutral,&bright}) {
        const auto binding=environment.binding(world::ResourceId{world::PersistentId{fixture->asset.stable_id}});
        require(binding.available && binding.specular && binding.irradiance && binding.brdf_lut &&
            binding.sampler && binding.specular->mip_levels()==levels && binding.max_specular_lod==5.F &&
            binding.specular->format()==TextureFormat::rgba16_float,"real runtime uploaded exact HDR texture chain");
        const std::array textures{binding.irradiance,binding.specular,binding.brdf_lut};
        const auto observed=native_probe<14>(device,msl,hlsl,resources,textures,binding.sampler);
        const auto expected=expected_samples(fixture->asset);
        for(std::size_t p=0;p<observed.size();++p) for(std::size_t c=0;c<4U;++c) {
            const auto value=observed[p][c],target=expected[p][c];
            require(std::isfinite(value)&&std::abs(value-target)<.008F+.006F*std::abs(target),
                "actual native roughness/irradiance/BRDF samples match independent cooked texel reconstruction");
        }
    }
}

std::array<float, 3> expected_display_rgb(const RGBA& linear) {
    const auto graded = vice::runtime::apply_runtime_color_grade(
        {linear[0], linear[1], linear[2]}, vice::runtime::default_runtime_color_grade()
    );
    const auto mapped = vice::runtime::apply_runtime_filmic_tonemap(graded);
    return {
        vice::runtime::runtime_linear_to_srgb_channel(mapped.x),
        vice::runtime::runtime_linear_to_srgb_channel(mapped.y),
        vice::runtime::runtime_linear_to_srgb_channel(mapped.z),
    };
}

void native_tone_map(Device& device,const std::filesystem::path& root) {
    runtime::RuntimeSceneRenderer renderer;
    std::string diagnostics;
    const bool initialized=renderer.initialize(device,TextureFormat::bgra8_unorm,root,&diagnostics);
    require(initialized,diagnostics);
    renderer.set_adaptive_exposure(false);
    require(renderer.set_exposure(1.F,&diagnostics) && renderer.set_bloom(1.F,.5F,0.F,&diagnostics) &&
        renderer.set_vignette(0.F,&diagnostics),"fixed neutral display controls");
    auto options=renderer.render_diagnostics();
    options.ray_reflections=false; options.ray_ambient_occlusion=false;
    options.screen_space_ambient_occlusion=false;
    options.build_ray_scene=false; options.temporal_antialiasing=false;
    renderer.set_render_diagnostics(options);
    auto gi=renderer.ray_diffuse_gi_settings();gi.enabled=false;
    require(renderer.set_ray_diffuse_gi_settings(gi,&diagnostics),"neutral fixture disables GI");
    auto output=device.create_texture({.width=32U,.height=32U,.format=TextureFormat::bgra8_unorm,
        .usage=TextureUsage::color_attachment|TextureUsage::sampled,.debug_name="SDR explicit OETF witness target"});
    require(output!=nullptr,"native UNORM display output");
    world::World neutral_world;
    const bool rendered=renderer.render_offscreen(neutral_world,*output,{0.F,0.F,0.F,1.F},&diagnostics);
    require(rendered,diagnostics);
    auto* raw=renderer.raw_scene_color();
    require(raw && raw->format()==TextureFormat::rgba16_float,"actual scene-linear HDR");
    constexpr std::array resources{
        ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::shader_resource,.binding=0},
        ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::shader_resource,.binding=1},
        ShaderResourceBindingDesc{.register_class=ShaderRegisterClass::unordered_access,.binding=0}};
    constexpr std::string_view hlsl=R"(
Texture2D<float4> hdr:register(t0); Texture2D<float4> output:register(t1); RWStructuredBuffer<float4> result:register(u0);
[numthreads(1,1,1)]void witness(uint3 id:SV_DispatchThreadID){
 result[id.x]=id.x==0?hdr.Load(int3(16,16,0)):output.Load(int3(16,16,0));
})";
    constexpr std::string_view msl=R"(
#include <metal_stdlib>
using namespace metal;
kernel void witness(texture2d<float,access::read> hdr [[texture(0)]],
 texture2d<float,access::read> output [[texture(1)]],device float4* result [[buffer(0)]],
 uint i [[thread_position_in_grid]]){result[i]=i==0?hdr.read(uint2(16)):output.read(uint2(16));}
)";
    const std::array textures{raw,output.get()};
    const auto observed=native_probe<2>(device,msl,hlsl,resources,textures,nullptr);
    // Global sky is owned by the engine's physical sky simulation; an authored
    // panorama does not override the HDR sky output.
    const auto expected_sdr = expected_display_rgb(observed[0]);
    for(std::size_t i=0;i<3U;++i) {
        require(std::isfinite(observed[0][i]) && observed[0][i]>=0.F,
            "engine-owned physical sky produces finite non-negative HDR radiance");
        require(std::abs(observed[1][i]-expected_sdr[i])<1.6F/255.F,
            "actual terminal ACES-fit plus exactly one sRGB OETF into UNORM");
    }
    require(std::abs(observed[1][3]-1.F)<.001F,"opaque SDR target");
    std::cout << "Native engine sky HDR (" << observed[0][0] << "," << observed[0][1] << "," << observed[0][2]
              << ") -> SDR (" << observed[1][0] << "," << observed[1][1] << "," << observed[1][2] << ")\n";
}
#endif
} // namespace

int main() {
    const auto neutral=make_environment(false),bright=make_environment(true);
    cpu_contract(neutral,bright);
#ifndef VICE_ENVIRONMENT_CPU_ONLY
    auto device=vice::render::Device::create();
    require(device!=nullptr,"native render device");
    std::error_code error;
    const auto suffix=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto root=std::filesystem::temp_directory_path(error)/("vice-neutral-env-color-"+suffix);
    require(!error && std::filesystem::create_directory(root,error) && !error,"isolated cooked fixture directory");
    std::string diagnostics;
    require(vice::tools::environment_cooker::write_asset(root/"01-gray.venvc",neutral.bytes,&diagnostics) &&
        vice::tools::environment_cooker::write_asset(root/"02-colored.venvc",bright.bytes,&diagnostics),"write owned cooked fixtures");
    native_environment(*device,root,neutral,bright);
    native_tone_map(*device,root);
    require(device->wait_idle(),"complete native validation");
    std::filesystem::remove_all(root,error);
    require(!error,"cleanup owned fixture directory");
    std::cout << "Actual native HDR prefilter interpolation and output transfer validated on "
              << vice::render::backend_name(device->backend()) << '\n';
#endif
    return 0;
}
