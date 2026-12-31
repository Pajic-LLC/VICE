// Authored environments and volumetric clouds. Clouds follow the effective
// weather only: an authored panorama never drops clouds by itself.
//   1. an authored environment with a cloudy weather preset renders clouds,
//   2. an authored panorama with `weather clear` skips them,
//   3. an authored panorama with no weather keeps the engine default clouds.
#include <vice/render/environment_asset.hpp>
#include <vice/render/rhi.hpp>
#include <vice/runtime/environment_debug.hpp>
#include <vice/runtime/render_quality.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/runtime/weather.hpp>
#include <vice/tools/environment_cooker.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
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

using SampleRgba = std::array<float, 4U>;

std::array<SampleRgba, 8U> read_upper_sky_samples(
    vice::render::Device& device,
    vice::render::Texture& hdr_texture
) {
    using namespace vice::render;
    const bool metal = device.backend() == Backend::metal;
    constexpr std::array resources{
        ShaderResourceBindingDesc{.register_class = ShaderRegisterClass::shader_resource, .binding = 0U},
        ShaderResourceBindingDesc{.register_class = ShaderRegisterClass::unordered_access, .binding = 0U},
    };
    constexpr std::string_view hlsl = R"(
Texture2D<float4> hdr : register(t0);
RWStructuredBuffer<float4> result : register(u0);
[numthreads(1,1,1)] void sample_sky(uint3 id : SV_DispatchThreadID) {
    const uint x = 64u + (id.x % 4u) * 64u;
    const uint y = id.x < 4u ? 20u : 48u;
    result[id.x] = hdr.Load(int3(x, y, 0));
}
)";
    constexpr std::string_view msl = R"(
#include <metal_stdlib>
using namespace metal;
kernel void sample_sky(
    texture2d<float, access::read> hdr [[texture(0)]],
    device float4* result [[buffer(0)]],
    uint i [[thread_position_in_grid]]
) {
    const uint x = 64u + (i % 4u) * 64u;
    const uint y = i < 4u ? 20u : 48u;
    result[i] = hdr.read(uint2(x, y));
}
)";
    auto shader = device.create_shader_module(ShaderModuleDesc{
        .stage = ShaderStage::compute,
        .language = metal ? ShaderSourceLanguage::metal : ShaderSourceLanguage::hlsl,
        .source = metal ? msl : hlsl,
        .resources = resources,
        .entry_point = "sample_sky",
        .debug_name = "Authored sky moonlight witness shader",
    });
    require(shader != nullptr, "sky witness compute shader compiles");
    auto pipeline = device.create_compute_pipeline(ComputePipelineDesc{
        .compute_shader = shader.get(),
        .thread_group_size = {1U, 1U, 1U},
        .debug_name = "Authored sky moonlight witness pipeline",
    });
    constexpr std::size_t bytes = 8U * sizeof(SampleRgba);
    auto storage = device.create_buffer({
        .size = bytes,
        .usage = BufferUsage::storage | BufferUsage::copy_source,
        .memory = MemoryLocation::gpu_only,
        .debug_name = "Sky witness storage",
    });
    auto readback = device.create_buffer({
        .size = bytes,
        .usage = BufferUsage::copy_destination,
        .memory = MemoryLocation::gpu_to_cpu,
        .debug_name = "Sky witness readback",
    });
    require(pipeline && storage && readback, "sky witness GPU resources allocate");
    auto commands = device.create_command_list();
    require(commands != nullptr && commands->set_compute_pipeline(*pipeline), "sky witness command list");
    require(commands->set_compute_texture({.register_class = ShaderRegisterClass::shader_resource, .binding = 0U}, hdr_texture),
        "sky witness texture bind");
    require(commands->set_compute_storage_buffer(
        {.register_class = ShaderRegisterClass::unordered_access, .binding = 0U},
        *storage,
        {.offset = 0U, .size = bytes, .structure_stride = sizeof(SampleRgba)}
    ), "sky witness buffer bind");
    require(commands->dispatch({.group_count_x = 8U, .group_count_y = 1U, .group_count_z = 1U}), "sky witness dispatch");
    require(commands->copy_buffer(*storage, 0U, *readback, 0U, bytes), "sky witness copy");
    const auto submission = device.submit(std::move(commands));
    require(submission != invalid_submission && device.wait_for_submission(submission), "sky witness GPU completion");
    std::array<SampleRgba, 8U> out{};
    require(readback->read(0U, std::as_writable_bytes(std::span{out})), "sky witness CPU readback");
    return out;
}

