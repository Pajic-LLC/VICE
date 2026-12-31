#include <vice/runtime/post_process.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/render/upscaler.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

void require(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "runtime post-process test failed: " << message << '\n';
    std::exit(1);
}

[[nodiscard]] bool matrix_matches(
    const vice::math::Mat4& left,
    const vice::math::Mat4& right,
    const float epsilon = 0.000001F
) noexcept {
    for (std::size_t index = 0; index < left.values.size(); ++index) {
        if (std::abs(left.values[index] - right.values[index]) > epsilon) return false;
    }
    return true;
}

} // namespace

int main() {
    using namespace vice;

    constexpr auto plan = runtime::default_runtime_post_process_plan();
    require(plan.size() == 3U, "default post-process plan has stable slots");
    require(
        plan[0].pass == runtime::RuntimePostProcessPass::temporal_resolve && plan[0].enabled,
        "temporal resolve is enabled by default"
    );
    require(
        plan[1].pass == runtime::RuntimePostProcessPass::bloom && plan[1].enabled,
        "HDR bloom is enabled between temporal resolve and tone mapping"
    );
    require(
        plan[2].pass == runtime::RuntimePostProcessPass::tone_map && plan[2].enabled,
        "tone map remains the enabled terminal pass"
    );

    const auto jitter0 = runtime::runtime_taa_jitter(0U, 1920U, 1080U);
    const auto jitter1 = runtime::runtime_taa_jitter(1U, 1920U, 1080U);
    const auto jitter8 = runtime::runtime_taa_jitter(8U, 1920U, 1080U);
    require(
        std::abs(jitter0.x_pixels) <= 0.5F && std::abs(jitter0.y_pixels) <= 0.5F,
        "TAA jitter remains sub-pixel"
    );
    require(
        jitter0.x_pixels != jitter1.x_pixels || jitter0.y_pixels != jitter1.y_pixels,
        "successive TAA jitter samples differ"
    );
    require(
        jitter0.x_pixels == jitter8.x_pixels && jitter0.y_pixels == jitter8.y_pixels,
        "TAA jitter repeats at the declared period"
    );
    require(
        std::abs(jitter0.x_ndc - (2.0F * jitter0.x_pixels / 1920.0F)) < 0.000001F,
        "horizontal jitter converts to NDC"
    );
    require(
        std::abs(jitter0.y_ndc - (-2.0F * jitter0.y_pixels / 1080.0F)) < 0.000001F,
        "vertical jitter converts to framebuffer-oriented NDC"
    );

    const auto base_view = math::identity();
    const auto jittered_view = runtime::runtime_apply_projection_jitter(base_view, jitter0);
    require(
        std::abs(jittered_view(0, 3) - jitter0.x_ndc) < 0.000001F &&
        std::abs(jittered_view(1, 3) - jitter0.y_ndc) < 0.000001F,
        "projection jitter translates clip space"
    );

    const auto first_camera = world::PersistentId::parse("56000000-0000-4000-8000-000000000001");
    const auto second_camera = world::PersistentId::parse("56000000-0000-4000-8000-000000000002");
    require(first_camera.has_value() && second_camera.has_value(), "camera IDs parse");

    runtime::RuntimeTemporalHistory history;
    const auto first_unjittered = math::identity();
    const auto second_unjittered = math::translation({1.0F, 0.0F, 0.0F});
    const auto third_unjittered = math::translation({2.0F, 0.0F, 0.0F});
    const auto first_jittered = runtime::runtime_apply_projection_jitter(first_unjittered, jitter0);
    const auto second_jittered = runtime::runtime_apply_projection_jitter(second_unjittered, jitter1);

    const math::Vec3 origin{0.0F, 0.0F, 0.0F};
    const math::Vec3 forward{0.0F, 0.0F, -1.0F};
    const auto first_frame = history.begin_frame(
        *first_camera,
        first_unjittered,
        first_jittered,
        jitter0,
        origin,
        forward
    );
    require(!first_frame.history_valid, "first frame has no history");
    require(first_frame.frame_index == 0U, "first frame index starts at zero");
    require(
        matrix_matches(first_frame.previous_view_projection, first_jittered),
        "invalid history aliases current jittered camera transform"
    );
    history.commit_frame(
        *first_camera,
        first_unjittered,
        first_jittered,
        jitter0,
        origin,
        forward
    );
    require(history.valid(), "history becomes valid after commit");
    require(history.completed_frames() == 1U, "successful frame increments completed count");

    const auto second_frame = history.begin_frame(
        *first_camera,
        second_unjittered,
        second_jittered,
        jitter1,
        math::Vec3{1.0F, 0.0F, 0.0F},
        forward
    );
    require(second_frame.history_valid, "normal same-camera movement retains history");
    require(second_frame.frame_index == 1U, "second frame index follows committed frame");
    require(
        matrix_matches(second_frame.previous_view_projection, first_jittered),
        "same-camera frame receives prior jittered view projection"
    );
    require(
        second_frame.previous_jitter.x_pixels == jitter0.x_pixels &&
        second_frame.previous_jitter.y_pixels == jitter0.y_pixels,
        "same-camera frame receives prior jitter sample"
    );
    history.commit_frame(
        *first_camera,
        second_unjittered,
        second_jittered,
        jitter1,
        math::Vec3{1.0F, 0.0F, 0.0F},
        forward
    );

    const auto generation_before_teleport = history.generation();
    const auto teleport = history.begin_frame(
        *first_camera,
        third_unjittered,
        third_unjittered,
        {},
        math::Vec3{runtime::runtime_taa_camera_cut_distance + 20.0F, 0.0F, 0.0F},
        forward
    );
    require(!teleport.history_valid, "large camera teleport invalidates history");
    require(
        teleport.generation == generation_before_teleport + 1U,
        "camera teleport advances history generation"
    );
    history.commit_frame(
        *first_camera,
        third_unjittered,
        third_unjittered,
        {},
        origin,
        forward
    );

    const auto generation_before_rotation_cut = history.generation();
    const auto rotation_cut = history.begin_frame(
        *first_camera,
        third_unjittered,
        third_unjittered,
        {},
        origin,
        math::Vec3{0.0F, 0.0F, 1.0F}
    );
    require(!rotation_cut.history_valid, "abrupt view-direction cut invalidates history");
    require(
        rotation_cut.generation == generation_before_rotation_cut + 1U,
        "view-direction cut advances history generation"
    );
    history.commit_frame(
        *first_camera,
        third_unjittered,
        third_unjittered,
        {},
        origin,
        forward
    );

    const auto generation_before_camera_change = history.generation();
    const auto camera_cut = history.begin_frame(
        *second_camera,
        third_unjittered,
        third_unjittered,
        {},
        origin,
        forward
    );
    require(!camera_cut.history_valid, "camera identity discontinuity invalidates history");
    require(
        camera_cut.generation == generation_before_camera_change + 1U,
        "camera identity discontinuity advances history generation"
    );
    require(
        matrix_matches(camera_cut.previous_view_projection, third_unjittered),
        "camera cut produces zero-camera-motion history input"
    );
    history.commit_frame(
        *second_camera,
        third_unjittered,
        third_unjittered,
        {},
        origin,
        forward
    );

    runtime::RuntimeTemporalHistory large_world_history;
    const world::GlobalPosition first_global_origin{1.0e12, -2.0e12, 3.0e12};
    const world::GlobalPosition second_global_origin{1.0e12 + 1.0, -2.0e12, 3.0e12};
    const math::Vec3 first_local_origin{50000.0F, 0.0F, 0.0F};
    const math::Vec3 rebased_local_origin{0.0F, 0.0F, 0.0F};
    const auto large_world_first = large_world_history.begin_frame(
        *first_camera,
        first_unjittered,
        first_jittered,
        jitter0,
        first_local_origin,
        forward,
        first_global_origin
    );
    require(!large_world_first.history_valid, "first large-world frame has no history");
    large_world_history.commit_frame(
        *first_camera,
        first_unjittered,
        first_jittered,
        jitter0,
        first_local_origin,
        forward,
        first_global_origin
    );
    const auto large_world_rebased = large_world_history.begin_frame(
        *first_camera,
        second_unjittered,
        second_jittered,
        jitter1,
        rebased_local_origin,
        forward,
        second_global_origin
    );
    require(
        large_world_rebased.history_valid,
        "camera-relative origin rebase must not look like a temporal camera teleport"
    );
    require(
        large_world_rebased.previous_camera_global_position.x == first_global_origin.x &&
        large_world_rebased.current_camera_global_position.x == second_global_origin.x,
        "temporal frame must retain authoritative current and previous global camera origins"
    );

    const auto generation_before_reset = history.generation();
    history.reset();
    require(!history.valid(), "explicit reset invalidates history");
    require(
        history.generation() == generation_before_reset + 1U,
        "explicit reset advances history generation"
    );
    require(history.completed_frames() == 5U, "history reset preserves global frame index");

    // Skipping engine TAA still has to commit history. Jitter uses
    // completed_frames, history_valid becomes true after the first commit, and
    // the temporal reset flag is the inverse of history_valid.
    runtime::RuntimeTemporalHistory skipped_taa;
    const auto skipped_jitter0 = runtime::runtime_taa_jitter(
        skipped_taa.completed_frames(), 1280U, 720U
    );
    const auto skipped_first = skipped_taa.begin_frame(
        *first_camera, first_unjittered, first_jittered, skipped_jitter0, origin, forward
    );
    require(!skipped_first.history_valid, "skipped-TAA first frame has no history");
    require(!skipped_first.history_valid, "skipped-TAA first frame resets history");
    skipped_taa.commit_frame(
        *first_camera, first_unjittered, first_jittered, skipped_jitter0, origin, forward
    );
    require(skipped_taa.valid(), "skipped-TAA history becomes valid after the first commit");
    require(skipped_taa.completed_frames() == 1U, "skipped-TAA commit advances the jitter index");
    const auto skipped_jitter1 = runtime::runtime_taa_jitter(
        skipped_taa.completed_frames(), 1280U, 720U
    );
    require(
        skipped_jitter0.x_pixels != skipped_jitter1.x_pixels ||
            skipped_jitter0.y_pixels != skipped_jitter1.y_pixels,
        "skipped-TAA jitter keeps cycling after history advances"
    );
    const auto skipped_second = skipped_taa.begin_frame(
        *first_camera, second_unjittered, second_jittered, skipped_jitter1,
        math::Vec3{1.0F, 0.0F, 0.0F}, forward
    );
    require(skipped_second.history_valid, "skipped-TAA second frame keeps history");
    require(skipped_second.history_valid, "skipped-TAA reset does not stay set");

    std::error_code error;
    const auto root = std::filesystem::temp_directory_path(error) / "vice_runtime_post_process_test_56000000";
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
        "Runtime renderer initializes TAA and bloom pipelines"
    );
    require(diagnostics.empty(), "Runtime renderer initialization diagnostics");

    require(
        renderer.set_bloom(1.1F, 0.45F, 0.10F, &diagnostics),
        "Runtime accepts finite bloom parameters"
    );
    require(diagnostics.empty(), "valid bloom parameters clear diagnostics");
    require(
        !renderer.set_bloom(-0.1F, 0.45F, 0.10F, &diagnostics),
        "Runtime rejects negative bloom threshold"
    );
    require(
        !renderer.set_bloom(1.0F, 1.1F, 0.10F, &diagnostics),
        "Runtime rejects bloom soft knee outside unit range"
    );
    require(
        !renderer.set_bloom(1.0F, 0.5F, -0.01F, &diagnostics),
        "Runtime rejects negative bloom strength"
    );
    require(
        renderer.set_bloom(1.35F, 0.40F, 0.05F, &diagnostics),
        "Runtime restores default bloom parameters"
    );
    require(diagnostics.empty(), "restored bloom parameters clear diagnostics");

    require(renderer.set_vignette(0.15F, &diagnostics), "Runtime accepts restrained vignette intensity");
    require(diagnostics.empty(), "valid vignette clears diagnostics");
    require(!renderer.set_vignette(-0.1F, &diagnostics), "Runtime rejects negative vignette intensity");
    require(!renderer.set_vignette(1.1F, &diagnostics), "Runtime rejects vignette above one");
    require(renderer.set_vignette(0.10F, &diagnostics), "Runtime restores default vignette intensity");
    require(diagnostics.empty(), "restored vignette clears diagnostics");

    require(
        renderer.resize(
            platform::WindowMetrics{
                .width = 64U,
                .height = 64U,
                .drawable_width = 64U,
                .drawable_height = 64U,
                .scale_factor = 1.0F,
            },
            &diagnostics
        ),
        "Runtime renderer allocates TAA and bloom frame targets"
    );
    require(diagnostics.empty(), "Runtime renderer resize diagnostics");

    // Actual backend scene graph and existing terminal tone-map, not a mocked
    // resolution calculator. Keep one native-size target while changing the
    // scene size; the full destination must still be covered.
    auto output = device->create_texture(render::TextureDesc{
        .width = 1344U,
        .height = 756U,
        .format = render::TextureFormat::bgra8_unorm,
        .usage = render::TextureUsage::color_attachment | render::TextureUsage::copy_source,
        .debug_name = "Independent presentation-size fixture",
    });
    require(output != nullptr, "native presentation target allocates");
    world::World empty_world;
    auto options = renderer.render_diagnostics();
    options.ray_reflections = false;
    options.ray_ambient_occlusion = false;
    options.screen_space_ambient_occlusion = false;
    options.build_ray_scene = false;
    renderer.set_render_diagnostics(options);
    auto gi = renderer.ray_diffuse_gi_settings();
    gi.enabled = false;
    require(renderer.set_ray_diffuse_gi_settings(gi, &diagnostics), "neutral fixture disables unrelated GI");
    const auto verify_scene = [&](runtime::RenderResolution mode, std::uint32_t w, std::uint32_t h) {
        const bool rendered = renderer.render_offscreen(empty_world, *output, mode,
            {0.12F, 0.16F, 0.2F, 1.0F}, &diagnostics);
        require(rendered, diagnostics);
        require(diagnostics.empty(), "actual independently-sized render diagnostics");
        for (const auto* texture : {renderer.raw_scene_color(), renderer.resolved_scene_color(),
                                    renderer.motion_vector_buffer()}) {
            require(texture && texture->width() == w && texture->height() == h,
                "raw, temporal and motion textures have actual scene dimensions");
        }
        require(output->width() == 1344U && output->height() == 756U, "destination unchanged");
        // Metal implements Texture::read_2d; D3D12 currently does not. Windows
        // still executes the actual production scene/terminal render above.
        if (device->backend() == render::Backend::metal) {
            std::vector<std::byte> pixels(static_cast<std::size_t>(output->width()) * output->height() * 4U);
            require(output->read_2d(pixels), "Metal native presentation readback");
            const std::array<std::size_t,5> witnesses{
                0U, output->width()-1U,
                static_cast<std::size_t>(output->height()-1U)*output->width(),
                static_cast<std::size_t>(output->height())*output->width()-1U,
                static_cast<std::size_t>(output->height()/2U)*output->width()+output->width()/2U,
            };
            for (const auto pixel : witnesses) {
                const auto i = pixel*4U;
                const auto sum = std::to_integer<unsigned>(pixels[i]) +
                    std::to_integer<unsigned>(pixels[i+1U]) + std::to_integer<unsigned>(pixels[i+2U]);
                if (!(sum > 0U && std::to_integer<unsigned>(pixels[i+3U]) == 255U)) {
                    std::cerr << "tone-map witness pixel " << pixel << " BGRA "
                              << std::to_integer<unsigned>(pixels[i]) << ' '
                              << std::to_integer<unsigned>(pixels[i+1U]) << ' '
                              << std::to_integer<unsigned>(pixels[i+2U]) << ' '
                              << std::to_integer<unsigned>(pixels[i+3U]) << '\n';
                }
                require(sum > 0U && std::to_integer<unsigned>(pixels[i+3U]) == 255U,
                    "tone-map covers every native corner and center (no cropped scene-sized viewport)");
            }
        }
    };
    verify_scene(runtime::RenderResolution::p720, 1280U, 720U);
    require(!renderer.temporal_history_valid() || renderer.temporal_history_frames() > 0U,
        "a completed scene frame publishes temporal history state");
    const auto frames_after_first = renderer.temporal_history_frames();
    verify_scene(runtime::RenderResolution::native, 1344U, 756U);
    require(renderer.temporal_history_frames() >= frames_after_first,
        "later scene frames keep temporal history moving");
    verify_scene(runtime::RenderResolution::p720, 1280U, 720U);
    require(renderer.temporal_history_valid(), "history is valid after successive resolved frames");
    require(renderer.temporal_history_frames() >= 2U, "jitter index advances across resolved frames");

    render::DynamicResolutionSettings temporal_opt_in{};
    temporal_opt_in.mode = render::RenderScaleMode::fixed;
    temporal_opt_in.enabled = false;
    temporal_opt_in.fixed_scale = 0.75F;
    temporal_opt_in.min_scale = 0.67F;
    temporal_opt_in.max_scale = 1.0F;
    temporal_opt_in.upscaler = render::UpscalerKind::temporal;
    renderer.set_dynamic_resolution_settings(temporal_opt_in);
    require(
        renderer.render_offscreen(empty_world, *output, runtime::RenderResolution::native,
            {0.12F, 0.16F, 0.2F, 1.0F}, &diagnostics),
        diagnostics
    );
    require(
        renderer.render_offscreen(empty_world, *output, runtime::RenderResolution::native,
            {0.12F, 0.16F, 0.2F, 1.0F}, &diagnostics),
        diagnostics
    );
    require(renderer.temporal_history_valid(),
        "opt-in temporal or spatial fallback still advances history");
    require(renderer.temporal_history_frames() >= 2U,
        "opt-in scaled frames keep the jitter index moving");

    // Issue #619: TAA color history is released while a temporal upscaler owns
    // the temporal resolve, and comes back cleanly on spatial or native frames.
    const auto render_frames = [&](const render::DynamicResolutionSettings& settings, const unsigned frames) {
        renderer.set_dynamic_resolution_settings(settings);
        for (unsigned frame = 0; frame < frames; ++frame) {
            require(
                renderer.render_offscreen(empty_world, *output, runtime::RenderResolution::native,
                    {0.12F, 0.16F, 0.2F, 1.0F}, &diagnostics),
                diagnostics
            );
            require(diagnostics.empty(), "mode transition render diagnostics");
            require(renderer.raw_scene_color() != nullptr, "raw scene color survives mode transitions");
            require(renderer.resolved_scene_color() != nullptr,
                "resolved scene color stays available across mode transitions");
        }
    };
    render::DynamicResolutionSettings spatial_scaled = temporal_opt_in;
    spatial_scaled.upscaler = render::UpscalerKind::spatial;
    render::DynamicResolutionSettings native_temporal = temporal_opt_in;
    native_temporal.fixed_scale = 1.0F;

    render_frames(spatial_scaled, 2U);
    require(renderer.taa_color_history_allocated(), "spatial upscaling keeps the TAA color history");

    // A temporal request creates a native temporal scaler only where the device
    // supports one (MetalFX on Apple GPUs). Where it does, the release path must
    // actually run; elsewhere the request falls back to a spatial scaler.
    const auto temporal_probe = render::create_upscaler(*device, render::UpscalerKind::temporal);
    std::string probe_diagnostics;
    const bool temporal_supported = temporal_probe != nullptr && temporal_probe->temporal() &&
        temporal_probe->configure(render::UpscalerDesc{
            .kind = render::UpscalerKind::temporal,
            .color_format = render::TextureFormat::rgba16_float,
            .input_width = renderer.raw_scene_color()->width(),
            .input_height = renderer.raw_scene_color()->height(),
            .output_width = output->width(),
            .output_height = output->height(),
        }, &probe_diagnostics);
    render_frames(temporal_opt_in, 3U);
    const bool temporal_owned_resolve = !renderer.taa_color_history_allocated();
    require(!temporal_supported || temporal_owned_resolve,
        "temporal upscaling is supported, so it must release the TAA color history");
    if (temporal_owned_resolve) {
        require(renderer.resolved_scene_color() == renderer.raw_scene_color(),
            "released TAA history falls back to the raw scene color");
        render_frames(temporal_opt_in, 2U);
        require(!renderer.taa_color_history_allocated(),
            "continued temporal upscaling keeps the TAA color history released");
    } else {
        std::cout << "TAA_HISTORY_RELEASE_NOT_EXERCISED temporal upscaling unavailable on this device\n";
    }

    render_frames(spatial_scaled, 2U);
    require(renderer.taa_color_history_allocated(),
        "switching from temporal to spatial upscaling recreates the TAA color history");
    require(renderer.temporal_history_valid(),
        "TAA history becomes valid again after switching back to spatial upscaling");

    render_frames(temporal_opt_in, 2U);
    if (temporal_owned_resolve) {
        require(!renderer.taa_color_history_allocated(),
            "switching back to temporal upscaling releases the TAA color history again");
    }
    render_frames(native_temporal, 2U);
    require(renderer.taa_color_history_allocated(),
        "returning to native resolution recreates the TAA color history");
    require(renderer.resolved_scene_color() != renderer.raw_scene_color(),
        "native TAA frames resolve into the TAA color history");
    if (temporal_owned_resolve) {
        std::cout << "TAA_HISTORY_RELEASE_EXERCISED temporal release and recreation verified\n";
    }

    std::filesystem::remove_all(root, error);
    require(!error, "temporary cleanup");
    return 0;
}
