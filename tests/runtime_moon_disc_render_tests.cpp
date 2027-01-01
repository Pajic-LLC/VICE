// Render test (ADR 0064): physical crescents have their lit side toward the Sun.
#include <vice/render/rhi.hpp>
#include <vice/runtime/astronomy.hpp>
#include <vice/runtime/environment_debug.hpp>
#include <vice/runtime/render_quality.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/runtime/weather.hpp>
#include <vice/world/world.hpp>

#include <cstdlib>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

void require(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "moon disc render test failed: " << message << '\n';
    std::exit(1);
}

struct Rgba { float r, g, b, a; };

constexpr std::uint32_t width = 256U;
constexpr std::uint32_t height = 256U;

std::vector<Rgba> read_texture(vice::render::Device& device, vice::render::Texture& texture, const char* label) {
    using namespace vice::render;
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
        .debug_name = "Night sky readback shader",
    });
    require(shader != nullptr, std::string(label) + " readback shader compiles");
    auto pipeline = device.create_compute_pipeline(ComputePipelineDesc{
        .compute_shader = shader.get(),
        .thread_group_size = {8U, 8U, 1U},
        .debug_name = "Night sky readback pipeline",
    });
    const std::size_t count = static_cast<std::size_t>(texture.width()) * texture.height();
    const std::size_t bytes = count * sizeof(Rgba);
    auto storage = device.create_buffer({
        .size = bytes,
        .usage = BufferUsage::storage | BufferUsage::copy_source,
        .memory = MemoryLocation::gpu_only,
        .debug_name = "Night sky readback storage",
    });
    auto readback = device.create_buffer({
        .size = bytes,
        .usage = BufferUsage::copy_destination,
        .memory = MemoryLocation::gpu_to_cpu,
        .debug_name = "Night sky readback buffer",
    });
    require(pipeline && storage && readback, std::string(label) + " readback resources allocate");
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

float luma(const Rgba& p) { return 0.2126F * p.r + 0.7152F * p.g + 0.0722F * p.b; }

} // namespace

