// Engine celestial sun/moon directional shadows.
// A world with no authored directional light and no environment must still
// render directional shadow cascades from the engine sun at noon and from the
// engine moon on a full-moon night.
#include <vice/render/rhi.hpp>
#include <vice/runtime/environment_debug.hpp>
#include <vice/runtime/render_quality.hpp>
#include <vice/math/math.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/runtime/weather.hpp>
#include <vice/tools/mesh_cooker.hpp>
#include <vice/world/world.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <span>
#include <vector>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>

namespace shadow_witness { int run(); }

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
    shadow_witness::run();
    std::cerr << "Celestial shadow test finished\n";
    return 0;
}

// ---------------------------------------------------------------------------
// Clear-noon shadow contrast witness.
// Ground plane plus a 1.6 m box, zero environment, no authored directional
// light, clear weather, sun at 60 degrees elevation. Reads the HDR scene and
// compares sunlit ground with the ground inside the box shadow.
namespace shadow_witness {

using vice::render::Backend;
struct Rgba { float r, g, b, a; };

std::vector<Rgba> read_texture(vice::render::Device& device, vice::render::Texture& texture) {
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
        .debug_name = "Shadow witness readback shader",
    });
    require(shader != nullptr, "shadow witness readback shader compiles");
    auto pipeline = device.create_compute_pipeline(ComputePipelineDesc{
        .compute_shader = shader.get(),
        .thread_group_size = {8U, 8U, 1U},
        .debug_name = "Shadow witness readback pipeline",
    });
    const std::size_t count = static_cast<std::size_t>(texture.width()) * texture.height();
    const std::size_t bytes = count * sizeof(Rgba);
    auto storage = device.create_buffer({
        .size = bytes,
        .usage = BufferUsage::storage | BufferUsage::copy_source,
        .memory = MemoryLocation::gpu_only,
        .debug_name = "Shadow witness readback storage",
    });
    auto readback = device.create_buffer({
        .size = bytes,
        .usage = BufferUsage::copy_destination,
        .memory = MemoryLocation::gpu_to_cpu,
        .debug_name = "Shadow witness readback buffer",
    });
    require(pipeline && storage && readback, "shadow witness readback resources allocate");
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

void cook_mesh(const std::filesystem::path& path, const char* id, const char* name,
               std::vector<vice::render::MeshVertex> vertices, std::vector<std::uint32_t> indices) {
    vice::tools::mesh_cooker::MeshSource source;
    source.name = name;
    source.stable_id = vice::world::PersistentId::parse(id)->bytes();
    source.build_virtual_geometry_proxies = false;
    source.vertices = std::move(vertices);
    source.indices = std::move(indices);
    const auto cooked = vice::tools::mesh_cooker::cook(source);
    require(cooked.success, "witness mesh cooks");
    std::string diagnostics;
    require(vice::tools::mesh_cooker::write_asset(path, cooked.bytes, &diagnostics), "witness mesh writes");
}

std::vector<vice::render::MeshVertex> box_vertices(const float hx, const float y0, const float y1, const float hz,
                                                  std::vector<std::uint32_t>& indices) {
    std::vector<vice::render::MeshVertex> v;
    const auto face = [&](std::array<float, 3> n, std::array<std::array<float, 3>, 4> p) {
        const auto base = static_cast<std::uint32_t>(v.size());
        for (const auto& q : p) {
            vice::render::MeshVertex mv;
            mv.position[0] = q[0]; mv.position[1] = q[1]; mv.position[2] = q[2];
            mv.color[0] = mv.color[1] = mv.color[2] = 0.6F;
            mv.normal[0] = n[0]; mv.normal[1] = n[1]; mv.normal[2] = n[2];
            v.push_back(mv);
        }
        for (const std::uint32_t i : {0U, 1U, 2U, 0U, 2U, 3U, 0U, 2U, 1U, 0U, 3U, 2U}) indices.push_back(base + i);
    };
    face({0, 1, 0}, {{{-hx, y1, -hz}, {-hx, y1, hz}, {hx, y1, hz}, {hx, y1, -hz}}});
    face({0, -1, 0}, {{{-hx, y0, -hz}, {hx, y0, -hz}, {hx, y0, hz}, {-hx, y0, hz}}});
    face({0, 0, 1}, {{{-hx, y0, hz}, {hx, y0, hz}, {hx, y1, hz}, {-hx, y1, hz}}});
    face({0, 0, -1}, {{{hx, y0, -hz}, {-hx, y0, -hz}, {-hx, y1, -hz}, {hx, y1, -hz}}});
    face({1, 0, 0}, {{{hx, y0, hz}, {hx, y0, -hz}, {hx, y1, -hz}, {hx, y1, hz}}});
    face({-1, 0, 0}, {{{-hx, y0, -hz}, {-hx, y0, hz}, {-hx, y1, hz}, {-hx, y1, -hz}}});
    return v;
}