float mean_luminance(const std::array<SampleRgba, 8U>& samples) {
    double total = 0.0;
    for (const auto& px : samples) {
        for (std::size_t c = 0U; c < 3U; ++c) {
            require(std::isfinite(px[c]) && px[c] >= 0.0F, "sky sample finite non-negative");
        }
        total += 0.2126 * px[0] + 0.7152 * px[1] + 0.0722 * px[2];
    }
    return static_cast<float>(total / static_cast<double>(samples.size()));
}

void verify_engine_owned_sky_and_moonlight(
    const std::filesystem::path& authored_cloudy_root,
    const std::filesystem::path& authored_clear_root,
    const std::filesystem::path& empty_root
) {
    if (!vice::runtime::runtime_environment_debug_compiled) return;
    using namespace vice;
    auto device = render::Device::create();
    require(device != nullptr, "native render device creates for moonlight test");

    auto make_renderer = [&](const std::filesystem::path& root) {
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
        renderer.set_adaptive_exposure(false);
        auto opts = renderer.render_diagnostics();
        opts.temporal_antialiasing = false;
        renderer.set_render_diagnostics(opts);
        return renderer;
    };

    auto output = device->create_texture(render::TextureDesc{
        .width = 320U,
        .height = 180U,
        .format = render::TextureFormat::bgra8_unorm,
        .usage = render::TextureUsage::color_attachment | render::TextureUsage::copy_source,
        .debug_name = "Engine-owned sky and moonlight fixture",
    });
    require(output != nullptr, "moonlight fixture target allocates");
    world::World sky_world;
    world::RegionDesc region;
    region.id = world::RegionId{1U};
    region.simulation_island = world::SimulationIslandId{1U};
    region.fidelity = world::RegionFidelity::full;
    region.bounds = world::RegionBounds{
        .min = {-100.0F, -100.0F, -100.0F},
        .max = {100.0F, 100.0F, 100.0F},
    };
    require(sky_world.register_region(region), "sky test region registers");
    const auto camera_id = world::PersistentId::parse("924f9321-3503-4e00-ae6a-000000000099");
    require(camera_id.has_value(), "sky camera ID parses");
    const auto camera_entity = sky_world.create_entity(*camera_id);
    require(camera_entity.has_value(), "sky camera entity creates");
    require(
        sky_world.set_spatial_state(
            *camera_entity,
            world::SpatialState{.global_position = {0.0, 2.0, 0.0}, .region = region.id}
        ),
        "sky camera spatial state"
    );
    // Pitch +35 deg around +X so the camera looks upward into the sky and cloud deck.
    require(
        sky_world.set_authored_transform(
            *camera_entity,
            world::AuthoredTransform{
                .rotation = {0.3007058F, 0.0F, 0.0F, 0.9537170F},
                .scale = {1.0F, 1.0F, 1.0F},
            }
        ),
        "sky camera upward pitch"
    );
    require(
        sky_world.set_camera(
            *camera_entity,
            world::Camera{
                .projection = world::CameraProjection::perspective,
                .vertical_fov_radians = 1.0471975512F,
                .near_plane = 0.1F,
                .far_plane = 500.0F,
                .primary = true,
            }
        ),
        "sky camera primary"
    );
    const auto camera_check = runtime::primary_camera_view(sky_world, 320.0F / 180.0F);
    require(camera_check.has_value() && camera_check->forward.y > 0.4F, "sky camera looks upward");

    // 1. An authored panorama does not change visible sky output.
    {
        runtime::RuntimeEnvironmentDebugController debug;
        require(debug.set_utc_datetime(runtime::UtcDateTime{.year = 2025, .month = 1, .day = 1, .hour = 0, .minute = 0, .second = 0.0}), "set midnight UTC");
        require(debug.set_moon_direction_override(60.0F, 180.0F), "raise moon for sky parity");
        require(debug.set_moon_phase_override(0.5F), "set full moon for sky parity");
        require(debug.set_weather_preset(runtime::RuntimeWeatherPreset::clear), "set clear weather");

        auto authored_renderer = make_renderer(authored_clear_root);
        auto empty_renderer = make_renderer(empty_root);
        authored_renderer.set_environment_debug(&debug);
        empty_renderer.set_environment_debug(&debug);

        std::string diagnostics;
        require(authored_renderer.render_offscreen(sky_world, *output, runtime::RenderResolution::native,
            {0.0F, 0.0F, 0.0F, 1.0F}, &diagnostics), diagnostics);
        require(authored_renderer.raw_scene_color() != nullptr, "authored raw scene color");
        const auto authored_sky = read_upper_sky_samples(*device, *authored_renderer.raw_scene_color());

        require(empty_renderer.render_offscreen(sky_world, *output, runtime::RenderResolution::native,
            {0.0F, 0.0F, 0.0F, 1.0F}, &diagnostics), diagnostics);
        require(empty_renderer.raw_scene_color() != nullptr, "empty raw scene color");
        const auto engine_sky = read_upper_sky_samples(*device, *empty_renderer.raw_scene_color());

        for (std::size_t i = 0U; i < authored_sky.size(); ++i) {
            for (std::size_t c = 0U; c < 3U; ++c) {
                require(std::abs(authored_sky[i][c] - engine_sky[i][c]) < 1.0e-4F,
                    "authored global panorama does not alter engine-owned sky output");
            }
        }
        authored_renderer.set_environment_debug(nullptr);
        empty_renderer.set_environment_debug(nullptr);
    }

    // 2. Under an authored .venv with overcast clouds, moon phase override
    //    strictly increases rendered cloud/haze radiance (new < quarter < full),
    //    and moon elevation override (below vs above horizon) takes effect.
    {
        auto render_phase = [&](const float phase, const float elevation_deg, float& out_direct) {
            auto renderer = make_renderer(authored_cloudy_root);
            runtime::RuntimeEnvironmentDebugController debug;
            require(debug.set_utc_datetime(runtime::UtcDateTime{.year = 2025, .month = 1, .day = 1, .hour = 0, .minute = 0, .second = 0.0}), "set midnight UTC");
            require(debug.set_moon_direction_override(elevation_deg, 180.0F), "set moon direction override");
            require(debug.set_moon_phase_override(phase), "set moon phase override");
            require(debug.set_weather_preset(runtime::RuntimeWeatherPreset::overcast), "set overcast weather");
            renderer.set_environment_debug(&debug);
            std::string diagnostics;
            for (int frame = 0; frame < 3; ++frame) {
                require(renderer.render_offscreen(sky_world, *output, runtime::RenderResolution::native,
                    {0.0F, 0.0F, 0.0F, 1.0F}, &diagnostics), diagnostics);
            }
            require(renderer.effective_volumetric_clouds_enabled(), "overcast clouds active under authored .venv");
            out_direct = renderer.last_moonlight_frame().direct_intensity;
            require(renderer.raw_scene_color() != nullptr, "cloud raw scene color");
            const auto samples = read_upper_sky_samples(*device, *renderer.raw_scene_color());
            renderer.set_environment_debug(nullptr);
            return mean_luminance(samples);
        };

        float direct_new = 0.0F;
        float direct_quarter = 0.0F;
        float direct_full = 0.0F;
        float direct_below = 0.0F;
        const float lum_new = render_phase(0.0F, 60.0F, direct_new);
        const float lum_quarter = render_phase(0.25F, 60.0F, direct_quarter);
        const float lum_full = render_phase(0.5F, 60.0F, direct_full);
        const float lum_below = render_phase(0.5F, -30.0F, direct_below);

        std::cout << "Authored .venv night cloud/haze luminance: new=" << lum_new
                  << " quarter=" << lum_quarter << " full=" << lum_full
                  << " below_horizon=" << lum_below << '\n';

        require(direct_new < direct_quarter && direct_quarter < direct_full,
            "moonlight direct intensity increases new < quarter < full");
        require(direct_below == 0.0F && direct_full > 0.0F,
            "moon below horizon zeroes direct moonlight");
        require(lum_new < lum_quarter && lum_quarter < lum_full,
            "rendered cloud/haze radiance increases with moon phase (new < quarter < full) under authored .venv");
        require(lum_below < lum_full,
            "raising the moon above the horizon increases night cloud/haze radiance");
    }
}

} // namespace

int main() {
    using namespace vice;
    std::error_code error;
    const auto base = std::filesystem::temp_directory_path(error) / "vice_authored_environment_weather_test";
    require(!error, "temporary directory path");
    std::filesystem::remove_all(base, error);
    for (const char* name : {"cloudy", "clear", "none", "empty"}) {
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
    verify_engine_owned_sky_and_moonlight(base / "cloudy", base / "clear", base / "empty");

    std::filesystem::remove_all(base, error);
    require(!error, "temporary cleanup");
    std::cout << "Authored environment weather cloud and moonlight rules validated\n";
    return 0;
}
