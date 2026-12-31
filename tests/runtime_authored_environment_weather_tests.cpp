// Authored environments and volumetric clouds. Clouds follow the effective
// weather only: an authored panorama never drops clouds by itself.
//   1. an authored environment with a cloudy weather preset renders clouds,
//   2. an authored panorama with `weather clear` skips them,
//   3. an authored panorama with no weather keeps the engine default clouds.
#include <vice/render/environment_asset.hpp>
#include <vice/runtime/environment_debug.hpp>
#include <vice/runtime/render_quality.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/runtime/weather.hpp>
#include <vice/tools/environment_cooker.hpp>

#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace {

void require(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "authored environment weather test failed: " << message << '\n';
    std::exit(1);
}

std::string manifest(const std::string_view id_suffix, const std::string_view weather_line) {
    return std::string{"vice-environment 1\nid 924f9321-3503-4e00-ae6a-0000000000"} +
        std::string{id_suffix} +
        "\nimage \"sky.ppm\"\ncolor_space srgb\nscope global\nbackground_intensity 1\n"
        "intensity 1\nrotation_degrees 0\nirradiance_size 8 4\nspecular_size 32 16\n"
        "specular_mips 6\nbrdf_lut_size 8\nsamples 32\n" + std::string{weather_line};
}

const std::string ppm =
    "P3\n4 2\n255\n"
    "255 80 40  255 180 90  80 140 255  30 50 120\n"
    "20 30 60   60 100 160  180 120 80  255 220 180\n";

void cook_into(const std::filesystem::path& root, const std::string& source_text,
               const std::optional<std::uint8_t> expected_preset) {
    using namespace vice;
    const auto parsed = tools::environment_cooker::parse_source_manifest(source_text);
    require(parsed.source.has_value(), parsed.diagnostics);
    require(parsed.source->weather_preset == expected_preset, "parsed weather preset");
    const auto cooked = tools::environment_cooker::cook(
        *parsed.source, std::as_bytes(std::span<const char>{ppm.data(), ppm.size()})
    );
    require(cooked.success, cooked.diagnostics);
    const auto decoded = render::decode_environment_asset(cooked.bytes);
    require(decoded.asset.has_value(), decoded.diagnostics);
    require(decoded.asset->weather_preset == expected_preset, "cooked weather preset round trip");
    if (expected_preset) {
        require(decoded.asset->version == render::environment_asset_format_version_v5, "weather uses v5");
    }
    std::string diagnostics;
    require(tools::environment_cooker::write_asset(root / "sky.venvc", cooked.bytes, &diagnostics), diagnostics);
}

bool render_clouds(const std::filesystem::path& root, const std::string_view label,
                   const bool set_runtime_weather_after = false) {
    using namespace vice;
    auto device = render::Device::create();
    require(device != nullptr, "native render device creates");
    runtime::RuntimeSceneRenderer renderer;
    std::string diagnostics;
    require(renderer.initialize(*device, render::TextureFormat::bgra8_unorm, root, &diagnostics), diagnostics);
    require(
        renderer.resize(
            platform::WindowMetrics{
                .width = 320U, .height = 180U, .drawable_width = 320U,
                .drawable_height = 180U, .scale_factor = 1.0F,
            },
            &diagnostics
        ),
        diagnostics
    );
    require(runtime::apply_render_quality_tier(renderer, runtime::RenderQualityTier::medium, &diagnostics), diagnostics);
    auto output = device->create_texture(render::TextureDesc{
        .width = 320U,
        .height = 180U,
        .format = render::TextureFormat::bgra8_unorm,
        .usage = render::TextureUsage::color_attachment | render::TextureUsage::copy_source,
        .debug_name = "Authored environment weather fixture",
    });
    require(output != nullptr, "presentation target allocates");
    world::World empty_world;
    for (int frame = 0; frame < 3; ++frame) {
        diagnostics.clear();
        const bool rendered = renderer.render_offscreen(
            empty_world, *output, runtime::RenderResolution::native,
            {0.12F, 0.16F, 0.2F, 1.0F}, &diagnostics
        );
        if (!rendered) std::cerr << label << " frame " << frame << ": " << diagnostics << '\n';
        require(rendered, label);
    }
    const bool clouds = renderer.effective_volumetric_clouds_enabled();
    if (!set_runtime_weather_after) return clouds;

    // A runtime weather call overrides the environment's authored preset.
    require(
        renderer.set_weather_state(runtime::runtime_weather_preset(runtime::RuntimeWeatherPreset::overcast), &diagnostics),
        diagnostics
    );
    require(
        renderer.render_offscreen(
            empty_world, *output, runtime::RenderResolution::native,
            {0.12F, 0.16F, 0.2F, 1.0F}, &diagnostics
        ),
        diagnostics
    );
    require(renderer.effective_volumetric_clouds_enabled(), "runtime overcast overrides environment clear weather");
    return clouds;
}