struct Frame { std::vector<Rgba> hdr; std::uint32_t w = 0, h = 0; std::size_t cascades = 0; };

struct Region { double lum = 0, blue = 0; std::size_t n = 0; };

// Mean luminance and blue chromaticity of ground points projected through the camera.
Region sample_ground(const Frame& f, const vice::math::Mat4& vp,
                     const float x0, const float x1, const float z0, const float z1) {
    Region r;
    for (int i = 0; i <= 12; ++i) {
        for (int j = 0; j <= 12; ++j) {
            const float x = x0 + (x1 - x0) * static_cast<float>(i) / 12.0F;
            const float z = z0 + (z1 - z0) * static_cast<float>(j) / 12.0F;
            const float cx = vp(0, 0) * x + vp(0, 2) * z + vp(0, 3);
            const float cy = vp(1, 0) * x + vp(1, 2) * z + vp(1, 3);
            const float cw = vp(3, 0) * x + vp(3, 2) * z + vp(3, 3);
            if (cw <= 0.0F) continue;
            const float u = cx / cw * 0.5F + 0.5F;
            const float v = 0.5F - cy / cw * 0.5F;
            const int px = static_cast<int>(u * static_cast<float>(f.w));
            const int py = static_cast<int>(v * static_cast<float>(f.h));
            if (px < 0 || py < 0 || px >= static_cast<int>(f.w) || py >= static_cast<int>(f.h)) continue;
            const auto& p = f.hdr[static_cast<std::size_t>(py) * f.w + static_cast<std::size_t>(px)];
            r.lum += luma(p);
            r.blue += p.b / std::max(p.r + p.g + p.b, 1.0e-6F);
            ++r.n;
        }
    }
    if (r.n) { r.lum /= static_cast<double>(r.n); r.blue /= static_cast<double>(r.n); }
    return r;
}

