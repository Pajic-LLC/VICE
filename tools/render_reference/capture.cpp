#include "final_frame_capture.hpp"

#include <vice/runtime/gameplay_clock.hpp>
#include <vice/runtime/runtime.hpp>
#include <vice/runtime/environment_debug.hpp>
#if defined(VICE_REFERENCE_GAMEPLAY)
#include <vice/jobs/jobs.hpp>
#include <vice/presentation/system.hpp>
#include <vice/rigid_body/authored_simulation.hpp>
#include <vice/runtime/module_loader.hpp>
#endif
#include <vice/runtime/scene.hpp>
#include <vice/runtime/planetary_terrain_benchmark.hpp>
#include <vice/world/snapshot_file.hpp>

#include <algorithm>
#include <charconv>
#include <iomanip>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <locale>
#include <numbers>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <sys/resource.h>
#endif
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

std::uint64_t process_peak_rss_bytes() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    require(GetProcessMemoryInfo(
        GetCurrentProcess(),
        reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
        sizeof(counters)
    ) != 0, "Could not measure process peak working set");
    return static_cast<std::uint64_t>(counters.PeakWorkingSetSize);
#elif defined(__APPLE__)
    rusage usage{};
    require(getrusage(RUSAGE_SELF, &usage) == 0, "Could not measure process memory");
    return static_cast<std::uint64_t>(usage.ru_maxrss);
#else
    return 0U;
#endif
}

struct FixedCamera {
    world::GlobalPosition position;
    world::AuthoredRotation rotation;
    world::Camera lens;
};

FixedCamera parse_camera(const std::string& value) {
    std::istringstream input{value};
    input.imbue(std::locale::classic());
    FixedCamera pose{};
    auto& [x, y, z] = pose.position;
    auto& [qx, qy, qz, qw] = pose.rotation;
    float degrees = 0.0F;
    std::string extra;
    require(static_cast<bool>(input >> x >> y >> z >> qx >> qy >> qz >> qw >>
                              degrees >> pose.lens.near_plane >> pose.lens.far_plane) &&
            !(input >> extra) && world::finite(pose.position) && world::finite(pose.rotation),
            "VICE_REFERENCE_FIXED_CAMERA requires x y z qx qy qz qw vertical_fov_degrees near far");
    pose.lens.vertical_fov_radians = degrees * (std::numbers::pi_v<float> / 180.0F);
    require(world::valid(pose.lens), "VICE_REFERENCE_FIXED_CAMERA has invalid lens settings");
    const auto length_squared = qx*qx + qy*qy + qz*qz + qw*qw;
    require(std::abs(length_squared - 1.0F) <= 0.0001F,
            "VICE_REFERENCE_FIXED_CAMERA requires a unit quaternion");
    return pose;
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
        std::vector<std::byte> rgb(pixels.size()/4U*3U);
        for (std::size_t i = 0, j = 0; i < pixels.size(); i += 4U, j += 3U) {
            std::copy_n(pixels.data()+i,3U,rgb.data()+j);
        }
        output.write(reinterpret_cast<const char*>(rgb.data()),
                     static_cast<std::streamsize>(rgb.size()));
    }
    output.close();
    require(output.good(), "Could not write " + path.string());
}

#if defined(VICE_REFERENCE_GAMEPLAY)
struct InputSample {
    unsigned tick = 0;
    platform::Event event;
};

