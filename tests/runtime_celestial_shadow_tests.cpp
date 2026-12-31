// Engine celestial sun/moon directional shadows.
// A world with no authored directional light and no environment must still
// render directional shadow cascades from the engine sun at noon and from the
// engine moon on a full-moon night.
#include <vice/render/rhi.hpp>
#include <vice/runtime/environment_debug.hpp>
#include <vice/runtime/render_quality.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/world/world.hpp>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>

namespace {

void require(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "celestial shadow test failed: " << message << '\n';
    std::exit(1);
}

} // namespace

int main() {
    using namespace vice;
    if (!runtime::runtime_environment_debug_compiled) {
        std::cout << "environment debug not compiled; celestial shadow test skipped\n";
        return 0;
    }
    std::error_code error;
    const auto root = std::filesystem::temp_directory_path(error) / "vice_celestial_shadows";
    std::filesystem::remove_all(root, error);
    std::filesystem::create_directories(root, error);
    require(!error, "empty content root creates");

    auto device = render::Device::create();
    require(device != nullptr, "native render device creates");

    world::World world;
    world::RegionDesc region;
    region.id = world::RegionId{1U};
    region.simulation_island = world::SimulationIslandId{1U};
    region.fidelity = world::RegionFidelity::full;
    region.bounds = world::RegionBounds{.min = {-100.0F, -100.0F, -100.0F}, .max = {100.0F, 100.0F, 100.0F}};
    require(world.register_region(region), "region registers");
    const auto camera_id = world::PersistentId::parse("924f9321-3503-4e00-ae6a-0000000000b1");
    require(camera_id.has_value(), "camera ID parses");
    const auto camera_entity = world.create_entity(*camera_id);
    require(camera_entity.has_value(), "camera entity creates");
    require(world.set_spatial_state(*camera_entity,
        world::SpatialState{.global_position = {0.0, 2.0, 0.0}, .region = region.id}), "camera spatial state");
    require(world.set_camera(*camera_entity, world::Camera{
        .projection = world::CameraProjection::perspective,
        .vertical_fov_radians = 1.0471975512F,
        .near_plane = 0.1F,
        .far_plane = 500.0F,
        .primary = true,
    }), "camera primary");

    constexpr std::uint32_t width = 320U;
    constexpr std::uint32_t height = 180U;
    auto output = device->create_texture(render::TextureDesc{
        .width = width,
        .height = height,
        .format = render::TextureFormat::bgra8_unorm,
        .usage = render::TextureUsage::color_attachment | render::TextureUsage::sampled | render::TextureUsage::copy_source,
        .debug_name = "Celestial shadow target",
    });
    require(output != nullptr, "output target allocates");

    const auto run = [&](const char* label, const bool noon, const float moon_phase) {
        runtime::RuntimeSceneRenderer renderer;
        std::string diagnostics;
        require(renderer.initialize(*device, render::TextureFormat::bgra8_unorm, root, &diagnostics), diagnostics);
        require(renderer.resize(platform::WindowMetrics{
            .width = width, .height = height, .drawable_width = width, .drawable_height = height, .scale_factor = 1.0F,
        }, &diagnostics), diagnostics);
        require(runtime::apply_render_quality_tier(renderer, runtime::RenderQualityTier::medium, &diagnostics), diagnostics);
        runtime::RuntimeEnvironmentDebugController debug;
        if (noon) {
            require(debug.set_utc_datetime(runtime::UtcDateTime{.year = 2027, .month = 1, .day = 1, .hour = 17, .minute = 0, .second = 0.0}),
                "noon EST");
            require(debug.set_sun_override(60.0F, 180.0F), "noon sun");
        } else {
            require(debug.set_utc_datetime(runtime::UtcDateTime{.year = 2027, .month = 1, .day = 1, .hour = 5, .minute = 0, .second = 0.0}),
                "midnight EST");
            require(debug.set_moon_direction_override(45.0F, 180.0F), "moon up");
            require(debug.set_moon_phase_override(moon_phase), "moon phase");
        }
        renderer.set_environment_debug(&debug);
        for (int frame = 0; frame < 3; ++frame) {
            require(renderer.render_offscreen(world, *output, runtime::RenderResolution::native,
                {0.0F, 0.0F, 0.0F, 1.0F}, &diagnostics), diagnostics);
        }
        const auto profile = renderer.frame_profile();
        const std::size_t cascades = profile.directional_shadow_cascades_rendered +
            profile.directional_shadow_cascades_reused;
        std::cerr << label << " cascades_rendered=" << profile.directional_shadow_cascades_rendered
            << " cascades_reused=" << profile.directional_shadow_cascades_reused
            << " moon_active=" << renderer.last_moonlight_frame().active << '\n';
        renderer.set_environment_debug(nullptr);
        return cascades;
    };

    const auto noon = run("zero_environment noon", true, 0.5F);
    const auto full_moon = run("zero_environment full_moon night", false, 0.5F);
    require(noon > 0U, "engine celestial sun renders directional shadow cascades at noon");
    require(full_moon > 0U, "engine celestial moon renders directional shadow cascades on a full-moon night");

    std::filesystem::remove_all(root, error);
    std::cerr << "Celestial shadow test finished\n";
    return 0;
}