int main() {
    using namespace vice;
    if (!runtime::runtime_environment_debug_compiled) {
        std::cout << "environment debug not compiled; moon disc render test skipped\n";
        return 0;
    }
    std::error_code error;
    const auto root = std::filesystem::temp_directory_path(error) / "vice_moon_disc_render";
    std::filesystem::remove_all(root, error);
    std::filesystem::create_directories(root, error);
    require(!error, "empty content root creates");

    auto device = render::Device::create();
    require(device != nullptr, "native render device creates");

    world::World sky_world;
    world::RegionDesc region;
    region.id = world::RegionId{1U};
    region.simulation_island = world::SimulationIslandId{1U};
    region.fidelity = world::RegionFidelity::full;
    region.bounds = world::RegionBounds{.min = {-100.0F, -100.0F, -100.0F}, .max = {100.0F, 100.0F, 100.0F}};
    require(sky_world.register_region(region), "region registers");
    const auto camera_id = world::PersistentId::parse("924f9321-3503-4e00-ae6a-0000000000a1");
    require(camera_id.has_value(), "camera ID parses");
    const auto camera_entity = sky_world.create_entity(*camera_id);
    require(camera_entity.has_value(), "camera entity creates");
    require(sky_world.set_spatial_state(*camera_entity,
        world::SpatialState{.global_position = {0.0, 2.0, 0.0}, .region = region.id}), "camera spatial state");
    require(sky_world.set_authored_transform(*camera_entity, world::AuthoredTransform{
        .rotation = {0.0F, 0.9238795F, -0.3826834F, 0.0F},
        .scale = {1.0F, 1.0F, 1.0F},
    }), "camera transform");
    constexpr float vertical_fov = 0.03F;
    require(sky_world.set_camera(*camera_entity, world::Camera{
        .projection = world::CameraProjection::perspective,
        .vertical_fov_radians = vertical_fov,
        .near_plane = 0.1F,
        .far_plane = 500.0F,
        .primary = true,
    }), "narrow-field camera");

    auto output = device->create_texture(render::TextureDesc{
        .width = width,
        .height = height,
        .format = render::TextureFormat::bgra8_unorm,
        .usage = render::TextureUsage::color_attachment | render::TextureUsage::sampled | render::TextureUsage::copy_source,
        .debug_name = "Moon disc LDR target",
    });
    require(output != nullptr, "LDR target allocates");

    runtime::RuntimeSceneRenderer renderer;
    std::string diagnostics;
    require(renderer.initialize(*device, render::TextureFormat::bgra8_unorm, root, &diagnostics), diagnostics);
    require(renderer.resize(platform::WindowMetrics{
        .width = width, .height = height, .drawable_width = width, .drawable_height = height, .scale_factor = 1.0F,
    }, &diagnostics), diagnostics);
    require(runtime::apply_render_quality_tier(renderer, runtime::RenderQualityTier::medium, &diagnostics), diagnostics);
    renderer.set_adaptive_exposure(true);
    auto opts = renderer.render_diagnostics();
    opts.temporal_antialiasing = false;
    renderer.set_render_diagnostics(opts);

    struct Case { const char* name; double unix_seconds; double latitude; double longitude; bool waxing; };
    const std::array<Case, 4> cases{{
        {"Miami waxing crescent", 1'799'712'000.0, 25.77, -80.19, true},
        {"Miami waning crescent", 1'798'797'600.0, 25.77, -80.19, false},
        {"Berlin waxing crescent", 1'799'683'200.0, 52.50, 13.40, true},
        {"Berlin waning crescent", 1'798'779'600.0, 52.50, 13.40, false},
    }};
    bool passed = true;
    for (const auto& c : cases) {
        runtime::RuntimeAstronomySettings astronomy;
        astronomy.epoch_unix_seconds = c.unix_seconds;
        astronomy.observer_latitude_degrees = c.latitude;
        astronomy.observer_longitude_degrees = c.longitude;
        require(renderer.set_astronomy_settings(astronomy, &diagnostics), diagnostics);
        const auto f = runtime::evaluate_runtime_celestial_frame(0U, astronomy);
        require(f.moon_illumination > 0.05F && f.moon_illumination < 0.45F, "physical crescent");
        require((f.moon_phase < 0.5F) == c.waxing, "crescent phase");

        const math::Vec3 forward = math::normalize(f.moon_direction);
        float yaw = std::atan2(forward.x, -forward.z) * 57.2957795F;
        if (yaw < 0.0F) yaw += 360.0F;
        const float pitch = std::asin(std::clamp(forward.y, -1.0F, 1.0F)) * 57.2957795F;
        runtime::RuntimeEnvironmentDebugController debug{astronomy};
        require(debug.set_unix_seconds(c.unix_seconds), "set time");
        require(debug.set_camera_override(yaw, pitch), "camera faces the physical moon");
        require(debug.set_weather_preset(runtime::RuntimeWeatherPreset::clear), "clear weather");
        renderer.set_environment_debug(&debug);
        for (int frame = 0; frame < 3; ++frame) {
            require(renderer.render_offscreen(sky_world, *output, runtime::RenderResolution::native,
                {0.0F, 0.0F, 0.0F, 1.0F}, &diagnostics), diagnostics);
        }
        require(renderer.raw_scene_color() != nullptr, "raw HDR scene color");
        const auto hdr = read_texture(*device, *renderer.raw_scene_color(), "HDR");
        const int hw = static_cast<int>(renderer.raw_scene_color()->width());
        const int hh = static_cast<int>(renderer.raw_scene_color()->height());

        // Sun direction expressed in the debug camera's projection basis.
        const math::Vec3 up{0.0F, 1.0F, 0.0F};
        math::Vec3 right = math::normalize(math::cross(forward, up));
        const math::Vec3 sun = f.sun_direction;
        const float b = math::dot(sun, right);
        const float a = ((sun.x - b * right.x) * forward.x + (sun.z - b * right.z) * forward.z) /
            (forward.x * forward.x + forward.z * forward.z);
        const float cc = (sun.y - b * right.y) - a * forward.y;
        const float sun_length = std::hypot(b, cc);
        require(sun_length > 1.0e-4F, "Sun has a projected direction");
        const float sun_x = b / sun_length;
        const float sun_y = cc / sun_length;

        const float radius_px = static_cast<float>(hh) * 0.5F *
            std::tan(f.moon_angular_radius_radians) / std::tan(vertical_fov * 0.5F);
        std::vector<float> outside;
        float peak = 0.0F;
        for (int y = 0; y < hh; ++y) {
            for (int x = 0; x < hw; ++x) {
                const float dx = static_cast<float>(x) + 0.5F - static_cast<float>(hw) * 0.5F;
                const float dy = static_cast<float>(hh) * 0.5F - (static_cast<float>(y) + 0.5F);
                const float r = std::hypot(dx, dy) / radius_px;
                const float l = luma(hdr[static_cast<std::size_t>(y * hw + x)]);
                require(std::isfinite(l), "finite HDR radiance");
                if (r > 1.3F && r < 2.0F) outside.push_back(l);
                if (r < 1.0F) peak = std::max(peak, l);
            }
        }
        require(!outside.empty(), "background samples");
        std::nth_element(outside.begin(), outside.begin() + static_cast<std::ptrdiff_t>(outside.size() / 2), outside.end());
        const float background = outside[outside.size() / 2];

        double toward = 0.0, away = 0.0, cx = 0.0, cy = 0.0, total = 0.0;
        int lit_pixels = 0;
        for (int y = 0; y < hh; ++y) {
            for (int x = 0; x < hw; ++x) {
                const float dx = static_cast<float>(x) + 0.5F - static_cast<float>(hw) * 0.5F;
                const float dy = static_cast<float>(hh) * 0.5F - (static_cast<float>(y) + 0.5F);
                if (std::hypot(dx, dy) >= radius_px * 1.1F) continue;
                const float excess = luma(hdr[static_cast<std::size_t>(y * hw + x)]) - background;
                if (excess <= 0.1F * (peak - background)) continue;
                ++lit_pixels;
                if (dx * sun_x + dy * sun_y >= 0.0F) toward += excess;
                else away += excess;
                cx += excess * dx;
                cy += excess * dy;
                total += excess;
            }
        }
        const double centroid = std::hypot(cx, cy);
        const double alignment = centroid > 0.0 ? (cx * sun_x + cy * sun_y) / centroid : -1.0;
        std::cerr << c.name << " illumination=" << f.moon_illumination
                  << " radius_px=" << radius_px << " peak=" << peak << " background=" << background
                  << " toward_sun=" << toward << " away_from_sun=" << away
                  << " lit_pixels=" << lit_pixels << " sun_dir=" << sun_x << ',' << sun_y
                  << " centroid_alignment=" << alignment << '\n';
        if (!(radius_px > 8.0F && lit_pixels > 20 && peak > background + 0.0005F &&
              toward > 3.0 * away && alignment > 0.9)) {
            passed = false;
        }
        renderer.set_environment_debug(nullptr);
    }
    std::filesystem::remove_all(root, error);
    require(passed, "rendered crescent lit side faces the Sun");
    return 0;
}
