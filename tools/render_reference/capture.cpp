#include <vice/runtime/runtime.hpp>
#include <vice/runtime/scene.hpp>

#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/resource.h>
#include <vector>

namespace {

using namespace vice;
namespace fs = std::filesystem;

void require(bool success, std::string_view message) {
    if (!success) throw std::runtime_error(std::string{message});
}

template <typename T>
T number(std::string_view text) {
    T value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    require(error == std::errc{} && end == text.data() + text.size(), "Invalid numeric argument");
    return value;
}

float decimal(std::string_view text) {
    std::istringstream stream{std::string{text}};
    stream.imbue(std::locale::classic());
    float value{};
    require((stream >> std::noskipws >> value) && stream.peek() == std::char_traits<char>::eof() &&
        std::isfinite(value), "Invalid decimal argument");
    return value;
}

void write_image(render::Texture* texture, const fs::path& path, bool hdr) {
    require(texture != nullptr, "Missing render target");
    std::vector<std::byte> pixels(static_cast<std::size_t>(texture->width()) *
        texture->height() * (hdr ? 8U : 4U));
    require(texture->read_2d(pixels), "Texture readback failed");
    std::ofstream output{path, std::ios::binary};
    if (hdr) {
        output << texture->width() << ' ' << texture->height() << " 0\n";
        output.write(reinterpret_cast<const char*>(pixels.data()),
                     static_cast<std::streamsize>(pixels.size()));
    } else {
        output << "P6\n" << texture->width() << ' ' << texture->height() << "\n255\n";
        for (std::size_t i = 0; i < pixels.size(); i += 4U) {
            output.write(reinterpret_cast<const char*>(pixels.data() + i), 3);
        }
    }
    output.close();
    require(output.good(), "Could not write " + path.string());
}

int capture(char** argv, bool timing_only) {
    const fs::path directory{argv[3]};
    require(fs::is_directory(directory) && fs::is_empty(directory), "Use an empty output directory");
    const auto width = number<std::uint32_t>(argv[4]);
    const auto height = number<std::uint32_t>(argv[5]);
    const auto warmup = number<unsigned>(argv[6]);
    const auto count = number<unsigned>(argv[7]);
    const auto step = decimal(argv[8]);
    const auto exposure = decimal(argv[9]);
    const auto view = number<unsigned>(argv[10]);
    require(width > 0U && height > 0U && width <= 4096U && height <= 4096U &&
        warmup <= 10000U && count > 0U && count <= 10000U &&
        view <= static_cast<unsigned>(runtime::RuntimeLightingView::specular_environment),
        "Capture settings out of range");

    auto loaded = runtime::load_project({.manifest = argv[1], .cooked_cache_root = argv[2]});
    require(loaded.project.has_value(), loaded.diagnostics);
    auto& world = *loaded.project->world;
    const auto camera = world.primary_camera();
    require(camera.has_value(), "Project has no primary camera");
    const auto base_pose = world.spatial_state(*camera);
    require(base_pose.has_value(), "Camera has no spatial state");

    auto device = render::Device::create();
    require(device != nullptr && device->backend() == render::Backend::metal,
        "Native capture requires Metal");
    auto target = device->create_texture({
        .width = width,
        .height = height,
        .format = render::TextureFormat::rgba8_unorm,
        .usage = render::TextureUsage::color_attachment | render::TextureUsage::copy_source,
        .debug_name = "VICE reference display",
    });
    require(target != nullptr, "Could not allocate the display target");
    runtime::RuntimeSceneRenderer renderer;
    std::string diagnostics;
    if (!renderer.initialize(*device, target->format(), loaded.project->cooked_content_root, &diagnostics) ||
        !renderer.set_exposure(exposure, &diagnostics) ||
        !renderer.set_vignette(0.0F, &diagnostics) ||
        !renderer.set_bloom(1.0F, 0.5F, 0.0F, &diagnostics)) {
        throw std::runtime_error(diagnostics);
    }

    const auto draw = [&] {
        if (!renderer.render_offscreen(world, *target, {0, 0, 0, 1}, &diagnostics)) {
            throw std::runtime_error(diagnostics);
        }
    };
    for (unsigned i = 0; i < warmup; ++i) draw();
    renderer.set_lighting_view(static_cast<runtime::RuntimeLightingView>(view));
    std::ofstream stats{directory / "frames.csv"};
    stats << "frame,render_ms,metal_allocated_bytes,process_peak_rss_bytes,shadow_ray,gi_active,gi_fallback\n";
    for (unsigned i = 0; i < count; ++i) {
        auto pose = *base_pose;
        pose.global_position.x += step * static_cast<float>(i);
        require(world.set_spatial_state(*camera, pose), "Could not set the capture camera pose");
        const auto start = std::chrono::steady_clock::now();
        draw();
        const auto elapsed = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        rusage usage{};
        require(getrusage(RUSAGE_SELF, &usage) == 0, "Could not measure process memory");
        const auto shadow = renderer.directional_shadow_telemetry();
        const auto gi = runtime::runtime_ray_diffuse_gi_telemetry(renderer);
        stats << i << ',' << elapsed << ',' << device->allocated_memory_bytes() << ',' <<
            usage.ru_maxrss << ',' << (shadow.active_path == runtime::RuntimeDirectionalShadowPath::ray_traced)
            << ',' << gi.active << ',' << static_cast<unsigned>(gi.fallback_reason) << '\n';
        if (timing_only) continue;
        const auto prefix = std::to_string(i);
        write_image(renderer.raw_scene_color(), directory / (prefix + "-raw.rgba16f"), true);
        if (view == 0U) {
            write_image(renderer.resolved_scene_color(), directory / (prefix + "-resolved.rgba16f"), true);
            write_image(target.get(), directory / (prefix + "-display.ppm"), false);
        }
    }
    stats.close();
    require(stats.good(), "Could not write capture telemetry");
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const bool timing_only = argc == 12 && std::string_view{argv[11]} == "--timing-only";
    if (argc != 11 && !timing_only) {
        std::cerr << "Usage: vice_render_reference PROJECT CACHE OUTPUT WIDTH HEIGHT WARMUP FRAMES CAMERA_X_STEP EXPOSURE VIEW [--timing-only]\n";
        return 2;
    }
    try {
        return capture(argv, timing_only);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
