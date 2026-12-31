// Screen-space diffuse GI must encode and execute its trace and upsample
// dispatches on the native device. Metal rejects a dispatch when the pipeline
// layout declares a resource the dispatch never binds, which disabled SSGI for
// the whole session (#617). CPU-only SSGI tests could not catch that.
#include <vice/render/constant_ring.hpp>
#include <vice/render/rhi.hpp>
#include <vice/runtime/ray_reflections.hpp>
#include <vice/runtime/screen_space_diffuse_gi.hpp>
#include <vice/runtime/visual_quality.hpp>

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace {

void require(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "screen-space diffuse GI dispatch test failed: " << message << '\n';
    std::exit(1);
}

} // namespace

int main() {
    using namespace vice;

    auto device = render::Device::create();
    require(device != nullptr, "native render device creates");

    constexpr std::uint32_t width = 64U;
    constexpr std::uint32_t height = 64U;

    auto depth = device->create_texture(render::TextureDesc{
        .width = width,
        .height = height,
        .format = render::TextureFormat::depth32_float,
        .usage = render::TextureUsage::depth_attachment | render::TextureUsage::sampled,
        .debug_name = "SSGI dispatch test camera depth",
    });
    auto color = device->create_texture(render::TextureDesc{
        .width = width,
        .height = height,
        .format = render::TextureFormat::rgba16_float,
        .usage = render::TextureUsage::color_attachment | render::TextureUsage::sampled,
        .debug_name = "SSGI dispatch test previous scene color",
    });
    auto irradiance = device->create_texture(render::TextureDesc{
        .width = 4U,
        .height = 4U,
        .format = render::TextureFormat::rgba16_float,
        .usage = render::TextureUsage::sampled,
        .debug_name = "SSGI dispatch test environment irradiance",
    });
    auto sampler = device->create_sampler(render::SamplerDesc{
        .debug_name = "SSGI dispatch test environment sampler",
    });
    require(depth != nullptr && color != nullptr && irradiance != nullptr && sampler != nullptr,
        "SSGI dispatch test inputs allocate");

    runtime::RuntimeScreenSpaceDiffuseGiPass pass;
    std::string diagnostics;
    require(pass.initialize(*device, &diagnostics), diagnostics);

    runtime::RuntimeRayReflectionsCamera camera;
    camera.position = {};
    camera.forward = {0.0F, 0.0F, -1.0F};
    camera.up = {0.0F, 1.0F, 0.0F};

    const auto run = [&](const runtime::RenderQualityTier tier, const std::string_view label) {
        const auto quality = runtime::runtime_visual_quality_settings(tier);
        require(quality.screen_space_diffuse_gi_rays > 0U, "tier traces screen-space diffuse GI");
        require(
            pass.resize(width, height, quality.screen_space_diffuse_gi_half_resolution, &diagnostics),
            diagnostics
        );
        pass.reset_history();
        for (std::uint64_t frame = 0U; frame < 3U; ++frame) {
            const auto constants = runtime::make_runtime_screen_space_diffuse_gi_constants(
                camera, width, height, quality, frame, frame > 0U, false, 1.0F, 0.0F
            );
            require(constants.has_value(), "SSGI frame constants build");
            // The scene renderer selects the upload slot for the frame before
            // encoding it; SSGI skips the frame when the two disagree.
            render::set_frame_upload_slot(render::frame_upload_slot_for_index(frame));
            require(
                runtime::runtime_screen_space_diffuse_gi_ring_slot_matches(
                    frame, render::frame_upload_slot()
                ),
                "test frame index matches the active upload slot"
            );
            auto commands = device->create_command_list();
            require(commands != nullptr, "command list creates");
            diagnostics.clear();
            const bool encoded = pass.dispatch(
                *commands, *depth, *color, nullptr, nullptr, nullptr,
                *constants, frame, irradiance.get(), sampler.get(), &diagnostics
            );
            if (!encoded) std::cerr << label << ": " << diagnostics << '\n';
            require(encoded, label);
            require(pass.radiance() != nullptr, "SSGI dispatch publishes its radiance output");
            const auto submission = device->submit(std::move(commands));
            require(submission != render::invalid_submission, "SSGI command list submits");
            require(device->wait_for_submission(submission), "SSGI command list completes");
        }
        require(pass.history_valid(), "SSGI history advances across dispatched frames");
    };

    // Medium traces at half resolution; high and ultra trace at full resolution.
    run(runtime::RenderQualityTier::medium, "Medium SSGI trace and upsample dispatch on the native device");
    run(runtime::RenderQualityTier::high, "High SSGI trace and upsample dispatch on the native device");
    run(runtime::RenderQualityTier::ultra, "Ultra SSGI trace and upsample dispatch on the native device");

    require(device->wait_idle(), "device idle after SSGI dispatches");
    return 0;
}
