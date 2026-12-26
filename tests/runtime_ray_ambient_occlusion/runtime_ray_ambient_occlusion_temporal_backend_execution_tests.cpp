#include <vice/render/shader_asset.hpp>
#include <vice/runtime/ray_ambient_occlusion_temporal.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "CHECK failed at line " << __LINE__ << ": " #condition << '\n'; \
        return __LINE__; \
    } \
} while (false)

int main() {
    using namespace vice::render;
    using namespace vice::runtime;
    constexpr std::uint32_t extent = 3U;
    constexpr float near_plane = 0.1F;
    constexpr float far_plane = 250.0F;
    const auto z_at = [](float distance, float n) {
        return (far_plane - n * far_plane / distance) / (far_plane - n);
    };
    auto device = Device::create();
    CHECK(device != nullptr);
    auto readback_shader = load_cooked_shader(*device, VICE_AO_TEMPORAL_READBACK_MANIFEST);
    CHECK(readback_shader && readback_shader.compute_thread_group_size.has_value());
    auto readback_pipeline = device->create_compute_pipeline(ComputePipelineDesc{
        .compute_shader = readback_shader.module.get(),
        .thread_group_size = *readback_shader.compute_thread_group_size,
        .debug_name = "RTAO metric temporal validation readback",
    });
    CHECK(readback_pipeline != nullptr);
    auto current = device->create_texture(TextureDesc{
        .width=extent,.height=extent,.format=TextureFormat::r32_float,
        .usage=TextureUsage::sampled|TextureUsage::copy_destination,
        .debug_name="RTAO current visibility fixture",
    });
    auto motion = device->create_texture(TextureDesc{
        .width=extent,.height=extent,.format=TextureFormat::rgba16_float,
        .usage=TextureUsage::sampled|TextureUsage::copy_destination,
        .debug_name="RTAO motion previous-view metric depth fixture",
    });
    auto make_depth = [&] {
        return device->create_texture(TextureDesc{
            .width=extent,.height=extent,.format=TextureFormat::depth32_float,
            .usage=TextureUsage::depth_attachment|TextureUsage::sampled,
            .debug_name="RTAO metric projection depth fixture",
        });
    };
    auto depth = make_depth();
    auto previous = make_depth();
    auto probe = device->create_buffer(BufferDesc{
        .size=sizeof(float),.usage=BufferUsage::storage|BufferUsage::copy_source,
        .memory=MemoryLocation::gpu_only,.debug_name="RTAO center visibility probe",
    });
    auto result = device->create_buffer(BufferDesc{
        .size=sizeof(float),.usage=BufferUsage::copy_destination,
        .memory=MemoryLocation::gpu_to_cpu,.debug_name="RTAO center visibility readback",
    });
    CHECK(current && motion && depth && previous && probe && result);
    const auto clear_depth = [&](Texture& texture, float value) -> int {
        auto commands=device->create_command_list();CHECK(commands);
        CHECK(commands->begin_depth_render_pass(texture,value,true));
        CHECK(commands->end_render_pass());
        const auto submission=device->submit(std::move(commands));
        CHECK(submission!=invalid_submission && device->wait_for_submission(submission));
        return 0;
    };
    constexpr std::array<float,9> dark{.2F,.2F,.2F,.2F,.2F,.2F,.2F,.2F,.2F};
    constexpr std::array<float,9> fresh{.1F,.9F,.1F,.9F,.8F,.9F,.1F,.9F,.1F};
    const auto write_motion=[&](bool is_valid) -> bool {
        // IEEE binary16: motion.xy=0; prior clip W/axial view distance=8m;
        // A is the actual motion-vector producer's geometry validity mask.
        std::array<std::uint16_t,36> texels{};
        for(std::size_t i=0;i<9U;++i){texels[i*4U+2U]=0x4800U;texels[i*4U+3U]=is_valid?0x3c00U:0U;}
        return motion->write_2d(std::as_bytes(std::span{texels}),extent*4U*sizeof(std::uint16_t));
    };
    const auto binding=[](ShaderRegisterClass kind){return ShaderBindingKey{.register_class=kind,.binding=0U,.space=0U,.array_element=0U};};
    RuntimeRayAmbientOcclusionTemporalPass pass;
    std::string diagnostics;
    const auto run=[&](float prior_distance, bool valid_motion, std::uint64_t frame, float new_near, bool background, float expected) -> int {
        CHECK(pass.initialize(*device,VICE_AO_TEMPORAL_MANIFEST,&diagnostics));
        CHECK(pass.available() && pass.resize(extent,extent,&diagnostics));
        CHECK(clear_depth(*depth,z_at(prior_distance,near_plane))==0);
        CHECK(clear_depth(*previous,z_at(prior_distance,near_plane))==0);
        CHECK(current->write_2d(std::as_bytes(std::span{dark}),extent*sizeof(float)));
        CHECK(write_motion(true));
        const auto seed=make_runtime_ray_ambient_occlusion_temporal_constants(extent,extent,false,0.88F,0.015F,32.0F,near_plane,far_plane);
        CHECK(seed);
        auto commands=device->create_command_list();CHECK(commands);
        CHECK(pass.dispatch(*commands,*current,*motion,*depth,*previous,*seed,0U,&diagnostics));
        auto submission=device->submit(std::move(commands));
        CHECK(submission!=invalid_submission && device->wait_for_submission(submission));
        CHECK(clear_depth(*depth,background?1.0F:z_at(5.0F,new_near))==0);
        CHECK(current->write_2d(std::as_bytes(std::span{fresh}),extent*sizeof(float)));
        CHECK(write_motion(valid_motion));
        const auto inspect=make_runtime_ray_ambient_occlusion_temporal_constants(extent,extent,true,0.88F,0.015F,32.0F,new_near,far_plane);
        CHECK(inspect);
        commands=device->create_command_list();CHECK(commands);
        CHECK(pass.dispatch(*commands,*current,*motion,*depth,*previous,*inspect,frame,&diagnostics));
        CHECK(pass.visibility()!=nullptr);
        CHECK(commands->set_compute_pipeline(*readback_pipeline));
        CHECK(commands->set_compute_texture(binding(ShaderRegisterClass::shader_resource),*pass.visibility()));
        CHECK(commands->set_compute_storage_buffer(binding(ShaderRegisterClass::unordered_access),*probe,BufferViewDesc{.offset=0U,.size=sizeof(float),.structure_stride=sizeof(float)}));
        CHECK(commands->dispatch({.group_count_x=1U,.group_count_y=1U,.group_count_z=1U}));
        CHECK(commands->copy_buffer(*probe,0U,*result,0U,sizeof(float)));
        submission=device->submit(std::move(commands));
        CHECK(submission!=invalid_submission && device->wait_for_submission(submission));
        float observed=0.0F;
        CHECK(result->read(0U,std::as_writable_bytes(std::span{&observed,1U})));
        CHECK(std::isfinite(observed) && std::abs(observed-expected)<0.035F);
        std::cout << "prior=" << prior_distance << "m, motion=" << valid_motion << ", frame=" << frame
                  << ", lens=" << new_near << ", background=" << background << ", observed=" << observed
                  << ", expected=" << expected << '\n';
        return 0;
    };
    // Same moving-camera surface (5m now, 8m then) must retain its real
    // history. Unrelated geometry 30m away passed the former device-Z gate.
    CHECK(run(8.0F,true,1U,near_plane,false,.272F)==0);
    CHECK(run(30.0F,true,1U,near_plane,false,.8F)==0);
    CHECK(run(8.0F,false,1U,near_plane,false,.8F)==0);
    CHECK(run(8.0F,true,2U,near_plane,false,.8F)==0);
    CHECK(run(8.0F,true,1U,.2F,false,.8F)==0);
    CHECK(run(8.0F,true,1U,near_plane,true,1.0F)==0);
    CHECK(device->wait_idle());
    std::cout << "Six actual cooked RTAO temporal GPU witnesses on " << backend_name(device->backend()) << '\n';
    return 0;
}
#undef CHECK