std::vector<InputSample> read_input_tape(const fs::path& path) {
    std::ifstream stream{path};
    require(stream.good(), "Could not open gameplay input tape");
    std::vector<InputSample> inputs;
    std::string line;
    while (std::getline(stream, line)) {
        if (line.empty() || line.starts_with('#')) continue;
        std::istringstream tokens{line};
        tokens.imbue(std::locale::classic());
        unsigned tick{};
        std::string type;
        require(static_cast<bool>(tokens >> tick >> type), "Invalid gameplay input row");
        require(inputs.empty() || tick >= inputs.back().tick, "Gameplay inputs must be ordered by tick");
        if (type == "mouse") {
            double x{}, y{};
            require(static_cast<bool>(tokens >> x >> y) && std::isfinite(x) && std::isfinite(y),
                "Invalid mouse input");
            inputs.push_back({tick, platform::Event{platform::MouseMoveEvent{.delta_x = x, .delta_y = y}}});
        } else {
            unsigned key{}, pressed{};
            require(type == "key" && static_cast<bool>(tokens >> key >> pressed) && pressed <= 1U &&
                key > 0U && key <= static_cast<unsigned>(platform::Key::f12), "Invalid keyboard input");
            inputs.push_back({tick, platform::Event{platform::KeyEvent{
                .key = static_cast<platform::Key>(key), .pressed = pressed != 0U,
            }}});
        }
        std::string extra;
        require(!(tokens >> extra), "Unexpected fields in gameplay input row");
    }
    return inputs;
}

class GameplayCapture {
public:
    GameplayCapture(runtime::LoadedProject& project, const fs::path& path, unsigned ticks_per_frame)
        : world_{*project.world}, input_{read_input_tape(path)},
          ticks_per_frame_{ticks_per_frame},
          module_{runtime::load_game_module(runtime::game_module_path(
              project.manifest_path.parent_path(), project.manifest.game_target))} {
        require(module_.module != nullptr, module_.diagnostics);
        require(runtime::reset_project_physics(world_, project.cooked_content_root, jobs_, physics_, diagnostics_), diagnostics_);
        require(presentation_.reset(world_, project.cooked_content_root, &diagnostics_), diagnostics_);
        lifecycle_ = std::make_unique<runtime::GameModuleLifecycle>(*module_.module,
            runtime::GameContext{project.manifest, world_, &physics_, &presentation_});
        require(lifecycle_->start(), "Game module rejected capture startup");
    }

    void advance(render::Color& color) {
        advance_until(tick_+ticks_per_frame_,color,nullptr);
    }

    void advance_until(unsigned end, render::Color& color, std::ofstream* audio) {
        constexpr double timestep = runtime::GameplayClock::seconds_per_tick;
        for (; tick_ < end; ++tick_) {
            while (next_ < input_.size() && input_[next_].tick == tick_) {
                lifecycle_->event(input_[next_++].event);
            }
            require(world_.advance_world_clock(timestep), "Could not advance game world");
            lifecycle_->update(timestep);
            require(physics_.step(&diagnostics_), diagnostics_);
            if (audio) {
                const auto samples = presentation_.render_audio(400U);
                require(samples.size()==800U, "Runtime stereo mixer did not supply a full audio block");
                audio->write(reinterpret_cast<const char*>(samples.data()),
                             static_cast<std::streamsize>(samples.size()*sizeof(float)));
            }
            require(presentation_.advance(timestep, &diagnostics_), diagnostics_);
        }
        lifecycle_->frame(color);
    }

private:
    world::World& world_;
    std::vector<InputSample> input_;
    unsigned ticks_per_frame_;
    unsigned tick_ = 0;
    std::size_t next_ = 0;
    std::string diagnostics_;
    jobs::Scheduler jobs_{jobs::SchedulerConfig{.worker_count = 1}};
    rigid_body::AuthoredSimulation physics_;
    presentation::System presentation_;
    runtime::GameModuleLoadResult module_;
    std::unique_ptr<runtime::GameModuleLifecycle> lifecycle_;
};
#endif

