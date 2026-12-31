#include <vice/math/math.hpp>
#include <vice/runtime/screen_space_reflections.hpp>
#include <vice/runtime/visual_quality.hpp>

#include <cassert>
#include <cmath>

int main() {
    using namespace vice::runtime;

    assert(runtime_screen_space_reflections_needed(false, true));
    assert(!runtime_screen_space_reflections_needed(true, true));
    assert(!runtime_screen_space_reflections_needed(false, false));
    assert(runtime_screen_space_reflections_eligible(0.12F, 0.42F));
    assert(!runtime_screen_space_reflections_eligible(0.80F, 0.42F));
    assert(runtime_screen_space_reflections_edge_confidence(0.50F, 0.50F) == 1.0F);
    assert(runtime_screen_space_reflections_edge_confidence(0.01F, 0.50F) < 0.2F);

    const auto low = runtime_visual_quality_settings(RenderQualityTier::low);
    const auto medium = runtime_visual_quality_settings(RenderQualityTier::medium);
    const auto high = runtime_visual_quality_settings(RenderQualityTier::high);
    const auto ultra = runtime_visual_quality_settings(RenderQualityTier::ultra);
    assert(!low.screen_space_reflections);
    assert(medium.screen_space_reflections);
    assert(medium.ssr_step_count >= 64U);
    assert(medium.ssr_half_resolution);
    assert(high.screen_space_reflections);
    assert(ultra.screen_space_reflections);
    assert(high.ssr_step_count >= medium.ssr_step_count);

    RuntimeRayReflectionsCamera camera{};
    camera.vertical_fov_radians = 0.82F;
    camera.aspect_ratio = 16.0F / 9.0F;
    camera.near_plane = 0.05F;
    camera.far_plane = 250.0F;
    vice::math::Mat4 previous{};
    previous.values[0] = 1.0F;
    previous.values[5] = 1.0F;
    previous.values[10] = 1.0F;
    previous.values[15] = 1.0F;
    const auto constants = make_runtime_screen_space_reflections_constants(
        camera, 1280U, 720U, medium, 7U, true, false, true, previous
    );
    assert(constants.has_value());
    assert(constants->trace_parameters[0] == static_cast<float>(medium.ssr_step_count));
    assert(constants->trace_parameters[2] == 0.0F);
    assert(constants->history_parameters[0] == 1.0F);
    assert(constants->camera_position[3] == 1.0F);
    assert(sizeof(RuntimeScreenSpaceReflectionsConstants) == 192U);
    assert(constants->previous_view_projection[0] == 1.0F);

    const auto first_frame = make_runtime_screen_space_reflections_constants(
        camera, 1280U, 720U, medium, 0U, false, true, true, previous
    );
    assert(first_frame.has_value());
    assert(first_frame->camera_position[3] == 0.0F);
    assert(first_frame->trace_parameters[2] == 1.0F);
    return 0;
}