bool debug_overcast_renders_clouds(const std::filesystem::path& root) {
    using namespace vice;
    auto device = render::Device::create();
    require(device != nullptr, "native render device creates");
    runtime::RuntimeSceneRenderer renderer;
    std::string diagnostics;
    require(renderer.initialize(*device, render::TextureFormat::bgra8_unorm, root, &diagnostics), diagnostics);
    require(
        renderer.resize(
            platform::WindowMetrics{
                .width = 320U, .height = 180U, .drawable_width = 320U,
                .drawable_height = 180U, .scale_factor = 1.0F,
            },
            &diagnostics
        ),
        diagnostics
    );
    require(runtime::apply_render_quality_tier(renderer, runtime::RenderQualityTier::medium, &diagnostics), diagnostics);
    auto output = device->create_texture(render::TextureDesc{
        .width = 320U,
        .height = 180U,
        .format = render::TextureFormat::bgra8_unorm,
        .usage = render::TextureUsage::color_attachment | render::TextureUsage::copy_source,
        .debug_name = "Debug weather precedence fixture",
    });
    require(output != nullptr, "presentation target allocates");
    world::World empty_world;
    const auto frame = [&]() {
        diagnostics.clear();
        require(
            renderer.render_offscreen(
                empty_world, *output, runtime::RenderResolution::native,
                {0.12F, 0.16F, 0.2F, 1.0F}, &diagnostics
            ),
            diagnostics
        );
        return renderer.effective_volumetric_clouds_enabled();
    };
    require(!frame(), "environment clear preset skips clouds before the debug override");

    runtime::RuntimeEnvironmentDebugController debug;
    require(debug.set_weather_preset(runtime::RuntimeWeatherPreset::overcast), "debug overcast preset");
    renderer.set_environment_debug(&debug);
    const bool with_debug = frame();
    renderer.set_environment_debug(nullptr);
    require(!frame(), "environment clear preset applies again after the debug override is removed");
    if (!runtime::runtime_environment_debug_compiled) return true;
    return with_debug;
}

} // namespace

int main() {
    using namespace vice;
    std::error_code error;
    const auto base = std::filesystem::temp_directory_path(error) / "vice_authored_environment_weather_test";
    require(!error, "temporary directory path");
    std::filesystem::remove_all(base, error);
    for (const char* name : {"cloudy", "clear", "none"}) {
        error.clear();
        std::filesystem::create_directories(base / name, error);
        require(!error, "fixture directory creates");
    }

    cook_into(base / "cloudy", manifest("01", "weather overcast\n"), std::uint8_t{2U});
    cook_into(base / "clear", manifest("02", "weather clear\n"), std::uint8_t{0U});
    cook_into(base / "none", manifest("03", ""), std::nullopt);

    // Cooker rejects unknown or misplaced weather.
    require(!tools::environment_cooker::parse_source_manifest(manifest("04", "weather foggy\n")).source, "unknown preset rejected");
    require(!tools::environment_cooker::parse_source_manifest(manifest("04", "weather clear\nweather storm\n")).source, "duplicate weather rejected");

    require(render_clouds(base / "cloudy", "authored environment with overcast weather"),
        "an authored environment with clouds renders clouds");
    require(!render_clouds(base / "clear", "authored panorama with clear weather", true),
        "an authored panorama with clear weather skips clouds");
    require(debug_overcast_renders_clouds(base / "clear"),
        "debug weather override takes precedence over the environment clear preset");
    require(render_clouds(base / "none", "authored panorama with no weather"),
        "an authored panorama with no weather keeps the default clouds");

    std::filesystem::remove_all(base, error);
    require(!error, "temporary cleanup");
    std::cout << "Authored environment weather cloud rules validated\n";
    return 0;
}
