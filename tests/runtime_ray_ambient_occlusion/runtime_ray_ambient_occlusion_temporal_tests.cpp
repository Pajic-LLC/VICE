#include <vice/runtime/ray_ambient_occlusion_temporal.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "CHECK failed at line " << __LINE__ << ": " #condition << '\n'; \
        return __LINE__; \
    } \
} while (false)

namespace {

[[nodiscard]] bool near(const float left, const float right, const float epsilon = 1.0e-5F) {
    return std::abs(left - right) <= epsilon;
}

[[nodiscard]] std::string read_text_file(const char* const path) {
    std::ifstream input{path, std::ios::binary};
    if (!input.good()) return {};
    return std::string{
        std::istreambuf_iterator<char>{input},
        std::istreambuf_iterator<char>{}
    };
}

} // namespace

int main() {
    using namespace vice::runtime;

    const auto constants = make_runtime_ray_ambient_occlusion_temporal_constants(
        1920U,
        1080U,
        true
    );
    CHECK(constants.has_value());
    CHECK(constants->target_size_history[0] == 1920.0F);
    CHECK(constants->target_size_history[1] == 1080.0F);
    CHECK(constants->target_size_history[2] == 1.0F);
    CHECK(near(constants->target_size_history[3], 0.88F));
    CHECK(near(constants->rejection_parameters[0], 0.015F));
    CHECK(near(constants->rejection_parameters[1], 32.0F));
    CHECK(near(constants->rejection_parameters[2], 0.05F));
    CHECK(near(constants->rejection_parameters[3], 1000.0F));
    const auto active_camera = make_runtime_ray_ambient_occlusion_temporal_constants(
        1280U,720U,true,0.88F,0.015F,32.0F,0.1F,250.0F);
    CHECK(active_camera && near(active_camera->rejection_parameters[2],0.1F) &&
          near(active_camera->rejection_parameters[3],250.0F));
    CHECK(sizeof(RuntimeRayAmbientOcclusionTemporalConstants)==32U);

    CHECK(!make_runtime_ray_ambient_occlusion_temporal_constants(0U, 1080U, true).has_value());
    CHECK(!make_runtime_ray_ambient_occlusion_temporal_constants(
        1920U, 1080U, true, 1.1F
    ).has_value());
    CHECK(!make_runtime_ray_ambient_occlusion_temporal_constants(
        1920U, 1080U, true, 0.88F, 0.0F
    ).has_value());
    CHECK(!make_runtime_ray_ambient_occlusion_temporal_constants(
        1280U,720U,true,0.88F,0.015F,32.0F,0.0F,250.0F).has_value());
    CHECK(!make_runtime_ray_ambient_occlusion_temporal_constants(
        1280U,720U,true,0.88F,0.015F,32.0F,0.1F,0.1F).has_value());
    CHECK(!make_runtime_ray_ambient_occlusion_temporal_constants(
        1280U,720U,true,0.88F,0.015F,32.0F,0.1F,std::numeric_limits<float>::infinity()).has_value());

    CHECK(near(runtime_ray_ambient_occlusion_temporal_history_weight(
        0.88F, 0.0F, 0.0F, 32.0F, true
    ), 0.88F));
    CHECK(runtime_ray_ambient_occlusion_temporal_history_weight(
        0.88F, 0.02F, 0.0F, 32.0F, true
    ) < 0.88F);
    CHECK(runtime_ray_ambient_occlusion_temporal_history_weight(
        0.88F, 0.0F, 0.0F, 32.0F, false
    ) == 0.0F);

    // The former device-depth gate accepts surfaces many metres apart.
    // Quantify the actual failure at a normal outdoor camera projection.
    const auto device_z=[](float distance){
        constexpr float n=0.1F,f=250.0F;
        return (f-n*f/distance)/(f-n);
    };
    const float ground_z=device_z(8.0F),unrelated_prop_z=device_z(30.0F);
    const float previous_threshold=std::max(0.0025F,
        0.0025F*8.0F*std::max(std::abs(ground_z),std::abs(unrelated_prop_z)));
    CHECK(std::abs(ground_z-unrelated_prop_z)<previous_threshold);
    CHECK(!runtime_ray_ambient_occlusion_temporal_depth_accept(8.0F,30.0F));
    CHECK(!runtime_ray_ambient_occlusion_temporal_depth_accept(30.0F,8.0F));
    CHECK(!runtime_ray_ambient_occlusion_temporal_depth_accept(30.0F,30.3F)); // metric cap
    CHECK(runtime_ray_ambient_occlusion_temporal_depth_accept(30.0F,30.08F));
    CHECK(runtime_ray_ambient_occlusion_temporal_depth_accept(0.5F,0.51F));
    CHECK(!runtime_ray_ambient_occlusion_temporal_depth_accept(0.5F,0.56F));
    CHECK(runtime_ray_ambient_occlusion_temporal_depth_accept(1.0F,1.0F));
    CHECK(!runtime_ray_ambient_occlusion_temporal_depth_accept(0.0F,1.0F));
    CHECK(!runtime_ray_ambient_occlusion_temporal_depth_accept(1.0F,std::numeric_limits<float>::quiet_NaN()));
    // At a moving camera the current view may read 5 m while valid motion.z
    // reports the matching previous surface at 8 m. Reproject by the latter.
    CHECK(runtime_ray_ambient_occlusion_temporal_depth_accept(8.0F,8.02F));
    CHECK(!runtime_ray_ambient_occlusion_temporal_depth_accept(5.0F,8.02F));
    // A subpixel footprint straddles a foreground/background boundary.
    // Only matching geometric taps contribute, and partial support weakens
    // the historical weight (shader follows the same admission math).
    const std::array<float,4> distances{8.02F,30.0F,8.03F,30.2F};
    const std::array<float,4> visibilities{0.15F,1.0F,0.25F,1.0F};
    float sum=0.0F,support=0.0F;
    for(std::size_t i=0;i<distances.size();++i){
        if(!runtime_ray_ambient_occlusion_temporal_depth_accept(8.0F,distances[i]))continue;
        sum+=0.25F*visibilities[i];support+=0.25F;
    }
    CHECK(near(support,0.5F));CHECK(near(sum/support,0.20F));
    CHECK(near(runtime_ray_ambient_occlusion_temporal_history_weight(0.88F,0.0F,0.0F,32.0F,true)*support,0.44F));

    CHECK(near(runtime_ray_ambient_occlusion_temporal_clamp_history(0.9F, 0.2F, 0.7F), 0.7F));
    CHECK(near(runtime_ray_ambient_occlusion_temporal_clamp_history(0.1F, 0.2F, 0.7F), 0.2F));
    CHECK(near(runtime_ray_ambient_occlusion_temporal_clamp_history(0.5F, 0.2F, 0.7F), 0.5F));

#ifdef VICE_RUNTIME_SCENE_SOURCE
    const std::string scene_source = read_text_file(VICE_RUNTIME_SCENE_SOURCE);
    CHECK(!scene_source.empty());
    const auto temporal_hook = scene_source.find("runtime_ray_ambient_occlusion_after_motion_vectors");
    const auto motion_macro = scene_source.find("#define encode_motion_vectors");
    const auto legacy_include = scene_source.find("#include \"scene_legacy.inc\"");
    CHECK(temporal_hook != std::string::npos);
    CHECK(motion_macro != std::string::npos);
    CHECK(legacy_include != std::string::npos);
    CHECK(motion_macro < legacy_include);
    CHECK(scene_source.find("temporal_visibility_ready") != std::string::npos);
    CHECK(scene_source.find("RuntimeTemporalFrameState") != std::string::npos);
    CHECK(scene_source.find("context->constants.camera_position_near[3]",temporal_hook)!=std::string::npos);
    CHECK(scene_source.find("context->constants.camera_forward_far[3]",temporal_hook)!=std::string::npos);
#endif

    return 0;
}

#undef CHECK
