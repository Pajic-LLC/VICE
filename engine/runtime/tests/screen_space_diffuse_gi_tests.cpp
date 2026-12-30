#include <vice/render/constant_ring.hpp>
#include <vice/runtime/screen_space_diffuse_gi.hpp>

#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>

int main() {
    using namespace vice::runtime;

    const auto low = runtime_visual_quality_settings(RenderQualityTier::low);
    const auto medium = runtime_visual_quality_settings(RenderQualityTier::medium);
    const auto high = runtime_visual_quality_settings(RenderQualityTier::high);
    const auto ultra = runtime_visual_quality_settings(RenderQualityTier::ultra);

    assert(low.screen_space_diffuse_gi_rays == 0U);
    assert(medium.screen_space_diffuse_gi_rays == 2U);
    assert(medium.screen_space_diffuse_gi_half_resolution);
    assert(high.screen_space_diffuse_gi_rays == 4U);
    assert(!high.screen_space_diffuse_gi_half_resolution);
    assert(ultra.screen_space_diffuse_gi_rays == 8U);
    assert(ultra.screen_space_diffuse_gi_steps > high.screen_space_diffuse_gi_steps);
    assert(ultra.screen_space_diffuse_gi_max_distance >
        high.screen_space_diffuse_gi_max_distance);

    RuntimeRayReflectionsCamera camera;
    camera.position = {};
    camera.forward = {0.0F, 0.0F, -1.0F};
    camera.up = {0.0F, 1.0F, 0.0F};
    camera.vertical_fov_radians = 0.82F;
    camera.aspect_ratio = 16.0F / 9.0F;
    camera.near_plane = 0.05F;
    camera.far_plane = 250.0F;
    const auto constants = make_runtime_screen_space_diffuse_gi_constants(
        camera, 1920U, 1080U, medium, 17U, true, false
    );
    assert(constants.has_value());
    assert(constants->trace_parameters[0] == 2.0F);
    assert(constants->trace_parameters[2] == medium.screen_space_diffuse_gi_max_distance);
    assert(constants->trace_parameters[3] == 2.0F);
    assert(constants->camera_position_near[0] == 0.0F);
    assert(constants->history_parameters[0] == 1.0F);
    const auto guided_constants = make_runtime_screen_space_diffuse_gi_constants(
        camera, 1920U, 1080U, medium, 17U, true, true
    );
    assert(guided_constants.has_value());
    assert(guided_constants->camera_position_near[0] == 1.0F);
    const auto reset_constants = make_runtime_screen_space_diffuse_gi_constants(
        camera, 1920U, 1080U, medium, 18U, false, false
    );
    assert(reset_constants.has_value());
    assert(reset_constants->history_parameters[0] == 0.0F);
    // Missed rays use sky irradiance / PI, packed beside the guide flag.
    const auto sky_constants = make_runtime_screen_space_diffuse_gi_constants(
        camera, 1920U, 1080U, medium, 17U, true, false, 3.14159265358979323846F, 0.25F
    );
    assert(sky_constants.has_value());
    assert(std::abs(sky_constants->camera_position_near[1] - 1.0F) < 1.0e-5F);
    assert(sky_constants->camera_position_near[2] == 0.25F);
    const auto no_sky_constants = make_runtime_screen_space_diffuse_gi_constants(
        camera, 1920U, 1080U, medium, 17U, true, false, -1.0F, 0.0F
    );
    assert(no_sky_constants.has_value());
    assert(no_sky_constants->camera_position_near[1] == 0.0F);
    assert(constants->camera_position_near[1] == 0.0F);
    assert(constants->target_size_jitter[0] == 1920.0F);
    assert(constants->target_size_jitter[1] == 1080.0F);

    auto invalid_quality = medium;
    invalid_quality.screen_space_diffuse_gi_rays = 0U;
    assert(!make_runtime_screen_space_diffuse_gi_constants(
        camera, 1920U, 1080U, invalid_quality, 17U, false, false
    ).has_value());

    for (std::uint64_t frame = 0U; frame < 64U; ++frame) {
        const std::uint32_t expected_slot =
            vice::render::frame_upload_slot_for_index(frame);
        assert(runtime_screen_space_diffuse_gi_ring_slot_matches(frame, expected_slot));
        const std::uint32_t wrong_slot =
            (expected_slot + 1U) % vice::render::max_frames_in_flight;
        assert(!runtime_screen_space_diffuse_gi_ring_slot_matches(frame, wrong_slot));
    }
    assert(!runtime_screen_space_diffuse_gi_ring_slot_matches(
        1U, vice::render::max_frames_in_flight
    ));

    assert(!runtime_screen_space_diffuse_gi_history_is_contiguous(
        false, true, 9U, 10U, false, false
    ));
    assert(!runtime_screen_space_diffuse_gi_history_is_contiguous(
        true, false, 9U, 10U, false, false
    ));
    assert(!runtime_screen_space_diffuse_gi_history_is_contiguous(
        true, true, 9U, 10U, true, false
    ));
    assert(!runtime_screen_space_diffuse_gi_history_is_contiguous(
        true, true, 9U, 10U, false, true
    ));
    assert(!runtime_screen_space_diffuse_gi_history_is_contiguous(
        true, true, 9U, 11U, false, false
    ));
    assert(!runtime_screen_space_diffuse_gi_history_is_contiguous(
        true, true, std::numeric_limits<std::uint64_t>::max(), 0U, false, false
    ));
    assert(runtime_screen_space_diffuse_gi_history_is_contiguous(
        true, true, 9U, 10U, false, false
    ));

    return 0;
}