int run() {
    using namespace vice;
    std::error_code error;
    const auto root = std::filesystem::temp_directory_path(error) / "vice_celestial_shadow_contrast";
    std::filesystem::remove_all(root, error);
    std::filesystem::create_directories(root / "meshes", error);
    require(!error, "contrast content root creates");
    {
        std::vector<std::uint32_t> ground_indices;
        auto ground = box_vertices(60.0F, -1.0F, 0.0F, 60.0F, ground_indices);
        cook_mesh(root / "meshes" / "ground.vmeshc", "924f9321-3503-4e00-ae6a-0000000000c1", "ground", ground, ground_indices);
        std::vector<std::uint32_t> box_indices;
        auto box = box_vertices(0.8F, 0.0F, 1.6F, 0.8F, box_indices);
        cook_mesh(root / "meshes" / "box.vmeshc", "924f9321-3503-4e00-ae6a-0000000000c2", "box", box, box_indices);
    }
    auto device = render::Device::create();
    require(device != nullptr, "native render device creates");
    constexpr std::uint32_t width = 640U;
    constexpr std::uint32_t height = 360U;

    const auto build_world = [&](const int point_lights, const bool with_box) {
        auto world = std::make_unique<world::World>();
        world::RegionDesc region;
        region.id = world::RegionId{1U};
        region.simulation_island = world::SimulationIslandId{1U};
        region.fidelity = world::RegionFidelity::full;
        region.bounds = world::RegionBounds{.min = {-500.0F, -500.0F, -500.0F}, .max = {500.0F, 500.0F, 500.0F}};
        require(world->register_region(region), "region registers");
        const auto add = [&](const char* id, world::GlobalPosition position) {
            const auto entity = world->create_entity(*world::PersistentId::parse(id));
            require(entity.has_value(), "entity creates");
            require(world->set_spatial_state(*entity, world::SpatialState{.global_position = position, .region = region.id}), "spatial");
            return *entity;
        };
        const auto camera = add("924f9321-3503-4e00-ae6a-0000000000b1", {0.0, 4.0, 9.0});
        // Pitch down about 25 degrees: forward (0, -0.42, -0.91).
        require(world->set_authored_transform(camera, world::AuthoredTransform{
            .rotation = {-0.2164396F, 0.0F, 0.0F, 0.9762960F}, .scale = {1.0F, 1.0F, 1.0F}}), "camera pitch");
        require(world->set_camera(camera, world::Camera{
            .projection = world::CameraProjection::perspective,
            .vertical_fov_radians = 1.0471975512F, .near_plane = 0.1F, .far_plane = 500.0F, .primary = true}), "camera");
        const auto place = [&](const char* id, const char* mesh, world::GlobalPosition position) {
            const auto e = add(id, position);
            static_cast<void>(world->create_resource(world::ResourceId{*world::PersistentId::parse(mesh)}));
            require(world->set_resource_reference(e, world::ResourceReference{
                .role = world::ResourceRole::render_mesh,
                .resource = world::ResourceId{*world::PersistentId::parse(mesh)}}), "mesh reference");
        };
        place("924f9321-3503-4e00-ae6a-0000000000d1", "924f9321-3503-4e00-ae6a-0000000000c1", {0.0, 0.0, 0.0});
        if (with_box) place("924f9321-3503-4e00-ae6a-0000000000d2", "924f9321-3503-4e00-ae6a-0000000000c2", {0.0, 0.0, 0.0});
        for (int i = 0; i < point_lights; ++i) {
            char id[40];
            std::snprintf(id, sizeof(id), "924f9321-3503-4e00-ae6a-0000000001%02d", i);
            const auto e = add(id, {static_cast<double>(i) - 4.0, 3.0, -6.0});
            require(world->set_light(e, world::Light{
                .type = world::LightType::point,
                .color = {1.0F, 1.0F, 1.0F},
                .intensity = 0.0F,
                .range = 20.0F,
                .enabled = true,
            }), "point light");
        }
        return world;
    };

    auto output = device->create_texture(render::TextureDesc{
        .width = width, .height = height,
        .format = render::TextureFormat::bgra8_unorm,
        .usage = render::TextureUsage::color_attachment | render::TextureUsage::sampled | render::TextureUsage::copy_source,
        .debug_name = "Shadow contrast target",
    });
    require(output != nullptr, "contrast target allocates");

    const auto render_case = [&](const char* label, world::World& world, const runtime::RuntimeLightingView lighting = runtime::RuntimeLightingView::beauty) {
        runtime::RuntimeSceneRenderer renderer;
        std::string diagnostics;
        require(renderer.initialize(*device, render::TextureFormat::bgra8_unorm, root, &diagnostics), diagnostics);
        require(renderer.resize(platform::WindowMetrics{
            .width = width, .height = height, .drawable_width = width, .drawable_height = height, .scale_factor = 1.0F,
        }, &diagnostics), diagnostics);
        require(runtime::apply_render_quality_tier(renderer, runtime::RenderQualityTier::medium, &diagnostics), diagnostics);
        auto opts = renderer.render_diagnostics();
        opts.temporal_antialiasing = false;
        renderer.set_render_diagnostics(opts);
        runtime::RuntimeEnvironmentDebugController debug;
        require(debug.set_utc_datetime(runtime::UtcDateTime{.year = 2027, .month = 1, .day = 1, .hour = 17, .minute = 0, .second = 0.0}), "noon");
        require(debug.set_sun_override(60.0F, 0.0F), "sun 60 elevation azimuth 0, shadow falls toward the camera");
        require(debug.set_weather_preset(runtime::RuntimeWeatherPreset::clear), "clear weather");
        renderer.set_environment_debug(&debug);
        renderer.set_lighting_view(lighting);
        for (int frame = 0; frame < 4; ++frame) {
            require(renderer.render_offscreen(world, *output, runtime::RenderResolution::native,
                {0.0F, 0.0F, 0.0F, 1.0F}, &diagnostics), diagnostics);
        }
        require(renderer.raw_scene_color() != nullptr, "raw HDR scene color");
        Frame f;
        f.hdr = read_texture(*device, *renderer.raw_scene_color());
        f.w = renderer.raw_scene_color()->width();
        f.h = renderer.raw_scene_color()->height();
        const auto profile = renderer.frame_profile();
        f.cascades = profile.directional_shadow_cascades_rendered + profile.directional_shadow_cascades_reused;
        std::cerr << label << " hdr=" << f.w << 'x' << f.h << " cascades=" << f.cascades << '\n';
        renderer.set_environment_debug(nullptr);
        return f;
    };

    // Sun at elevation 60, azimuth 180 (toward +Z): the 1.6 m box casts its
    // shadow toward +Z by 1.6 / tan(60) = 0.92 m. The visible footprint on the
    // ground is z in [-1.72, -0.8], x in [-0.8, 0.8]; sample its inner part.
    struct Result { double shadow = 0, lit_same = 0, lit_beside = 0, ratio = 0, shadow_blue = 0, lit_blue = 0; std::size_t cascades = 0; };
    const auto compare = [&](const char* label, const int point_lights) {
        auto with_box = build_world(point_lights, true);
        auto no_box = build_world(point_lights, false);
        const auto view = runtime::primary_camera_view(*with_box, static_cast<float>(width) / static_cast<float>(height));
        require(view.has_value(), "camera view resolves");
        std::cerr << label << " camera forward " << view->forward.x << ' ' << view->forward.y << ' ' << view->forward.z << '\n';
        require(view->forward.y < -0.2F && view->forward.z < -0.5F, "camera looks down toward the box");
        const auto shadowed = render_case((std::string(label) + " with_box").c_str(), *with_box);
        const auto reference = render_case((std::string(label) + " no_box").c_str(), *no_box);
        const auto& vp = view->view_projection;
        const auto shadow = sample_ground(shadowed, vp, -0.5F, 0.5F, 1.0F, 1.55F);
        const auto same = sample_ground(reference, vp, -0.5F, 0.5F, 1.0F, 1.55F);
        const auto beside = sample_ground(shadowed, vp, 2.5F, 3.5F, 1.0F, 1.55F);
        Result r;
        r.shadow = shadow.lum;
        r.lit_same = same.lum;
        r.lit_beside = beside.lum;
        r.ratio = r.shadow > 1.0e-6 ? r.lit_same / r.shadow : 0.0;
        r.shadow_blue = shadow.blue;
        r.lit_blue = same.blue;
        r.cascades = shadowed.cascades;
        std::cerr << label << " footprint_samples=" << shadow.n
            << " shadowed=" << r.shadow << " lit_same_pixels_no_box=" << r.lit_same
            << " lit_beside_shadow=" << r.lit_beside
            << " ratio=" << r.ratio
            << " ratio_beside=" << (r.shadow > 1.0e-6 ? r.lit_beside / r.shadow : 0.0)
            << " shadow_blue=" << r.shadow_blue << " lit_blue=" << r.lit_blue
            << " cascades=" << r.cascades << '\n';
        require(shadow.n > 50U, "shadow footprint projects into the frame");
        if (point_lights == 0) {
            using LV = runtime::RuntimeLightingView;
            const std::pair<const char*, LV> views[] = {{"visibility", LV::directional_visibility}, {"direct_diffuse", LV::direct_diffuse},
                {"diffuse_environment", LV::diffuse_environment}, {"indirect", LV::indirect_diffuse}, {"ao", LV::ambient_occlusion}};
            for (const auto& [name, lv] : views) {
                const auto dbg = render_case((std::string(label) + " " + name).c_str(), *with_box, lv);
                const auto in_shadow = sample_ground(dbg, vp, -0.5F, 0.5F, 1.0F, 1.55F);
                const auto lit = sample_ground(dbg, vp, 2.5F, 3.5F, 1.0F, 1.55F);
                std::cerr << label << " debug " << name << " shadow_region=" << in_shadow.lum << " lit_region=" << lit.lum
                    << " shadow_blue=" << in_shadow.blue << " lit_blue=" << lit.blue << '\n';
                if (lv == LV::directional_visibility) {
                    // Per-sample map over the footprint and its surroundings (x across, z down the page).
                    for (int j = 0; j <= 16; ++j) {
                        std::cerr << label << " vis row z=" << (-0.6F + 3.2F * static_cast<float>(j) / 16.0F) << " :";
                        for (int i = 0; i <= 24; ++i) {
                            const auto one = sample_ground(dbg, vp, -2.4F + 4.8F * static_cast<float>(i) / 24.0F,
                                -2.4F + 4.8F * static_cast<float>(i) / 24.0F,
                                -0.6F + 3.2F * static_cast<float>(j) / 16.0F, -0.6F + 3.2F * static_cast<float>(j) / 16.0F);
                            char buf[16];
                            std::snprintf(buf, sizeof(buf), " %.2f", one.lum);
                            std::cerr << buf;
                        }
                        std::cerr << '\n';
                    }
                }
            }
        }
        return r;
    };

    const auto noon = compare("clear_noon", 0);
    require(noon.cascades > 0U, "celestial sun renders shadow cascades");
    require(noon.ratio >= 3.0, "clear noon lit:shadowed ground is at least 3:1");
    require(noon.shadow_blue > noon.lit_blue, "shadowed ground is bluer than sunlit ground");

    const auto eight = compare("clear_noon_8_point_lights", 8);
    require(eight.ratio >= 3.0, "with 8 point lights the celestial sun still lights and shadows the scene (lit:shadow >= 3:1)");
    require(eight.lit_same > noon.lit_same * 0.8 && eight.lit_same < noon.lit_same * 1.25, "8 zero-intensity point lights keep the sunlit ground brightness");
    std::filesystem::remove_all(root, error);
    return 0;
}

} // namespace shadow_witness