int capture(char** argv, bool timing_only, bool gameplay) {
    const fs::path directory{argv[3]};
    require(fs::is_directory(directory) && fs::is_empty(directory), "Use an empty output directory");
    const auto width = number<std::uint32_t>(argv[4]);
    const auto height = number<std::uint32_t>(argv[5]);
    const auto warmup = number<unsigned>(argv[6]);
    const auto count = number<unsigned>(argv[7]);
    const auto step = decimal(argv[8]);
    const auto exposure = decimal(argv[9]);
    // A camera list amortizes loading a large scene across inspection cuts.
    // One line per output frame, including any desired settling frames.
    std::vector<FixedCamera> inspection;
    std::optional<FixedCamera> fixed_camera;
    if (const auto* value = std::getenv("VICE_REFERENCE_FIXED_CAMERA"))
        fixed_camera = parse_camera(value);
    if (const auto* file = std::getenv("VICE_REFERENCE_CAMERA_LIST")) {
        require(!fixed_camera && count > 0,
                "A camera list requires frames and no fixed camera override");
        std::ifstream input{file};
        require(input.good(), "Cannot open reference camera list");
        for (std::string line; std::getline(input, line);) {
            require(inspection.size() < count, "Too many reference camera rows");
            inspection.push_back(parse_camera(line));
        }
        require(input.eof() && inspection.size() == count, "Reference camera count mismatch");
        fixed_camera = inspection.front();
    }
    require(!fixed_camera || (gameplay && step == 0.0F && exposure > 0.0F &&
            std::getenv("VICE_REFERENCE_REALTIME_SECONDS") == nullptr),
            "Fixed reference camera requires fixed-tick gameplay, zero camera step and positive exposure");

    const auto view = number<unsigned>(argv[10]);
    require(width > 0U && height > 0U && width <= 4096U && height <= 4096U &&
        warmup <= 10000U && count > 0U && count <= 10000U &&
        view <= static_cast<unsigned>(runtime::RuntimeLightingView::ray_reflection_radiance),
        "Capture settings out of range");

    const char* final_setting = std::getenv("VICE_REFERENCE_FINAL_FRAME");
    const bool final_frame_only = final_setting != nullptr;
    require(!final_frame_only ||
        reference::valid_final_frame_request(final_setting, gameplay, fixed_camera.has_value() && inspection.empty(),
            timing_only, count, std::getenv("VICE_REFERENCE_REALTIME_SECONDS") != nullptr),
        "VICE_REFERENCE_FINAL_FRAME=1 requires image capture with one fixed camera (no camera list), fixed ticks and at least two frames");

    auto loaded = runtime::load_project({.manifest = argv[1], .cooked_cache_root = argv[2]});
    require(loaded.project.has_value(), loaded.diagnostics);
    auto& world = *loaded.project->world;
    const auto camera = world.primary_camera();
    require(camera.has_value(), "Project has no primary camera");
    const auto base_pose = world.spatial_state(*camera);
    require(base_pose.has_value(), "Camera has no spatial state");

    const char* probe_object = std::getenv("VICE_REFERENCE_MASK_PROBE_OBJECT");
    const auto object_id = probe_object ? world::PersistentId::parse(probe_object)
                                     : std::optional<world::PersistentId>{};
    const auto object = object_id ? world.find(*object_id) : std::optional<world::EntityId>{};
    const auto object_pose = object ? world.spatial_state(*object) : std::optional<world::SpatialState>{};
    require(!probe_object || object_pose.has_value(), "Invalid probe object");
    auto device = render::Device::create();
    require(device != nullptr, "Could not create a native render device");
#if defined(_WIN32)
    require(device->backend() == render::Backend::direct3d12,
        "Windows reference capture requires the Direct3D 12 backend");
#elif defined(__APPLE__)
    require(device->backend() == render::Backend::metal,
        "macOS reference capture requires the Metal backend");
#else
    throw std::runtime_error("Reference capture is supported only on macOS Metal and Windows Direct3D 12");
#endif
    auto target = device->create_texture({
        .width = width,
        .height = height,
        .format = render::TextureFormat::rgba8_unorm,
        .usage = render::TextureUsage::color_attachment | render::TextureUsage::copy_source,
        .debug_name = "VICE reference display",
    });
    require(target != nullptr, "Could not allocate the display target");
    runtime::RuntimeSceneRenderer renderer;
    if (std::getenv("VICE_METAL_PASS_PROFILE") != nullptr) renderer.enable_visibility_profile();
    const bool profile_legacy_forward = std::getenv("VICE_LEGACY_FORWARD_PROFILE") != nullptr;
    if (profile_legacy_forward) renderer.enable_legacy_forward_profile();
    std::string diagnostics;
    runtime::ApplicationConfig presentation;
    presentation.exposure = exposure;
    presentation.adapt_exposure = gameplay && !fixed_camera;
    const char* profile = std::getenv("VICE_GAMEPLAY_RENDER_PROFILE");
    if (profile) {
        const auto selected = runtime::parse_review_profile(profile);
        require(selected.has_value(), "Invalid VICE gameplay rendering profile");
        presentation.review_profile = *selected;
        presentation.review_profile_explicit = true;
    }
    if (const char* tier = std::getenv("VICE_GAMEPLAY_QUALITY_TIER")) {
        const auto selected = runtime::parse_render_quality_tier(tier);
        require(selected.has_value(), "Invalid VICE gameplay quality tier");
        presentation.quality_tier = *selected;
    } else if (!gameplay) {
        // Lighting reference captures keep the historical full-fidelity defaults.
        presentation.quality_tier = runtime::RenderQualityTier::ultra;
        presentation.review_profile_explicit = true;
    }
    if (!renderer.initialize(*device, target->format(), loaded.project->cooked_content_root, &diagnostics) ||
        !runtime::configure_gameplay_renderer(renderer, presentation, &diagnostics)) {
        throw std::runtime_error(diagnostics);
    }
    runtime::RuntimeAstronomySettings base_astronomy{};
    if (loaded.project->manifest.astronomy) {
        base_astronomy.epoch_unix_seconds = loaded.project->manifest.astronomy->epoch_unix_seconds;
        base_astronomy.observer_latitude_degrees = loaded.project->manifest.astronomy->observer_latitude_degrees;
        base_astronomy.observer_longitude_degrees = loaded.project->manifest.astronomy->observer_longitude_degrees;
        base_astronomy.planetary_radius_m = loaded.project->manifest.astronomy->planetary_radius_m;
        base_astronomy.atmospheric_scale_height_m = loaded.project->manifest.astronomy->atmospheric_scale_height_m;
        base_astronomy.rotation_period_seconds = loaded.project->manifest.astronomy->rotation_period_seconds;
        base_astronomy.axial_tilt_degrees = loaded.project->manifest.astronomy->axial_tilt_degrees;
        base_astronomy.prime_meridian_degrees_at_j2000 = loaded.project->manifest.astronomy->prime_meridian_degrees_at_j2000;
        require(renderer.set_astronomy_settings(base_astronomy, &diagnostics), diagnostics);
    }
    runtime::RuntimeEnvironmentDebugController env_debug{base_astronomy};
    bool env_debug_active = false;
    if constexpr (runtime::runtime_environment_debug_compiled) {
        std::string env_diag;
        env_debug_active = env_debug.load_from_environment(base_astronomy, &env_diag);
        require(env_diag.empty(), env_diag);
        if (env_debug_active) {
            renderer.set_environment_debug(&env_debug);
        }
    }
    runtime::PlanetaryTerrainBenchmarkScene planetary_benchmark;
    if (runtime::is_planetary_terrain_benchmark_project(loaded.project->manifest) &&
        !planetary_benchmark.initialize(*device, renderer, &diagnostics)) {
        throw std::runtime_error("Could not initialize planetary terrain benchmark: " + diagnostics);
    }
    // Static radiometric fixtures calibrate against a display transform with no
    // post effects. Gameplay evidence retains the native player's defaults.
    if (!gameplay && (!renderer.set_vignette(0.0F, &diagnostics) ||
        !renderer.set_bloom(1.0F, 0.5F, 0.0F, &diagnostics))) {
        throw std::runtime_error(diagnostics);
    }

    if (gameplay) std::cout << "VICE gameplay capture contract: 2\n";
    if (fixed_camera) std::cout << "VICE fixed camera and exposure contract: 2\n";
    std::cout << "Presentation profile: " << runtime::review_profile_name(presentation.review_profile) << '\n';
    if (std::getenv("VICE_REFERENCE_GI_INTERLEAVE") != nullptr) {
        auto gi = renderer.ray_diffuse_gi_settings();
        gi.interleaved_sampling = true;
        require(renderer.set_ray_diffuse_gi_settings(gi, &diagnostics), diagnostics);
    }
    if (const char* effects = std::getenv("VICE_REFERENCE_DISABLE")) {
        auto options = renderer.render_diagnostics();
        auto gi = renderer.ray_diffuse_gi_settings();
        std::string_view list{effects};
        while (!list.empty()) {
            const auto comma = list.find(',');
            const auto effect = list.substr(0, comma);
            if (effect == "reflections") options.ray_reflections = false;
            else if (effect == "reflection-history") options.reflection_hit_history = false;
            else if (effect == "ao") {
                options.ray_ambient_occlusion = false;
                options.screen_space_ambient_occlusion = false;
            }
            else if (effect == "taa") options.temporal_antialiasing = false;
            else if (effect == "reactive-transparency") options.reactive_transparency = false;
            else if (effect == "local-probes") options.local_reflection_probes = false;
            else if (effect == "point-shadow-cache") options.point_shadow_cache = false;
            else if (effect == "blending") options.blended_surfaces = false;
            else if (effect == "ssr") options.screen_space_reflections = false;
            else if (effect == "gi") gi.enabled = false;
            else if (effect == "gi-history") gi.temporal_history_weight = 0.0F;
            else if (effect == "ray-shadows")
                renderer.set_directional_shadow_mode(runtime::RuntimeDirectionalShadowMode::cascaded);
            else throw std::runtime_error("Unknown reference isolation setting: " + std::string{effect});
            if (comma == std::string_view::npos) break;
            list.remove_prefix(comma + 1);
        }
        renderer.set_render_diagnostics(options);
        require(renderer.set_ray_diffuse_gi_settings(gi, &diagnostics), diagnostics);
    }

    render::Color clear_color = gameplay ? presentation.clear_color : render::Color{0, 0, 0, 1};
#if defined(VICE_REFERENCE_GAMEPLAY)
    std::unique_ptr<GameplayCapture> game;
    if (gameplay) {
        const auto ticks_per_frame = number<unsigned>(argv[13]);
        require(ticks_per_frame > 0 && ticks_per_frame <= 120U, "Ticks per frame must be in [1,120]");
        game = std::make_unique<GameplayCapture>(*loaded.project, argv[12], ticks_per_frame);
    }
#else
    require(!gameplay, "This VICE build has no authored gameplay physics");
#endif
    const auto draw = [&] {
        const auto render_scene = [&] {
            if (planetary_benchmark.active() &&
                !planetary_benchmark.update(world, height, &diagnostics)) {
                throw std::runtime_error(diagnostics);
            }
            require(renderer.render_offscreen(world, *target, clear_color, &diagnostics), diagnostics);
        };
        if (!fixed_camera) {
            render_scene();
            return;
        }
        const auto previous_pose = world.spatial_state(*camera);
        const auto previous_transform = world.authored_transform(*camera);
        const auto previous_lens = world.camera(*camera);
        require(previous_pose.has_value() && previous_transform.has_value() && previous_lens.has_value(),
                "Fixed reference requires an authored gameplay camera transform");
        auto pose = *previous_pose;
        pose.global_position = fixed_camera->position;
        auto transform = *previous_transform;
        transform.rotation = fixed_camera->rotation;
        auto lens = fixed_camera->lens;
        lens.primary = previous_lens->primary;
        require(world.set_spatial_state(*camera, pose) &&
                world.set_authored_transform(*camera, transform) &&
                world.set_camera(*camera, lens), "Could not set fixed capture camera");
        bool rendered = false;
        try {
            render_scene();
            rendered = true;
        } catch (...) {
            (void)world.set_spatial_state(*camera, *previous_pose);
            (void)world.set_authored_transform(*camera, *previous_transform);
            (void)world.set_camera(*camera, *previous_lens);
            throw;
        }
        require(world.set_spatial_state(*camera, *previous_pose) &&
                world.set_authored_transform(*camera, *previous_transform) &&
                world.set_camera(*camera, *previous_lens), "Could not restore gameplay camera");
        if (!rendered) throw std::runtime_error(diagnostics);
    };
    for (unsigned i = 0; i < warmup; ++i) draw();
    const auto lighting_view = static_cast<runtime::RuntimeLightingView>(view);
    if (!final_frame_only) {
        renderer.set_lighting_view(lighting_view);
    } else {
        std::cout << "VICE final frame capture contract: 1; frame=" << count - 1U
                  << "; view=" << view << "; exposure=" << exposure << '\n';
    }
    std::ofstream stats{directory / "frames.csv"};
    std::ofstream legacy_stats;
    if (profile_legacy_forward) {
        legacy_stats.open(directory / "legacy-forward.csv");
        require(legacy_stats.good(), "Could not open the legacy forward profile");
        legacy_stats << "frame,mesh,material,material_version,index_count,masked,starts_masked_run\n";
    }
    stats << "frame,render_ms,metal_allocated_bytes,device_allocated_bytes,process_peak_rss_bytes,shadow_ray,gi_active,gi_fallback,"
        "residency_ms,prepare_ms,encode_ms,submit_ms,gpu_ms,"
        "geometry_bytes,texture_bytes,geometry_resources,texture_resources,ray_scene_bytes,ray_instances,game_update_ms,camera_x,camera_y,camera_z,world_ticks,"
        "resident_instances,virtual_instances,cluster_candidates,legacy_color_draws,hiz_used,frustum_survivors,hiz_survivors,"
        "blas_builds,blas_refits,tlas_builds,tlas_refits,tlas_reuses,"
        "resident_objects,frustum_objects,hiz_objects,shadow_cascades_rendered,shadow_cascades_reused,point_faces_rendered,point_faces_reused,"
        "camera_qx,camera_qy,camera_qz,camera_qw,camera_sky,presentation_profile,"
        "effective_quality_tier,ssr_enabled,ssgi_enabled,volumetric_clouds,"
        "weather_source,weather_regime,weather_cloud_coverage,weather_precip_mm_h,weather_turbidity,"
        "weather_temp_c,weather_humidity,weather_pressure_hpa,weather_wind_m_s,weather_visibility_m,weather_wetness\n";
    const char* realtime_setting = std::getenv("VICE_REFERENCE_REALTIME_SECONDS");
    const unsigned seconds = realtime_setting ? number<unsigned>(realtime_setting) : 0U;
    require(!realtime_setting || (gameplay && !timing_only && seconds>=1U && seconds<=120U),
            "Real-time capture requires gameplay and a duration in [1,120]");
    std::ofstream audio, timing;
    if (seconds) {
        audio.open(directory/"audio.f32le", std::ios::binary);
        timing.open(directory/"capture-time.csv");
        require(audio.good() && timing.good(),"Could not open the real-time capture tracks");
        timing << "frame,seconds,tick\n" << std::fixed << std::setprecision(6);
    }
#if defined(VICE_REFERENCE_GAMEPLAY)
    const auto origin = std::chrono::steady_clock::now();
#endif
    for (unsigned i = 0; i < count; ++i) {
        const auto update_start = std::chrono::steady_clock::now();
#if defined(VICE_REFERENCE_GAMEPLAY)
        if (game && seconds) {
            const double clock = std::chrono::duration<double>(update_start-origin).count();
            const auto tick = std::min(seconds*120U, static_cast<unsigned>(clock*120.0));
            game->advance_until(tick,clear_color,&audio);
            if (tick == seconds*120U) break;
            timing << i << ',' << clock << ',' << tick << '\n';
        } else if (game) {
            game->advance(clear_color);
        }
#endif
        if (object && i >= 3 && i <= 5 && !gameplay) {
            auto pose = *object_pose;
            pose.global_position.x += i < 5 ? 0.65F : 0.0F;
            require(world.set_spatial_state(*object, pose), "Could not move probe object");
        }
        if (!gameplay) {
            auto pose = *base_pose;
            pose.global_position.x += step * static_cast<float>(i);
            require(world.set_spatial_state(*camera, pose), "Could not set the capture camera pose");
        }
        if (!inspection.empty()) fixed_camera = inspection.at(i);
        const auto final = reference::final_frame_capture(i, count, view == 0U);
        if (final_frame_only && final.select_diagnostic_view)
            renderer.set_lighting_view(lighting_view);
        if (env_debug_active && i > 0U) {
            env_debug.advance(1.0 / 60.0);
        }
        const auto start = std::chrono::steady_clock::now();
        draw();
        const auto elapsed = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        const auto peak_rss_bytes = process_peak_rss_bytes();
        const auto device_allocated_bytes = device->allocated_memory_bytes();
        const auto shadow = renderer.directional_shadow_telemetry();
        const auto gi = runtime::runtime_ray_diffuse_gi_telemetry(renderer);
        const auto profile = renderer.frame_profile();
        const auto ray_scene = renderer.ray_tracing_telemetry();
        stats << i << ',' << elapsed << ',' << device_allocated_bytes << ',' << device_allocated_bytes << ',' <<
            peak_rss_bytes << ',' << (shadow.active_path == runtime::RuntimeDirectionalShadowPath::ray_traced)
            << ',' << gi.active << ',' << static_cast<unsigned>(gi.fallback_reason)
            << ',' << profile.residency_seconds * 1000 << ',' << profile.prepare_seconds * 1000
            << ',' << profile.encode_seconds * 1000 << ',' << profile.submit_seconds * 1000
            << ',' << profile.gpu_seconds * 1000 << ',' << profile.geometry_bytes
            << ',' << profile.texture_bytes << ',' << profile.geometry_resources
            << ',' << profile.texture_resources << ',' << ray_scene.total_bytes
            << ',' << ray_scene.tlas_instance_count
            << ',' << std::chrono::duration<double, std::milli>(start - update_start).count();
        const auto pose = world.spatial_state(*camera);
        require(pose.has_value(), "Gameplay camera lost its spatial state");
        const auto [x, y, z] = fixed_camera ? fixed_camera->position : pose->global_position;
        const auto counter = [](const auto value) {
            return value ? std::to_string(*value) : std::string{};
        };
        const auto& ray = ray_scene.last_successful_execution;
        const auto rotation = fixed_camera ? fixed_camera->rotation :
            world.authored_transform(*camera).value_or(world::AuthoredTransform{}).rotation;
        const auto sky = world.resource_reference(*camera, world::ResourceRole::sky_environment);
        stats << ',' << x << ',' << y << ',' << z << ',' << world.world_clock().ticks
            << ',' << profile.resident_instances << ',' << profile.virtual_instances
            << ',' << profile.cluster_candidates << ',' << profile.legacy_color_draws
            << ',' << profile.hiz_used
            << ',' << counter(profile.frustum_survivors) << ',' << counter(profile.hiz_survivors)
            << ',' << (ray.blas_creates + ray.blas_rebuilds) << ',' << ray.blas_refits
            << ',' << ray.tlas_builds << ',' << ray.tlas_refits << ',' << ray.tlas_reuses
            << ',' << counter(profile.resident_objects) << ',' << counter(profile.frustum_objects)
            << ',' << counter(profile.hiz_objects) << ',' << profile.directional_shadow_cascades_rendered
            << ',' << profile.directional_shadow_cascades_reused
            << ',' << profile.point_shadow_faces_rendered << ',' << profile.point_shadow_faces_reused
            << ',' << rotation.x << ',' << rotation.y << ',' << rotation.z << ',' << rotation.w
            << ',' << (sky ? sky->value.to_string() : std::string{})
            << ',' << runtime::review_profile_name(presentation.review_profile)
            << ',' << runtime::render_quality_tier_name(renderer.visual_quality().tier)
            << ',' << renderer.effective_screen_space_reflections_enabled()
            << ',' << renderer.effective_screen_space_diffuse_gi_enabled()
            << ',' << renderer.effective_volumetric_clouds_enabled();
        const auto env_snap = renderer.last_environment_snapshot();
        stats << ',' << runtime::weather_source_name(env_snap.weather_source)
            << ',' << runtime::weather_regime_name(env_snap.weather_regime)
            << ',' << env_snap.cloud_coverage
            << ',' << env_snap.precipitation_mm_h
            << ',' << env_snap.turbidity
            << ',' << env_snap.temperature_c
            << ',' << env_snap.relative_humidity
            << ',' << env_snap.pressure_hpa
            << ',' << env_snap.wind_speed_m_s
            << ',' << env_snap.visibility_m
            << ',' << env_snap.surface_wetness << '\n';
        if (profile_legacy_forward) {
            for (const auto& submission : renderer.legacy_forward_profile()) {
                legacy_stats << i << ',' << submission.mesh.value.to_string()
                    << ',' << submission.material.value.to_string() << ',' << submission.material_version
                    << ',' << submission.index_count << ',' << submission.masked
                    << ',' << submission.starts_masked_run << '\n';
            }
            require(legacy_stats.good(), "Could not write the legacy forward profile");
        }
        if (timing_only || (final_frame_only && !final.capture)) continue;
        const auto prefix = std::to_string(i);
        if (final_frame_only) {
            write_image(renderer.raw_scene_color(), directory / (prefix + "-raw.rgba16f"), true);
            if (final.read_display) {
                write_image(renderer.resolved_scene_color(), directory / (prefix + "-resolved.rgba16f"), true);
                write_image(target.get(), directory / (prefix + "-display.ppm"), false);
            }
            continue;
        }
        if (gameplay) {
            if (std::getenv("VICE_GAMEPLAY_LINEAR") != nullptr) {
                write_image(renderer.raw_scene_color(), directory / (prefix + "-raw.rgba16f"), true);
                write_image(renderer.resolved_scene_color(), directory / (prefix + "-resolved.rgba16f"), true);
            }
            write_image(target.get(), directory / (prefix + "-display.ppm"), false);
            continue;
        }
        write_image(renderer.raw_scene_color(), directory / (prefix + "-raw.rgba16f"), true);
        if (i + 1U == count && std::getenv("VICE_REFERENCE_BUFFERS") != nullptr) {
            write_image(renderer.motion_vector_buffer(), directory / "motion.rgba16f", true);
            if (auto* guide = renderer.reflection_surface_guide())
                write_image(guide, directory / "surface-guide.rgba16f", true);
            if (auto* gi = renderer.diffuse_gi_buffer())
                write_image(gi, directory / "gi.rgba16f", true);
        }
        if (view == 0U) {
            write_image(renderer.resolved_scene_color(), directory / (prefix + "-resolved.rgba16f"), true);
            write_image(target.get(), directory / (prefix + "-display.ppm"), false);
        }
    }
    stats.close();
    require(stats.good(), "Could not write capture telemetry");
    if (env_debug_active) {
        std::ofstream env_out{directory / "environment.json"};
        require(env_out.good(), "Could not open environment.json");
        env_out << runtime::serialize_environment_debug_snapshot_json(renderer.last_environment_snapshot()) << '\n';
        env_out.close();
        require(env_out.good(), "Could not write environment.json");
    }
    if (seconds) {
        audio.close();
        timing.close();
        require(audio.good() && timing.good(), "Could not write capture audio and timestamps");
        require(world::save_world_snapshot(directory/"final.vworldc", world.snapshot(),
                                           &diagnostics), diagnostics);
    }
    planetary_benchmark.shutdown();
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const bool gameplay = (argc == 14 || argc == 15) && std::string_view{argv[11]} == "--gameplay";
    const bool timing_only = (argc == 12 && std::string_view{argv[11]} == "--timing-only") ||
        (gameplay && argc == 15 && std::string_view{argv[14]} == "--timing-only");
    if (argc != 11 && !timing_only && !(gameplay && argc == 14)) {
        std::cerr << "Usage: vice_render_reference PROJECT CACHE OUTPUT WIDTH HEIGHT WARMUP FRAMES CAMERA_X_STEP EXPOSURE VIEW [--gameplay TAPE TICKS_PER_FRAME] [--timing-only]\n";
        return 2;
    }
    try {
        return capture(argv, timing_only, gameplay);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
