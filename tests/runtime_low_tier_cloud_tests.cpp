// Low tier owns no volumetric cloud pipelines. Rendering a Low frame must
// succeed anyway, including after a raymarch tier allocated those pipelines
// and Low released them again.
#include <vice/runtime/render_quality.hpp>
#include <vice/runtime/scene.hpp>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>

namespace {

void require(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "runtime low tier cloud test failed: " << message << '\n';
    std::exit(1);
}

} // namespace

int main() {
    using namespace vice;

    std::error_code error;
    const auto root = std::filesystem::temp_directory_path(error) / "vice_runtime_low_tier_cloud_test";
    require(!error, "temporary directory path");
    std::filesystem::remove_all(root, error);
    error.clear();
    std::filesystem::create_directories(root, error);
    require(!error, "empty runtime content root creates");

    auto device = render::Device::create();
    require(device != nullptr, "native render device creates");

    runtime::RuntimeSceneRenderer renderer;
    std::string diagnostics;
    require(
        renderer.initialize(*device, render::TextureFormat::bgra8_unorm, root, &diagnostics),
        diagnostics
    );
    require(
        renderer.resize(
            platform::WindowMetrics{
                .width = 320U,
                .height = 180U,
                .drawable_width = 320U,
                .drawable_height = 180U,
                .scale_factor = 1.0F,
            },
            &diagnostics
        ),
        diagnostics
    );
    auto output = device->create_texture(render::TextureDesc{
        .width = 320U,
        .height = 180U,
        .format = render::TextureFormat::bgra8_unorm,
        .usage = render::TextureUsage::color_attachment | render::TextureUsage::copy_source,
        .debug_name = "Low tier cloud fixture",
    });
    require(output != nullptr, "native presentation target allocates");
    world::World empty_world;

    const auto render_frames = [&](const runtime::RenderQualityTier tier, const std::string_view label) {
        require(runtime::apply_render_quality_tier(renderer, tier, &diagnostics), diagnostics);
        for (int frame = 0; frame < 3; ++frame) {
            diagnostics.clear();
            const bool rendered = renderer.render_offscreen(
                empty_world, *output, runtime::RenderResolution::native,
                {0.12F, 0.16F, 0.2F, 1.0F}, &diagnostics
            );
            if (!rendered) {
                std::cerr << label << " frame " << frame << ": " << diagnostics << '\n';
            }
            require(rendered, label);
        }
    };

    // Low from startup: the cloud pipelines were never created.
    render_frames(runtime::RenderQualityTier::low, "Low tier renders without cloud pipelines");
    // A raymarch tier creates the pipelines.
    render_frames(runtime::RenderQualityTier::medium, "Medium tier renders volumetric clouds");
    // Returning to Low releases them; Low frames must keep rendering.
    render_frames(runtime::RenderQualityTier::low, "Low tier renders after releasing cloud pipelines");
    render_frames(runtime::RenderQualityTier::medium, "Medium tier recreates cloud pipelines after Low");

    std::filesystem::remove_all(root, error);
    require(!error, "temporary cleanup");
    return 0;
}
