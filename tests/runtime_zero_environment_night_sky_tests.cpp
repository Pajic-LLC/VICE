// Zero-environment night sky witness.
// A project with no .venvc and no authored directional light, midnight,
// moon at 45 degrees elevation and azimuth 180, looking straight at the moon.
// Logs HDR (pre-tonemap) and LDR (post-tonemap) radiance for the moon disc,
// the star field, clouds and the sky background.
#include <vice/render/rhi.hpp>
#include <vice/runtime/environment_debug.hpp>
#include <vice/runtime/render_quality.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/runtime/weather.hpp>
#include <vice/world/world.hpp>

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
    std::cerr << "zero environment night sky test failed: " << message << '\n';
    std::exit(1);
}

struct Rgba { float r, g, b, a; };

constexpr std::uint32_t width = 1280U;
constexpr std::uint32_t height = 720U;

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
        std::cout << "environment debug not compiled; night sky witness skipped\n";
        return 0;
    }
    std::error_code error;
    const auto root = std::filesystem::temp_directory_path(error) / "vice_zero_environment_night_sky";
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
    // Yaw 180 then pitch +45: forward (0, 0.707, 0.707), toward azimuth 180 at 45 degrees elevation.
    require(sky_world.set_authored_transform(*camera_entity, world::AuthoredTransform{
        .rotation = {0.0F, 0.9238795F, -0.3826834F, 0.0F},
        .scale = {1.0F, 1.0F, 1.0F},
    }), "camera faces the moon");
    require(sky_world.set_camera(*camera_entity, world::Camera{
        .projection = world::CameraProjection::perspective,
        .vertical_fov_radians = 1.0471975512F,
        .near_plane = 0.1F,
        .far_plane = 500.0F,
        .primary = true,
    }), "camera primary");
    const auto view = runtime::primary_camera_view(sky_world, static_cast<float>(width) / static_cast<float>(height));
    require(view.has_value(), "camera view resolves");
    std::cerr << "camera forward " << view->forward.x << ' ' << view->forward.y << ' ' << view->forward.z << '\n';
    require(view->forward.y > 0.6F && view->forward.z > 0.6F, "camera looks south and up at the moon");

    auto output = device->create_texture(render::TextureDesc{
        .width = width,
        .height = height,
        .format = render::TextureFormat::bgra8_unorm,
        .usage = render::TextureUsage::color_attachment | render::TextureUsage::sampled | render::TextureUsage::copy_source,
        .debug_name = "Night sky LDR target",
    });
    require(output != nullptr, "LDR target allocates");

    struct Result { float moon_ldr = 0; float moon_hdr = 0; float sky_ldr_mean = 0; float median_ldr = 0; float star_ldr = 0; float median_hdr = 0; bool clouds = false;
        float cloud_hdr_mean = 0; float near_moon_hdr = 0; float away_moon_hdr = 0; float halo_ldr = 0; float far_ldr = 0; float frame_ldr_mean = 0;
        float actual_exposure = 0; float bloom_halo = 0; float bloom_far = 0;
        float bloom_reference_error = 0; float bloom_reference_mean = 0; bool bloom_read = false;
        float center_hdr_luma = 0.0F; float center_hdr_chroma = 0.0F;
        float rainbow_red_edge_contrast = 0.0F; };
    const auto run = [&](const char* label, const float phase, const runtime::RuntimeWeatherPreset weather,
                         const bool adapt, const bool daytime = false,
                         const float sun_elevation = 55.0F, const float sun_azimuth = 180.0F,
                         const bool rainbow_witness = false) -> Result {
        runtime::RuntimeSceneRenderer renderer;
        std::string diagnostics;
        require(renderer.initialize(*device, render::TextureFormat::bgra8_unorm, root, &diagnostics), diagnostics);
        require(renderer.resize(platform::WindowMetrics{
            .width = width, .height = height, .drawable_width = width, .drawable_height = height, .scale_factor = 1.0F,
        }, &diagnostics), diagnostics);
        require(runtime::apply_render_quality_tier(renderer, runtime::RenderQualityTier::medium, &diagnostics), diagnostics);
        renderer.set_adaptive_exposure(adapt);
        auto opts = renderer.render_diagnostics();
        opts.temporal_antialiasing = false;
        renderer.set_render_diagnostics(opts);

        runtime::RuntimeEnvironmentDebugController debug;
        if (daytime) {
            require(debug.set_utc_datetime(runtime::UtcDateTime{.year = 2027, .month = 1, .day = 1, .hour = 17, .minute = 0, .second = 0.0}),
                "noon EST");
            require(debug.set_sun_override(sun_elevation, sun_azimuth), "day sun override");
        } else {
            require(debug.set_utc_datetime(runtime::UtcDateTime{.year = 2027, .month = 1, .day = 1, .hour = 5, .minute = 0, .second = 0.0}),
                "midnight EST");
        }
        require(debug.set_moon_direction_override(45.0F, 180.0F), "moon at 45 elevation azimuth 180");
        require(debug.set_moon_phase_override(phase), "moon phase override");
        require(debug.set_weather_preset(weather), "weather override");
        if (rainbow_witness) {
            // Keep the cloud column clear so direct sunlight survives, then add
            // rain droplets through the same weather input used by the renderer.
            require(debug.apply_weather_parameters(runtime::RuntimeWeatherParameterPatch{
                .precipitation_mm_h = 12.0F,
                .turbidity = 0.04F,
            }), "rainbow droplet and aerosol inputs");
            // Sun: north at +15 degrees. The camera looks south at +26 degrees,
            // placing the primary 41.5-degree antisolar bow at frame centre.
            require(debug.set_camera_override(180.0F, 26.0F),
                "camera aims at the anti-solar rainbow annulus");
        }
        renderer.set_environment_debug(&debug);
        for (int frame = 0; frame < 4; ++frame) {
            require(renderer.render_offscreen(sky_world, *output, runtime::RenderResolution::native,
                {0.0F, 0.0F, 0.0F, 1.0F}, &diagnostics), diagnostics);
        }
        require(renderer.raw_scene_color() != nullptr, "raw HDR scene color");
        const auto hdr = read_texture(*device, *renderer.raw_scene_color(), "HDR");
        const auto ldr = read_texture(*device, *output, "LDR");
        float rainbow_red_edge_contrast = 0.0F;
        if (rainbow_witness) {
            // The witness camera places the red outer edge of the primary bow
            // slightly above frame centre. Compare a 7x7 patch there against
            // symmetric off-bow sky patches to remove the vertical sky gradient.
            const auto mean_red_patch = [&](const int center_y) {
                double sum = 0.0;
                std::size_t count = 0U;
                for (int y = center_y - 3; y <= center_y + 3; ++y) {
                    for (int x = static_cast<int>(width / 2U) - 3;
                         x <= static_cast<int>(width / 2U) + 3; ++x) {
                        if (x < 0 || y < 0 || x >= static_cast<int>(width) ||
                            y >= static_cast<int>(height)) continue;
                        sum += ldr[static_cast<std::size_t>(y) * width +
                            static_cast<std::size_t>(x)].r;
                        ++count;
                    }
                }
                return count == 0U ? 0.0F : static_cast<float>(sum / static_cast<double>(count));
            };
            const float bow_red = mean_red_patch(static_cast<int>(height / 2U) - 15);
            const float background_red = 0.5F * (
                mean_red_patch(static_cast<int>(height / 2U) - 64) +
                mean_red_patch(static_cast<int>(height / 2U) + 64)
            );
            rainbow_red_edge_contrast = bow_red - background_red;
        }
        const std::uint32_t hw = renderer.raw_scene_color()->width();
        const std::uint32_t hh = renderer.raw_scene_color()->height();
        const auto moon = renderer.last_moonlight_frame();
        const auto& center_pixel = hdr[static_cast<std::size_t>(hh / 2U) * hw + hw / 2U];
        const float center_max = std::max({center_pixel.r, center_pixel.g, center_pixel.b});
        const float center_min = std::min({center_pixel.r, center_pixel.g, center_pixel.b});
        const float center_hdr_luma = luma(center_pixel);
        const float center_hdr_chroma = center_max > 1.0e-6F
            ? (center_max - center_min) / center_max : 0.0F;

        // Moon disc: brightest HDR pixel near the image center, scaled to HDR size.
        const float sx = static_cast<float>(hw) / static_cast<float>(width);
        const float sy = static_cast<float>(hh) / static_cast<float>(height);
        const int cx = static_cast<int>(hw / 2U);
        const int cy = static_cast<int>(hh / 2U);
        float moon_hdr = 0.0F;
        int mx = cx, my = cy;
        for (int y = cy - static_cast<int>(24 * sy); y <= cy + static_cast<int>(24 * sy); ++y) {
            for (int x = cx - static_cast<int>(24 * sx); x <= cx + static_cast<int>(24 * sx); ++x) {
                if (x < 0 || y < 0 || x >= static_cast<int>(hw) || y >= static_cast<int>(hh)) continue;
                const float l = luma(hdr[static_cast<std::size_t>(y) * hw + static_cast<std::size_t>(x)]);
                if (l > moon_hdr) { moon_hdr = l; mx = x; my = y; }
            }
        }
        const int lx = std::min(static_cast<int>(width) - 1, static_cast<int>(mx / sx));
        const int ly = std::min(static_cast<int>(height) - 1, static_cast<int>(my / sy));
        const float moon_ldr = luma(ldr[static_cast<std::size_t>(ly) * width + static_cast<std::size_t>(lx)]) ;

        double hdr_sum = 0.0, ldr_sum = 0.0;
        std::vector<float> hdr_luma;
        hdr_luma.reserve(hdr.size());
        float star_hdr = 0.0F;
        for (std::uint32_t y = 0; y < hh; ++y) {
            for (std::uint32_t x = 0; x < hw; ++x) {
                const float l = luma(hdr[static_cast<std::size_t>(y) * hw + x]);
                hdr_sum += l;
                hdr_luma.push_back(l);
                const bool near_moon = std::abs(static_cast<int>(x) - cx) < static_cast<int>(14 * sx) &&
                    std::abs(static_cast<int>(y) - cy) < static_cast<int>(14 * sy);
                if (!near_moon) star_hdr = std::max(star_hdr, l);
            }
        }
        float star_ldr = 0.0F;
        std::uint32_t star_pixels = 0U;
        float ldr_max = 0.0F;
        for (std::uint32_t y = 0; y < height; ++y) {
            for (std::uint32_t x = 0; x < width; ++x) {
                const float l = luma(ldr[static_cast<std::size_t>(y) * width + x]);
                ldr_sum += l;
                ldr_max = std::max(ldr_max, l);
                const bool near_moon = std::abs(static_cast<int>(x) - static_cast<int>(width / 2U)) < 14 &&
                    std::abs(static_cast<int>(y) - static_cast<int>(height / 2U)) < 14;
                if (!near_moon) {
                    star_ldr = std::max(star_ldr, l);
                    if (l > 0.08F) ++star_pixels;
                }
            }
        }
        std::sort(hdr_luma.begin(), hdr_luma.end());
        const float p99 = hdr_luma[hdr_luma.size() * 99U / 100U];
        const auto corner = hdr.front();
        std::size_t bright = 0;
        float bright_l = -1.0F;
        for (std::size_t i = 0; i < hdr.size(); ++i) {
            const float l = luma(hdr[i]);
            if (l > bright_l) { bright_l = l; bright = i; }
        }
        const std::uint32_t bx = static_cast<std::uint32_t>(bright % hw);
        const std::uint32_t by = static_cast<std::uint32_t>(bright / hw);
        std::uint32_t lit = 0;
        for (const auto& px : hdr) {
            if (luma(px) > 0.002F) ++lit;
        }
        {
            std::cerr << label << " lit_pixels";
            std::uint32_t shown = 0;
            for (std::uint32_t y = 0; y < hh; ++y) {
                for (std::uint32_t x = 0; x < hw; ++x) {
                    const auto& px = hdr[static_cast<std::size_t>(y) * hw + x];
                    const float l = luma(px);
                    if (l > 0.0004F && shown < 80U) {
                        std::cerr << " (" << x << ',' << y << ':' << l << ')';
                        ++shown;
                    }
                }
            }
            std::cerr << '\n';
            std::string safe = label;
            for (char& c : safe) if (c == ' ') c = '_';
            const auto ppm = std::filesystem::path("/tmp") / ("night_" + safe + ".ppm");
            std::ofstream out(ppm, std::ios::binary);
            out << "P6\n" << hw << ' ' << hh << "\n255\n";
            // Adaptive captures and the rainbow witness should show the
            // renderer's actual display-referred output. The historical x40
            // HDR boost remains useful only for fixed-exposure diagnostics;
            // applying it to adapted daylight witnesses clips the frame white.
            const bool display_referred_witness = adapt || rainbow_witness;
            for (std::uint32_t y = 0; y < hh; ++y) {
                for (std::uint32_t x = 0; x < hw; ++x) {
                    const auto& px = display_referred_witness
                        ? ldr[static_cast<std::size_t>(y) * width + x]
                        : hdr[static_cast<std::size_t>(y) * hw + x];
                    const auto enc = [display_referred_witness](float v) {
                        if (display_referred_witness) {
                            return static_cast<char>(std::clamp(v * 255.0F, 0.0F, 255.0F));
                        }
                        v = std::max(v, 0.0F);
                        const float boosted = std::pow(std::min(v * 40.0F, 1.0F), 1.0F / 2.2F);
                        return static_cast<char>(std::clamp(boosted * 255.0F, 0.0F, 255.0F));
                    };
                    const char rgb[3]{enc(px.r), enc(px.g), enc(px.b)};
                    out.write(rgb, 3);
                }
            }
            std::cerr << label << " ppm=" << ppm.string()
                << " source=" << (display_referred_witness ? "display-referred" : "boosted-HDR") << '\n';
        }
        std::cerr << label << " center5x5_hdr";
        for (int y = cy - 2; y <= cy + 2; ++y) {
            for (int x = cx - 2; x <= cx + 2; ++x) {
                const auto& px = hdr[static_cast<std::size_t>(y) * hw + static_cast<std::size_t>(x)];
                std::cerr << ' ' << px.r << '/' << px.g << '/' << px.b;
            }
        }
        std::uint32_t nans = 0;
        for (const auto& px : hdr) {
            if (!std::isfinite(px.r) || !std::isfinite(px.g) || !std::isfinite(px.b)) ++nans;
        }
        std::cerr << " nans=" << nans << '\n';
        std::cerr << label
            << " hdr=" << hw << 'x' << hh
            << " clouds_reported=" << renderer.effective_volumetric_clouds_enabled()
            << " moon_direct=" << moon.direct_intensity
            << " moon_ambient=" << moon.ambient_intensity
            << " moon_active=" << moon.active
            << " | moon_disc_hdr=" << moon_hdr << " moon_disc_ldr=" << moon_ldr
            << " | center_hdr_luma=" << center_hdr_luma
            << " center_hdr_chroma=" << center_hdr_chroma
            << " | sky_hdr_mean=" << hdr_sum / static_cast<double>(hdr.size())
            << " sky_ldr_mean=" << ldr_sum / static_cast<double>(ldr.size())
            << " hdr_p99=" << p99
            << " | offmoon_hdr_max=" << star_hdr
            << " offmoon_ldr_max=" << star_ldr
            << " offmoon_ldr_pixels_gt_0.08=" << star_pixels
            << " ldr_max=" << ldr_max
            << " | hdr_corner=" << corner.r << ',' << corner.g << ',' << corner.b
            
            << " | brightest_hdr=" << bright_l << " at " << bx << ',' << by
            << " hdr_pixels_gt_0.002=" << lit
            << " moon_dir=" << moon.direction.x << ',' << moon.direction.y << ',' << moon.direction.z
            << " moon_illum=" << moon.illumination
           << '\n';
        std::vector<float> ldr_luma;
        ldr_luma.reserve(ldr.size());
        for (const auto& px : ldr) ldr_luma.push_back(luma(px));
        std::sort(ldr_luma.begin(), ldr_luma.end());
        Result result;
        result.moon_ldr = moon_ldr;
        result.moon_hdr = moon_hdr;
        result.center_hdr_luma = center_hdr_luma;
        result.center_hdr_chroma = center_hdr_chroma;
        result.rainbow_red_edge_contrast = rainbow_red_edge_contrast;
        result.sky_ldr_mean = static_cast<float>(ldr_sum / static_cast<double>(ldr.size()));
        result.median_ldr = ldr_luma[ldr_luma.size() / 2U];
        result.star_ldr = star_ldr;
        result.median_hdr = hdr_luma[hdr_luma.size() / 2U];
        result.clouds = renderer.effective_volumetric_clouds_enabled();
        {
            // Angular rings around the moon, which sits at the frame center.
            // Pixel angle uses the 60 degree vertical FOV of the witness camera.
            const float radians_per_pixel = 1.0471975512F / static_cast<float>(hh);
            const float ldr_radians_per_pixel = 1.0471975512F / static_cast<float>(height);
            double cloud_sum = 0.0, near_sum = 0.0, away_sum = 0.0;
            std::size_t cloud_n = 0, near_n = 0, away_n = 0;
            for (std::uint32_t y = 0; y < hh; ++y) {
                for (std::uint32_t x = 0; x < hw; ++x) {
                    const float dx = static_cast<float>(static_cast<int>(x) - cx);
                    const float dy = static_cast<float>(static_cast<int>(y) - cy);
                    const float angle = std::sqrt(dx * dx + dy * dy) * radians_per_pixel;
                    const float l = luma(hdr[static_cast<std::size_t>(y) * hw + x]);
                    if (angle > 0.02F) { cloud_sum += l; ++cloud_n; }
                    if (angle > 0.02F && angle < 0.14F) { near_sum += l; ++near_n; }
                    if (angle > 0.30F) { away_sum += l; ++away_n; }
                }
            }
            double halo_sum = 0.0, far_sum = 0.0, frame_sum = 0.0;
            std::size_t halo_n = 0, far_n = 0;
            for (std::uint32_t y = 0; y < height; ++y) {
                for (std::uint32_t x = 0; x < width; ++x) {
                    const float dx = static_cast<float>(static_cast<int>(x) - static_cast<int>(width / 2U));
                    const float dy = static_cast<float>(static_cast<int>(y) - static_cast<int>(height / 2U));
                    const float angle = std::sqrt(dx * dx + dy * dy) * ldr_radians_per_pixel;
                    const float l = luma(ldr[static_cast<std::size_t>(y) * width + x]);
                    frame_sum += l;
                    if (angle > 0.012F && angle < 0.06F) { halo_sum += l; ++halo_n; }
                    if (angle > 0.16F && angle < 0.28F) { far_sum += l; ++far_n; }
                }
            }
            result.cloud_hdr_mean = cloud_n ? static_cast<float>(cloud_sum / static_cast<double>(cloud_n)) : 0.0F;
            result.near_moon_hdr = near_n ? static_cast<float>(near_sum / static_cast<double>(near_n)) : 0.0F;
            result.away_moon_hdr = away_n ? static_cast<float>(away_sum / static_cast<double>(away_n)) : 0.0F;
            result.halo_ldr = halo_n ? static_cast<float>(halo_sum / static_cast<double>(halo_n)) : 0.0F;
            result.far_ldr = far_n ? static_cast<float>(far_sum / static_cast<double>(far_n)) : 0.0F;
            result.frame_ldr_mean = static_cast<float>(frame_sum / static_cast<double>(ldr.size()));
            std::cerr << label << " moonlit_metrics cloud_hdr_mean=" << result.cloud_hdr_mean
                << " near_moon_hdr=" << result.near_moon_hdr
                << " away_moon_hdr=" << result.away_moon_hdr
                << " halo_ldr=" << result.halo_ldr
                << " far_ldr=" << result.far_ldr
                << " frame_ldr_mean=" << result.frame_ldr_mean << '\n';
        }
        if (daytime || (adapt && weather == runtime::RuntimeWeatherPreset::clear && phase > 0.25F)) {
            require(renderer.bloom_color() != nullptr && renderer.exposure_color() != nullptr,
                "bloom and exposure diagnostics are available");
            const auto exposure_px = read_texture(*device, *renderer.exposure_color(), "exposure");
            const auto bloom = read_texture(*device, *renderer.bloom_color(), "bloom");
            const int bw = static_cast<int>(renderer.bloom_color()->width());
            const int bh = static_cast<int>(renderer.bloom_color()->height());
            result.actual_exposure = exposure_px.front().r;
            result.bloom_read = true;
            double halo = 0.0, far = 0.0;
            std::size_t halo_n = 0, far_n = 0;
            // Narrow ring immediately outside the moon disc, where the blur
            // kernel spreads the extracted moonlight.
            for (int y = 0; y < bh; ++y) {
                for (int x = 0; x < bw; ++x) {
                    const float dx = (static_cast<float>(x) + 0.5F - static_cast<float>(bw) * 0.5F) /
                        static_cast<float>(bh) * 1.0471975512F;
                    const float dy = (static_cast<float>(y) + 0.5F - static_cast<float>(bh) * 0.5F) /
                        static_cast<float>(bh) * 1.0471975512F;
                    const float angle = std::sqrt(dx * dx + dy * dy);
                    const float l = luma(bloom[static_cast<std::size_t>(y) * static_cast<std::size_t>(bw) + static_cast<std::size_t>(x)]);
                    if (angle > 0.006F && angle < 0.020F) { halo += l; ++halo_n; }
                    if (angle > 0.16F && angle < 0.28F) { far += l; ++far_n; }
                }
            }
            result.bloom_halo = halo_n ? static_cast<float>(halo / static_cast<double>(halo_n)) : 0.0F;
            result.bloom_far = far_n ? static_cast<float>(far / static_cast<double>(far_n)) : 0.0F;
            if (daytime) {
                // Reference: the original daylight extraction at raw HDR 1.35,
                // followed by the original separable Gaussian blur.
                using V3 = std::array<float, 3>;
                const auto sample_axis = [](float coordinate, int size, int& i0, int& i1, float& f) {
                    const float c = coordinate - 0.5F;
                    const float base = std::floor(c);
                    f = c - base;
                    i0 = std::clamp(static_cast<int>(base), 0, size - 1);
                    i1 = std::clamp(static_cast<int>(base) + 1, 0, size - 1);
                };
                std::vector<V3> extracted(static_cast<std::size_t>(bw) * static_cast<std::size_t>(bh));
                for (int y = 0; y < bh; ++y) {
                    int y0, y1; float fy;
                    sample_axis((static_cast<float>(y) + 0.5F) / static_cast<float>(bh) * static_cast<float>(hh),
                        static_cast<int>(hh), y0, y1, fy);
                    for (int x = 0; x < bw; ++x) {
                        int x0, x1; float fx;
                        sample_axis((static_cast<float>(x) + 0.5F) / static_cast<float>(bw) * static_cast<float>(hw),
                            static_cast<int>(hw), x0, x1, fx);
                        const auto at = [&](int px, int py) -> const Rgba& {
                            return hdr[static_cast<std::size_t>(py) * hw + static_cast<std::size_t>(px)];
                        };
                        const Rgba& a = at(x0,y0); const Rgba& b = at(x1,y0);
                        const Rgba& c = at(x0,y1); const Rgba& d = at(x1,y1);
                        const auto blend = [&](float av, float bv, float cv, float dv) {
                            const float top = av + (bv-av)*fx;
                            const float bottom = cv + (dv-cv)*fx;
                            return std::max(top + (bottom-top)*fy, 0.0F);
                        };
                        V3 color{blend(a.r,b.r,c.r,d.r), blend(a.g,b.g,c.g,d.g), blend(a.b,b.b,c.b,d.b)};
                        const float brightness = std::max(color[0], std::max(color[1], color[2]));
                        constexpr float threshold = 1.35F;
                        constexpr float knee = threshold * 0.40F;
                        float soft = std::clamp(brightness-threshold+knee, 0.0F, 2.0F*knee);
                        soft = soft*soft/(4.0F*knee+0.00001F);
                        const float scale = std::max(brightness-threshold, soft) / std::max(brightness, 0.00001F);
                        for (float& channel : color) channel *= scale;
                        extracted[static_cast<std::size_t>(y)*static_cast<std::size_t>(bw)+static_cast<std::size_t>(x)] = color;
                    }
                }
                const auto blur = [&](const std::vector<V3>& input, bool horizontal) {
                    std::vector<V3> out(input.size());
                    constexpr std::array<float,5> offsets{0.0F,1.3846153846F,-1.3846153846F,3.2307692308F,-3.2307692308F};
                    constexpr std::array<float,5> weights{0.2270270270F,0.3162162162F,0.3162162162F,0.0702702703F,0.0702702703F};
                    for (int y=0;y<bh;++y) for (int x=0;x<bw;++x) {
                        V3 sum{0.0F,0.0F,0.0F};
                        for (std::size_t k=0;k<offsets.size();++k) {
                            int i0,i1; float f;
                            sample_axis(static_cast<float>(horizontal?x:y)+0.5F+offsets[k],horizontal?bw:bh,i0,i1,f);
                            const auto index0=static_cast<std::size_t>(horizontal?y:i0)*static_cast<std::size_t>(bw)+static_cast<std::size_t>(horizontal?i0:x);
                            const auto index1=static_cast<std::size_t>(horizontal?y:i1)*static_cast<std::size_t>(bw)+static_cast<std::size_t>(horizontal?i1:x);
                            for (std::size_t ch=0;ch<3;++ch)
                                sum[ch]+=weights[k]*(input[index0][ch]+(input[index1][ch]-input[index0][ch])*f);
                        }
                        out[static_cast<std::size_t>(y)*static_cast<std::size_t>(bw)+static_cast<std::size_t>(x)]=sum;
                    }
                    return out;
                };
                const auto expected=blur(blur(extracted,true),false);
                double error=0.0, reference=0.0;
                for (std::size_t i=0;i<expected.size();++i) {
                    const float e=0.2126F*expected[i][0]+0.7152F*expected[i][1]+0.0722F*expected[i][2];
                    error+=std::abs(luma(bloom[i])-e);
                    reference+=e;
                }
                result.bloom_reference_error=static_cast<float>(error/static_cast<double>(expected.size()));
                result.bloom_reference_mean=static_cast<float>(reference/static_cast<double>(expected.size()));
            }
            std::cerr << label << " bloom_metrics exposure=" << result.actual_exposure
                << " bloom_halo_hdr=" << result.bloom_halo << " bloom_far_hdr=" << result.bloom_far
                << " day_reference_error=" << result.bloom_reference_error
                << " day_reference_mean=" << result.bloom_reference_mean << '\n';
        }
        std::cerr << label << " median_ldr=" << result.median_ldr << '\n';
        renderer.set_environment_debug(nullptr);
        return result;
    };

    const auto full_cloudy = run("full_moon partly_cloudy adapted", 0.5F, runtime::RuntimeWeatherPreset::partly_cloudy, true);
    const auto new_cloudy = run("new_moon partly_cloudy adapted", 0.0F, runtime::RuntimeWeatherPreset::partly_cloudy, true);
    const auto full_clear = run("full_moon clear adapted", 0.5F, runtime::RuntimeWeatherPreset::clear, true);
    const auto new_clear = run("new_moon clear adapted", 0.0F, runtime::RuntimeWeatherPreset::clear, true);
    run("full_moon clear fixed_exposure", 0.5F, runtime::RuntimeWeatherPreset::clear, false);
    run("full_moon partly_cloudy fixed_exposure", 0.5F, runtime::RuntimeWeatherPreset::partly_cloudy, false);
    const auto day = run("day noon clear adapted", 0.5F, runtime::RuntimeWeatherPreset::clear, true, true);
    const auto rainbow = run(
        "rainbow_witness", 0.0F, runtime::RuntimeWeatherPreset::clear,
        false, true, 15.0F, 0.0F, true
    );
    std::cerr << "rainbow witness center HDR luma=" << rainbow.center_hdr_luma
              << " chroma=" << rainbow.center_hdr_chroma
              << " display red-edge contrast=" << rainbow.rainbow_red_edge_contrast << '\n';

    std::cerr << "moonlit summary full_cloudy_cloud_hdr=" << full_cloudy.cloud_hdr_mean
        << " new_cloudy_cloud_hdr=" << new_cloudy.cloud_hdr_mean
        << " full_cloudy_near=" << full_cloudy.near_moon_hdr
        << " full_cloudy_away=" << full_cloudy.away_moon_hdr
        << " full_clear_halo=" << full_clear.halo_ldr
        << " full_clear_far=" << full_clear.far_ldr
        << " new_clear_halo=" << new_clear.halo_ldr
        << " new_clear_far=" << new_clear.far_ldr
        << " full_cloudy_halo=" << full_cloudy.halo_ldr
        << " full_cloudy_far=" << full_cloudy.far_ldr
        << " day_frame_ldr_mean=" << day.frame_ldr_mean
        << '\n';
    {
        const struct { const char* name; const Result* r; } cases[] = {
            {"full_cloudy", &full_cloudy}, {"new_cloudy", &new_cloudy},
            {"full_clear", &full_clear}, {"new_clear", &new_clear}, {"day", &day},
        };
        for (const auto& c : cases) {
            const float meter = std::max(c.r->median_hdr, 1.0e-5F);
            const float key_ratio = 0.19F / meter;
            float exposure = std::clamp(key_ratio, 0.62F, 1.72F);
            if (key_ratio > 1.72F) {
                exposure = std::min(1.72F * std::pow(key_ratio / 1.72F, 0.42F), 128.0F);
            }
            std::cerr << "moonlit pre_assert " << c.name
                << " moon_hdr=" << c.r->moon_hdr << " moon_ldr=" << c.r->moon_ldr
                << " median_hdr=" << c.r->median_hdr << " median_ldr=" << c.r->median_ldr
                << " sky_ldr_mean=" << c.r->sky_ldr_mean
                << " estimated_exposure=" << exposure
                << " cloud_hdr_mean=" << c.r->cloud_hdr_mean
                << " near_moon_hdr=" << c.r->near_moon_hdr
                << " away_moon_hdr=" << c.r->away_moon_hdr
                << " halo_ldr=" << c.r->halo_ldr << " far_ldr=" << c.r->far_ldr << '\n';
        }
    }
    require(full_clear.moon_hdr > 0.01F, "full moon disc is present in HDR");
    require(full_clear.moon_ldr > 0.25F, "full moon disc is visible after tonemapping");
    require(full_clear.moon_ldr > new_clear.moon_ldr + 0.15F, "full moon disc is brighter than the new moon");
    require(full_clear.star_ldr > 0.20F, "stars are visible after tonemapping");
    require(new_clear.star_ldr > 0.20F, "stars remain visible on a new moon");
    require(full_clear.median_ldr > 0.015F, "clear night sky background is above black after tonemapping");
    require(full_cloudy.clouds, "partly cloudy night composites volumetric clouds");
    require(full_cloudy.sky_ldr_mean > new_cloudy.sky_ldr_mean, "moonlit clouds are brighter than new-moon clouds");
    require(full_cloudy.median_ldr > 0.01F, "moonlit clouds are visible after tonemapping");
    require(full_clear.median_ldr < day.median_ldr, "night stays darker than day");
    require(full_clear.median_ldr < 0.5F * day.median_ldr, "night median LDR is well below day");
    require(full_cloudy.median_ldr < 0.5F * day.median_ldr, "cloudy night median LDR is well below day");
    require(full_cloudy.median_ldr > new_cloudy.median_ldr, "full moon night is brighter than new moon night");
    require(full_clear.median_ldr > new_clear.median_ldr, "full moon clear night is brighter than new moon");
    require(full_clear.moon_ldr > 0.25F, "moon disc is still visible at the night exposure");
    {
        // Stand-in emissive check. The witness has no geometry, so estimate the
        // night exposure from the frame's HDR median through the same meter
        // curve the shader uses, then push a synthetic 0.5 HDR emissive patch
        // through exposure and the ACES fit. It must stay below clipping.
        const float meter = std::max(full_clear.median_hdr, 1.0e-5F);
        const float key_ratio = 0.19F / meter;
        float exposure = std::clamp(key_ratio, 0.62F, 1.72F);
        if (key_ratio > 1.72F) {
            exposure = std::min(1.72F * std::pow(key_ratio / 1.72F, 0.42F), 128.0F);
        }
        const float exposed = 0.5F * exposure;
        const float mapped = std::clamp(
            (exposed * (2.51F * exposed + 0.03F)) / (exposed * (2.43F * exposed + 0.59F) + 0.14F), 0.0F, 1.0F);
        const float ldr = mapped <= 0.0031308F ? mapped * 12.92F : 1.055F * std::pow(mapped, 1.0F / 2.4F) - 0.055F;
        std::cerr << "emissive stand-in meter_hdr_median=" << meter << " exposure=" << exposure
            << " patch_hdr=0.5 patch_ldr=" << ldr << '\n';
        require(ldr < 0.999F, "synthetic 0.5 HDR emissive patch does not clip to 1.0 at night exposure");
    }
    require(full_cloudy.sky_ldr_mean < day.sky_ldr_mean, "moonlit cloudy night stays darker than day");
    require(rainbow.rainbow_red_edge_contrast > 0.015F,
        "primary rainbow has a visible display-referred red spectral edge");

    require(full_cloudy.cloud_hdr_mean > new_cloudy.cloud_hdr_mean * 1.5F + 1.0e-6F,
        "moonlit cloud radiance is clearly above the moonless cloud baseline");
    require(full_cloudy.near_moon_hdr > full_cloudy.away_moon_hdr * 1.15F,
        "cloud near the moon is brighter than cloud away from it (forward scattering)");
    require(full_clear.halo_ldr > full_clear.far_ldr * 1.08F,
        "moon halo is present on a clear full moon night");
    require(full_clear.halo_ldr - full_clear.far_ldr > new_clear.halo_ldr - new_clear.far_ldr,
        "moon halo comes from the moon, not the background");
    require(full_cloudy.halo_ldr > full_cloudy.far_ldr,
        "lunar corona is present through thin cloud on a partly cloudy full moon night");

    require(full_clear.bloom_read && full_clear.bloom_halo > full_clear.bloom_far + 1.0e-7F,
        "night bloom extracts a halo around the full moon");
    require(day.bloom_read && day.actual_exposure <= 1.72F, "daytime exposure stays in the daylight range");
    require(day.bloom_reference_mean > 0.0F, "daytime bloom reference contains highlights");
    require(day.bloom_reference_error <= day.bloom_reference_mean * 0.05F + 1.0e-5F,
        "daytime bloom matches the original raw HDR threshold and blur");

    std::filesystem::remove_all(root, error);
    std::cerr << "Zero-environment night sky witness finished\n";
    return 0;
}
