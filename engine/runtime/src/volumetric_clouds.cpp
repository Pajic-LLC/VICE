#include <vice/runtime/volumetric_clouds.hpp>

#include "volumetric_clouds_shaders.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>

namespace vice::runtime {
namespace {

struct CloudFrameConstants {
    float camera_position_near[4]{};
    float camera_forward_far[4]{};
    float camera_right_tan_half_fov[4]{};
    float camera_up_aspect[4]{};
    float target_size_jitter[4]{};
    float trace_parameters[4]{};
    float history_parameters[4]{};
    float sun_direction_intensity[4]{};
    float sun_color_turbidity[4]{};
    float weather_layer_parameters[runtime_weather_layer_count][4]{};
    float weather_layer_shape[runtime_weather_layer_count][4]{};
    float weather_layer_origin[runtime_weather_layer_count][4]{};
    float weather_environment_parameters[4]{};
    float previous_camera_offset[4]{};
    float previous_camera_forward[4]{};
    float previous_camera_right_tan_half_fov[4]{};
    float previous_camera_up_aspect[4]{};
    float cloud_planet_parameters[4]{};
    float planet_center_from_camera[4]{};
    float atmosphere_parameters[4]{};
    float moon_color_ambient[4]{};
};
static_assert(sizeof(CloudFrameConstants) == 528U);
static_assert(offsetof(CloudFrameConstants, camera_position_near) == 0U);
static_assert(offsetof(CloudFrameConstants, camera_forward_far) == 16U);
static_assert(offsetof(CloudFrameConstants, camera_right_tan_half_fov) == 32U);
static_assert(offsetof(CloudFrameConstants, camera_up_aspect) == 48U);
static_assert(offsetof(CloudFrameConstants, target_size_jitter) == 64U);
static_assert(offsetof(CloudFrameConstants, trace_parameters) == 80U);
static_assert(offsetof(CloudFrameConstants, history_parameters) == 96U);
static_assert(offsetof(CloudFrameConstants, sun_direction_intensity) == 112U);
static_assert(offsetof(CloudFrameConstants, sun_color_turbidity) == 128U);
static_assert(offsetof(CloudFrameConstants, weather_layer_parameters) == 144U);
static_assert(offsetof(CloudFrameConstants, weather_layer_shape) == 224U);
static_assert(offsetof(CloudFrameConstants, weather_layer_origin) == 304U);
static_assert(offsetof(CloudFrameConstants, weather_environment_parameters) == 384U);
static_assert(offsetof(CloudFrameConstants, previous_camera_offset) == 400U);
static_assert(offsetof(CloudFrameConstants, previous_camera_forward) == 416U);
static_assert(offsetof(CloudFrameConstants, previous_camera_right_tan_half_fov) == 432U);
static_assert(offsetof(CloudFrameConstants, previous_camera_up_aspect) == 448U);
static_assert(offsetof(CloudFrameConstants, cloud_planet_parameters) == 464U);
static_assert(offsetof(CloudFrameConstants, planet_center_from_camera) == 480U);
static_assert(offsetof(CloudFrameConstants, atmosphere_parameters) == 496U);
static_assert(offsetof(CloudFrameConstants, moon_color_ambient) == 512U);

[[nodiscard]] std::uint32_t dispatch_groups(const std::uint32_t extent) noexcept {
    return std::max(1U, (extent + detail::volumetric_cloud_group_size - 1U) /
        detail::volumetric_cloud_group_size);
}

void set_diagnostics(std::string* const diagnostics, const char* const message) {
    if (diagnostics != nullptr) *diagnostics = message;
}

[[nodiscard]] std::unique_ptr<render::Texture> create_rgba_texture(
    render::Device& device,
    const std::uint32_t width,
    const std::uint32_t height,
    const char* const debug_name
) {
    render::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = render::TextureFormat::rgba16_float;
    desc.usage = render::TextureUsage::sampled | render::TextureUsage::storage;
    desc.debug_name = debug_name;
    return device.create_texture(desc);
}

[[nodiscard]] std::unique_ptr<render::Texture> create_scalar_texture(
    render::Device& device,
    const std::uint32_t width,
    const std::uint32_t height,
    const char* const debug_name
) {
    render::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = render::TextureFormat::r32_float;
    desc.usage = render::TextureUsage::sampled | render::TextureUsage::storage;
    desc.debug_name = debug_name;
    return device.create_texture(desc);
}

[[nodiscard]] std::unique_ptr<render::Texture> create_zero_rgba_texture(
    render::Device& device,
    const char* const debug_name
) {
    render::TextureDesc desc;
    desc.width = 1U;
    desc.height = 1U;
    desc.format = render::TextureFormat::rgba16_float;
    desc.usage = render::TextureUsage::sampled | render::TextureUsage::copy_destination;
    desc.debug_name = debug_name;
    auto texture = device.create_texture(desc);
    const std::array<std::byte, 8U> zero{};
    if (texture == nullptr || !texture->write_2d(zero, 8U, 0U)) return nullptr;
    return texture;
}

[[nodiscard]] std::unique_ptr<render::Texture> create_zero_scalar_texture(
    render::Device& device,
    const char* const debug_name
) {
    render::TextureDesc desc;
    desc.width = 1U;
    desc.height = 1U;
    desc.format = render::TextureFormat::r32_float;
    desc.usage = render::TextureUsage::sampled | render::TextureUsage::copy_destination;
    desc.debug_name = debug_name;
    auto texture = device.create_texture(desc);
    const float zero = 0.0F;
    const auto bytes = std::as_bytes(std::span{&zero, 1U});
    if (texture == nullptr || !texture->write_2d(bytes, sizeof(zero), 0U)) return nullptr;
    return texture;
}

[[nodiscard]] double positive_modulo(const double value, const double period) noexcept {
    if (!(period > 0.0) || !std::isfinite(value) || !std::isfinite(period)) return 0.0;
    double result = std::fmod(value, period);
    if (result < 0.0) result += period;
    return result;
}

[[nodiscard]] CloudFrameConstants make_cloud_constants(
    const RuntimeVolumetricCloudView& view,
    const RuntimeVolumetricCloudView& previous,
    const RuntimeWeatherFrame& weather,
    const RuntimeVolumetricCloudQualitySettings& quality,
    const std::uint32_t width,
    const std::uint32_t height,
    const std::uint64_t scene_frame_index,
    const bool history_valid,
    const bool atmosphere_luts_enabled
) noexcept {
    CloudFrameConstants constants{};
    constants.camera_position_near[1] = static_cast<float>(view.camera_y);
    constants.camera_position_near[3] = view.near_plane;
    constants.cloud_planet_parameters[0] = std::max(view.planet_radius_m, 100'000.0F);
    constants.cloud_planet_parameters[1] = view.planet_spherical ? 1.0F : 0.0F;
    constants.cloud_planet_parameters[2] = std::max(view.moon_direct_intensity, 0.0F);
    constants.cloud_planet_parameters[3] = std::max(view.moon_incident_intensity, 0.0F);
    constants.planet_center_from_camera[0] = static_cast<float>(view.planet_center_from_camera_x);
    constants.planet_center_from_camera[1] = static_cast<float>(view.planet_center_from_camera_y);
    constants.planet_center_from_camera[2] = static_cast<float>(view.planet_center_from_camera_z);
    constants.camera_forward_far[0] = view.forward.x;
    constants.camera_forward_far[1] = view.forward.y;
    constants.camera_forward_far[2] = view.forward.z;
    constants.camera_forward_far[3] = view.far_plane;
    constants.camera_right_tan_half_fov[0] = view.right.x;
    constants.camera_right_tan_half_fov[1] = view.right.y;
    constants.camera_right_tan_half_fov[2] = view.right.z;
    constants.camera_right_tan_half_fov[3] = view.tan_half_fov;
    constants.camera_up_aspect[0] = view.up.x;
    constants.camera_up_aspect[1] = view.up.y;
    constants.camera_up_aspect[2] = view.up.z;
    constants.camera_up_aspect[3] = view.aspect_ratio;
    constants.target_size_jitter[0] = static_cast<float>(width);
    constants.target_size_jitter[1] = static_cast<float>(height);
    constants.target_size_jitter[2] = view.jitter_x_ndc * 0.5F;
    constants.target_size_jitter[3] = -view.jitter_y_ndc * 0.5F;
    constants.trace_parameters[0] = static_cast<float>(quality.view_steps);
    constants.trace_parameters[1] = static_cast<float>(quality.light_steps);
    constants.trace_parameters[2] = static_cast<float>(quality.resolution_scale);
    constants.trace_parameters[3] = static_cast<float>(scene_frame_index % 65536U);
    constants.history_parameters[0] = history_valid ? 1.0F : 0.0F;
    constants.history_parameters[1] = quality.history_weight;
    constants.history_parameters[2] = previous.jitter_x_ndc * 0.5F;
    constants.history_parameters[3] = -previous.jitter_y_ndc * 0.5F;
    const math::Vec3 sun_direction = math::normalize(view.sun_direction);
    constants.sun_direction_intensity[0] = sun_direction.x;
    constants.sun_direction_intensity[1] = sun_direction.y;
    constants.sun_direction_intensity[2] = sun_direction.z;
    constants.sun_direction_intensity[3] = std::max(view.sun_intensity, 0.0F);
    constants.sun_color_turbidity[0] = std::max(view.sun_color.x, 0.0F);
    constants.sun_color_turbidity[1] = std::max(view.sun_color.y, 0.0F);
    constants.sun_color_turbidity[2] = std::max(view.sun_color.z, 0.0F);
    constants.sun_color_turbidity[3] = weather.state.turbidity;

    for (std::size_t index = 0U; index < runtime_weather_layer_count; ++index) {
        const auto& layer = weather.state.layers[index];
        const auto& animated = weather.layers[index];
        const double period = static_cast<double>(std::max(layer.feature_size_m, 50.0F)) * 32.0;
        constants.weather_layer_parameters[index][0] = layer.coverage;
        constants.weather_layer_parameters[index][1] = layer.density;
        constants.weather_layer_parameters[index][2] = layer.base_altitude_m;
        constants.weather_layer_parameters[index][3] = layer.top_altitude_m;
        constants.weather_layer_shape[index][0] = layer.feature_size_m;
        constants.weather_layer_shape[index][1] = static_cast<float>(layer.type);
        constants.weather_layer_shape[index][2] = animated.wind_offset_x_m;
        constants.weather_layer_shape[index][3] = animated.wind_offset_z_m;
        constants.weather_layer_origin[index][0] = static_cast<float>(
            positive_modulo(view.camera_x, period) +
                runtime_cloud_sample_offset_m(animated.wind_offset_x_m, period)
        );
        constants.weather_layer_origin[index][1] = static_cast<float>(
            positive_modulo(view.camera_y, period) +
                runtime_cloud_sample_offset_m(animated.wind_offset_y_m, period)
        );
        constants.weather_layer_origin[index][2] = static_cast<float>(
            positive_modulo(view.camera_z, period) +
                runtime_cloud_sample_offset_m(animated.wind_offset_z_m, period)
        );
    }
    constants.weather_environment_parameters[0] = weather.state.precipitation_mm_h;
    constants.weather_environment_parameters[1] = weather.state.turbidity;
    constants.weather_environment_parameters[2] = weather.sky_ambient_factor;
    constants.weather_environment_parameters[3] = weather.direct_sun_transmittance;

    constants.previous_camera_offset[0] = static_cast<float>(previous.camera_x - view.camera_x);
    constants.previous_camera_offset[1] = static_cast<float>(previous.camera_y - view.camera_y);
    constants.previous_camera_offset[2] = static_cast<float>(previous.camera_z - view.camera_z);
    constants.previous_camera_forward[0] = previous.forward.x;
    constants.previous_camera_forward[1] = previous.forward.y;
    constants.previous_camera_forward[2] = previous.forward.z;
    constants.previous_camera_right_tan_half_fov[0] = previous.right.x;
    constants.previous_camera_right_tan_half_fov[1] = previous.right.y;
    constants.previous_camera_right_tan_half_fov[2] = previous.right.z;
    constants.previous_camera_right_tan_half_fov[3] = previous.tan_half_fov;
    constants.previous_camera_up_aspect[0] = previous.up.x;
    constants.previous_camera_up_aspect[1] = previous.up.y;
    constants.previous_camera_up_aspect[2] = previous.up.z;
    constants.previous_camera_up_aspect[3] = previous.aspect_ratio;
    math::Vec3 moon_direction = math::normalize(view.moon_direction);
    if (math::dot(moon_direction, moon_direction) < 0.99F) {
        moon_direction = {0.0F, 1.0F, 0.0F};
    }
    constants.atmosphere_parameters[0] = atmosphere_luts_enabled ? 1.0F : 0.0F;
    constants.atmosphere_parameters[1] = moon_direction.x;
    constants.atmosphere_parameters[2] = moon_direction.y;
    constants.atmosphere_parameters[3] = moon_direction.z;
    constants.moon_color_ambient[0] = std::max(view.moon_color.x, 0.0F);
    constants.moon_color_ambient[1] = std::max(view.moon_color.y, 0.0F);
    constants.moon_color_ambient[2] = std::max(view.moon_color.z, 0.0F);
    constants.moon_color_ambient[3] = std::max(view.moon_ambient_intensity, 0.0F);
    return constants;
}

[[nodiscard]] RuntimeWeatherHistorySignature make_signature(
    const RuntimeVolumetricCloudView& view,
    const std::uint32_t width,
    const std::uint32_t height,
    const std::uint32_t scale
) noexcept {
    return RuntimeWeatherHistorySignature{
        .width = width,
        .height = height,
        .resolution_scale = scale,
        .camera_x = view.camera_x,
        .camera_y = view.camera_y,
        .camera_z = view.camera_z,
        .forward_x = view.forward.x,
        .forward_y = view.forward.y,
        .forward_z = view.forward.z,
        .valid = true,
    };
}

} // namespace

struct RuntimeVolumetricCloudPass::State final {
    render::Device* device = nullptr;
    std::unique_ptr<render::ShaderModule> trace_shader;
    std::unique_ptr<render::ShaderModule> upsample_shader;
    std::unique_ptr<render::ComputePipeline> trace_pipeline;
    std::unique_ptr<render::ComputePipeline> upsample_pipeline;
    std::unique_ptr<render::Buffer> constants;
    std::array<std::unique_ptr<render::Texture>, 2U> history;
    std::array<std::unique_ptr<render::Texture>, 2U> history_depth;
    std::unique_ptr<render::Texture> trace_mean_distance;
    std::unique_ptr<render::Texture> output;
    std::unique_ptr<render::Texture> fallback_radiance;
    std::unique_ptr<render::Texture> fallback_depth;
    std::unique_ptr<render::Texture> fallback_motion;
    RuntimeVolumetricCloudView previous_view{};
    RuntimeWeatherHistorySignature signature{};
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    std::uint32_t trace_width = 0U;
    std::uint32_t trace_height = 0U;
    std::uint32_t scale = 0U;
    std::uint32_t write_index = 0U;
    bool history_valid = false;
    bool published = false;
    bool available = false;
};

RuntimeVolumetricCloudPass::RuntimeVolumetricCloudPass()
    : state_{std::make_unique<State>()} {}
RuntimeVolumetricCloudPass::~RuntimeVolumetricCloudPass() = default;
RuntimeVolumetricCloudPass::RuntimeVolumetricCloudPass(
    RuntimeVolumetricCloudPass&&
) noexcept = default;
RuntimeVolumetricCloudPass& RuntimeVolumetricCloudPass::operator=(
    RuntimeVolumetricCloudPass&&
) noexcept = default;

bool RuntimeVolumetricCloudPass::initialize(
    render::Device& device,
    std::string* const diagnostics
) {
    if (state_ == nullptr) {
        set_diagnostics(diagnostics, "Volumetric cloud pass state is unavailable.");
        return false;
    }

    // Lazy: raymarch pipelines, constant buffers and fallback textures are
    // created on the first resize for a raymarch tier. Low tier never
    // allocates volumetric cloud resources.
    state_->device = &device;
    state_->available = true;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeVolumetricCloudPass::ensure_resources(std::string* const diagnostics) {
    if (state_ == nullptr || state_->device == nullptr || !state_->available) {
        set_diagnostics(diagnostics, "Volumetric cloud pass is not initialized.");
        return false;
    }
    if (state_->trace_pipeline && state_->upsample_pipeline && state_->constants &&
        state_->fallback_radiance && state_->fallback_depth && state_->fallback_motion) {
        return true;
    }
    render::Device& device = *state_->device;
    const bool metal = device.backend() == render::Backend::metal;
    render::ShaderModuleDesc trace_desc;
    trace_desc.stage = render::ShaderStage::compute;
    trace_desc.language = metal
        ? render::ShaderSourceLanguage::metal
        : render::ShaderSourceLanguage::hlsl;
    trace_desc.source = metal
        ? detail::volumetric_cloud_metal_source
        : detail::volumetric_cloud_hlsl_source;
    trace_desc.resources = detail::volumetric_cloud_trace_resources;
    trace_desc.entry_point = "vice_volumetric_cloud_trace_cs";
    trace_desc.debug_name = "VICE Runtime volumetric cloud trace";
    auto trace_shader = device.create_shader_module(trace_desc);

    render::ShaderModuleDesc upsample_desc = trace_desc;
    upsample_desc.resources = detail::volumetric_cloud_upsample_resources;
    upsample_desc.entry_point = "vice_volumetric_cloud_upsample_cs";
    upsample_desc.debug_name = "VICE Runtime volumetric cloud depth-aware upsample";
    auto upsample_shader = device.create_shader_module(upsample_desc);

    render::ComputePipelineDesc trace_pipeline_desc;
    trace_pipeline_desc.compute_shader = trace_shader.get();
    trace_pipeline_desc.thread_group_size = {
        detail::volumetric_cloud_group_size,
        detail::volumetric_cloud_group_size,
        1U,
    };
    trace_pipeline_desc.debug_name = "VICE Runtime volumetric cloud trace pipeline";
    auto trace_pipeline = trace_shader
        ? device.create_compute_pipeline(trace_pipeline_desc)
        : nullptr;

    render::ComputePipelineDesc upsample_pipeline_desc = trace_pipeline_desc;
    upsample_pipeline_desc.compute_shader = upsample_shader.get();
    upsample_pipeline_desc.debug_name = "VICE Runtime volumetric cloud upsample pipeline";
    auto upsample_pipeline = upsample_shader
        ? device.create_compute_pipeline(upsample_pipeline_desc)
        : nullptr;

    auto constants = render::create_frame_buffered_uniform(
        device, sizeof(CloudFrameConstants), "VICE Runtime volumetric cloud frame constants"
    );
    auto fallback_radiance = create_zero_rgba_texture(
        device, "VICE Runtime volumetric cloud history fallback"
    );
    auto fallback_depth = create_zero_scalar_texture(
        device, "VICE Runtime volumetric cloud depth fallback"
    );
    auto fallback_motion = create_zero_rgba_texture(
        device, "VICE Runtime volumetric cloud motion fallback"
    );
    if (!trace_shader || !upsample_shader || !trace_pipeline || !upsample_pipeline ||
        !constants || !fallback_radiance || !fallback_depth || !fallback_motion) {
        set_diagnostics(diagnostics, "VICE Runtime could not create volumetric cloud GPU resources.");
        return false;
    }

    state_->trace_shader = std::move(trace_shader);
    state_->upsample_shader = std::move(upsample_shader);
    state_->trace_pipeline = std::move(trace_pipeline);
    state_->upsample_pipeline = std::move(upsample_pipeline);
    state_->constants = std::move(constants);
    state_->fallback_radiance = std::move(fallback_radiance);
    state_->fallback_depth = std::move(fallback_depth);
    state_->fallback_motion = std::move(fallback_motion);
    state_->available = true;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeVolumetricCloudPass::resize(
    const std::uint32_t width,
    const std::uint32_t height,
    const RuntimeVolumetricCloudQualitySettings& quality,
    std::string* const diagnostics
) {
    if (state_ == nullptr || state_->device == nullptr || !state_->available) {
        set_diagnostics(diagnostics, "Volumetric cloud pass is not initialized.");
        return false;
    }
    if (width == 0U || height == 0U) {
        for (auto& texture : state_->history) texture.reset();
        for (auto& texture : state_->history_depth) texture.reset();
        state_->trace_mean_distance.reset();
        state_->output.reset();
        state_->width = 0U;
        state_->height = 0U;
        state_->trace_width = 0U;
        state_->trace_height = 0U;
        state_->scale = 0U;
        reset_history();
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    if (!quality.raymarch) {
        // Low tier releases every volumetric resource, including lazily
        // created pipelines, constant buffers and fallback textures.
        state_->trace_shader.reset();
        state_->upsample_shader.reset();
        state_->trace_pipeline.reset();
        state_->upsample_pipeline.reset();
        state_->constants.reset();
        state_->fallback_radiance.reset();
        state_->fallback_depth.reset();
        state_->fallback_motion.reset();
        state_->published = false;
        for (auto& texture : state_->history) texture.reset();
        for (auto& texture : state_->history_depth) texture.reset();
        state_->trace_mean_distance.reset();
        state_->output.reset();
        state_->width = width;
        state_->height = height;
        state_->trace_width = 0U;
        state_->trace_height = 0U;
        state_->scale = 0U;
        reset_history();
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    if (!ensure_resources(diagnostics)) {
        return false;
    }

    const std::uint32_t scale = std::max(quality.resolution_scale, 1U);
    const std::uint32_t trace_width = (width + scale - 1U) / scale;
    const std::uint32_t trace_height = (height + scale - 1U) / scale;
    if (state_->history[0] && state_->history[1] &&
        state_->history_depth[0] && state_->history_depth[1] &&
        state_->trace_mean_distance && state_->output &&
        state_->width == width && state_->height == height &&
        state_->trace_width == trace_width && state_->trace_height == trace_height &&
        state_->scale == scale) {
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    auto first = create_rgba_texture(
        *state_->device, trace_width, trace_height, "VICE Runtime volumetric cloud history 0"
    );
    auto second = create_rgba_texture(
        *state_->device, trace_width, trace_height, "VICE Runtime volumetric cloud history 1"
    );
    auto first_depth = create_scalar_texture(
        *state_->device, trace_width, trace_height, "VICE Runtime volumetric cloud history depth 0"
    );
    auto second_depth = create_scalar_texture(
        *state_->device, trace_width, trace_height, "VICE Runtime volumetric cloud history depth 1"
    );
    auto trace_mean_distance = create_scalar_texture(
        *state_->device, trace_width, trace_height, "VICE Runtime volumetric cloud trace mean distance"
    );
    auto output = create_rgba_texture(
        *state_->device, width, height, "VICE Runtime volumetric cloud full-resolution output"
    );
    if (!first || !second || !first_depth || !second_depth || !trace_mean_distance || !output) {
        set_diagnostics(diagnostics, "VICE Runtime could not allocate volumetric cloud history.");
        return false;
    }

    state_->history[0] = std::move(first);
    state_->history[1] = std::move(second);
    state_->history_depth[0] = std::move(first_depth);
    state_->history_depth[1] = std::move(second_depth);
    state_->trace_mean_distance = std::move(trace_mean_distance);
    state_->output = std::move(output);
    state_->width = width;
    state_->height = height;
    state_->trace_width = trace_width;
    state_->trace_height = trace_height;
    state_->scale = scale;
    reset_history();
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeVolumetricCloudPass::dispatch(
    render::CommandList& commands,
    render::Texture& camera_depth,
    render::Texture* const motion_vectors,
    render::Texture* const atmosphere_transmittance,
    render::Texture* const atmosphere_multiscatter,
    const RuntimeVolumetricCloudView& view,
    const RuntimeWeatherFrame& weather,
    const RuntimeVolumetricCloudQualitySettings& quality,
    const std::uint64_t scene_frame_index,
    const bool renderer_history_valid,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->available) {
        set_diagnostics(diagnostics, "Volumetric cloud pass is not ready.");
        return false;
    }
    // Low tier never creates the raymarch pipelines, constant buffers or
    // fallback textures, so the non-raymarched path must succeed before the
    // pipeline readiness check below. Also skip dispatching when no cloud
    // layer has visible coverage or density.
    if (!quality.raymarch || !runtime_weather_has_visible_clouds(weather.state)) {
        state_->published = false;
        state_->history_valid = false;
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }
    if (!state_->trace_pipeline || !state_->upsample_pipeline || !state_->constants) {
        set_diagnostics(diagnostics, "Volumetric cloud pass is not ready.");
        return false;
    }
    if (!state_->output || !state_->history[0] || !state_->history[1] ||
        !state_->history_depth[0] || !state_->history_depth[1] ||
        !state_->trace_mean_distance) {
        set_diagnostics(diagnostics, "Volumetric cloud targets are not allocated.");
        return false;
    }
    if (camera_depth.format() != render::TextureFormat::depth32_float ||
        camera_depth.width() != state_->width || camera_depth.height() != state_->height) {
        set_diagnostics(diagnostics, "Volumetric cloud depth input is incompatible.");
        return false;
    }

    // render_legacy selected and waited for this frame slot before dispatch.
    if (!runtime_weather_ring_slot_matches(scene_frame_index, render::frame_upload_slot())) {
        reset_history();
        set_diagnostics(
            diagnostics,
            "VICE Runtime volumetric cloud constants target a different upload-ring slot than the scene frame."
        );
        return false;
    }

    const RuntimeWeatherHistorySignature current_signature = make_signature(
        view, state_->width, state_->height, state_->scale
    );
    const bool reset = view.weather_jumped || runtime_weather_history_requires_reset(
        state_->signature, current_signature, !renderer_history_valid
    );
    if (reset) {
        state_->history_valid = false;
        state_->write_index = 0U;
    }
    const bool history_valid = state_->history_valid && renderer_history_valid;
    const std::uint32_t write_index = state_->write_index;
    const std::uint32_t read_index = 1U - write_index;
    const RuntimeVolumetricCloudView& previous_view =
        history_valid ? state_->previous_view : view;
    const CloudFrameConstants frame_constants = make_cloud_constants(
        view, previous_view, weather, quality, state_->width, state_->height,
        scene_frame_index, history_valid,
        atmosphere_transmittance != nullptr && atmosphere_multiscatter != nullptr
    );
    render::Texture& motion = motion_vectors != nullptr
        ? *motion_vectors : *state_->fallback_motion;
    render::Texture& history = history_valid
        ? *state_->history[read_index] : *state_->fallback_radiance;
    render::Texture& history_depth = history_valid
        ? *state_->history_depth[read_index] : *state_->fallback_depth;

    // The per-frame constant buffer is ring-buffered and refreshed after the
    // scene renderer's active-slot wait. Weather setters never write GPU memory.
    if (!state_->constants->write(
            0U, std::as_bytes(std::span{&frame_constants, 1U})
        ) ||
        !commands.set_compute_pipeline(*state_->trace_pipeline) ||
        !commands.set_compute_constant_buffer(
            detail::volumetric_cloud_constants_binding,
            *state_->constants, 0U, sizeof(CloudFrameConstants)
        ) ||
        !commands.set_compute_texture(detail::volumetric_cloud_depth_binding, camera_depth) ||
        !commands.set_compute_texture(detail::volumetric_cloud_motion_binding, motion) ||
        !commands.set_compute_texture(detail::volumetric_cloud_history_binding, history) ||
        !commands.set_compute_texture(detail::volumetric_cloud_history_depth_binding, history_depth) ||
        !commands.set_compute_texture(detail::volumetric_cloud_atmosphere_transmittance_binding,
            atmosphere_transmittance != nullptr ? *atmosphere_transmittance : *state_->fallback_radiance) ||
        !commands.set_compute_texture(detail::volumetric_cloud_atmosphere_multiscatter_binding,
            atmosphere_multiscatter != nullptr ? *atmosphere_multiscatter : *state_->fallback_radiance) ||
        !commands.set_compute_storage_texture(
            detail::volumetric_cloud_radiance_output_binding, *state_->history[write_index]
        ) ||
        !commands.set_compute_storage_texture(
            detail::volumetric_cloud_depth_output_binding, *state_->history_depth[write_index]
        ) ||
        !commands.set_compute_storage_texture(
            detail::volumetric_cloud_mean_distance_output_binding, *state_->trace_mean_distance
        ) ||
        !commands.dispatch(render::ComputeDispatchDesc{
            .group_count_x = dispatch_groups(state_->trace_width),
            .group_count_y = dispatch_groups(state_->trace_height),
            .group_count_z = 1U,
        })) {
        set_diagnostics(diagnostics, "VICE Runtime could not encode volumetric cloud raymarching.");
        return false;
    }

    if (!commands.set_compute_pipeline(*state_->upsample_pipeline) ||
        !commands.set_compute_constant_buffer(
            detail::volumetric_cloud_constants_binding,
            *state_->constants, 0U, sizeof(CloudFrameConstants)
        ) ||
        !commands.set_compute_texture(detail::volumetric_cloud_depth_binding, camera_depth) ||
        !commands.set_compute_texture(
            detail::volumetric_cloud_history_binding, *state_->history[write_index]
        ) ||
        !commands.set_compute_texture(
            detail::volumetric_cloud_history_depth_binding, *state_->history_depth[write_index]
        ) ||
        !commands.set_compute_texture(
            detail::volumetric_cloud_mean_distance_input_binding, *state_->trace_mean_distance
        ) ||
        !commands.set_compute_storage_texture(
            detail::volumetric_cloud_upsample_output_binding, *state_->output
        ) ||
        !commands.dispatch(render::ComputeDispatchDesc{
            .group_count_x = dispatch_groups(state_->width),
            .group_count_y = dispatch_groups(state_->height),
            .group_count_z = 1U,
        })) {
        set_diagnostics(diagnostics, "VICE Runtime could not encode depth-aware cloud upsampling.");
        return false;
    }

    state_->write_index = read_index;
    state_->history_valid = true;
    state_->published = true;
    state_->signature = current_signature;
    state_->previous_view = view;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

void RuntimeVolumetricCloudPass::reset_history() noexcept {
    if (state_ != nullptr) {
        state_->history_valid = false;
        state_->published = false;
        state_->write_index = 0U;
        state_->signature = {};
    }
}

void RuntimeVolumetricCloudPass::unpublish() noexcept {
    if (state_ != nullptr) {
        state_->published = false;
        state_->history_valid = false;
    }
}

bool RuntimeVolumetricCloudPass::available() const noexcept {
    return state_ != nullptr && state_->available;
}

bool RuntimeVolumetricCloudPass::published() const noexcept {
    return state_ != nullptr && state_->published;
}

render::Texture* RuntimeVolumetricCloudPass::output() const noexcept {
    if (state_ == nullptr) return nullptr;
    return state_->output != nullptr ? state_->output.get() : state_->fallback_radiance.get();
}

} // namespace vice::runtime
