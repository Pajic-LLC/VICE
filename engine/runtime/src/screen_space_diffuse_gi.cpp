#include <vice/runtime/screen_space_diffuse_gi.hpp>

#include "screen_space_diffuse_gi_shaders.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <utility>

namespace vice::runtime {
namespace {

void set_diagnostics(std::string* const diagnostics, std::string message) {
    if (diagnostics != nullptr) *diagnostics = std::move(message);
}

[[nodiscard]] std::uint32_t dispatch_groups(const std::uint32_t extent) noexcept {
    return (extent + detail::screen_space_diffuse_gi_group_size - 1U) /
        detail::screen_space_diffuse_gi_group_size;
}

[[nodiscard]] std::unique_ptr<render::Texture> create_radiance_texture(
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

[[nodiscard]] std::unique_ptr<render::Texture> create_depth_texture(
    render::Device& device,
    const std::uint32_t width,
    const std::uint32_t height
) {
    render::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = render::TextureFormat::r32_float;
    desc.usage = render::TextureUsage::sampled | render::TextureUsage::storage;
    desc.debug_name = "VICE Runtime screen-space diffuse GI half-resolution depth";
    return device.create_texture(desc);
}

[[nodiscard]] std::unique_ptr<render::Texture> create_zero_texture(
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

[[nodiscard]] bool finite_direction(const math::Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) &&
        std::isfinite(value.z) && math::dot(value, value) > 1.0e-8F;
}

} // namespace

std::optional<RuntimeScreenSpaceDiffuseGiConstants>
make_runtime_screen_space_diffuse_gi_constants(
    const RuntimeRayReflectionsCamera& camera,
    const std::uint32_t width,
    const std::uint32_t height,
    const RuntimeVisualQualitySettings& quality,
    const std::uint64_t frame_index,
    const bool history_valid,
    const bool guide_available,
    const float environment_intensity,
    const float environment_rotation_radians
) noexcept {
    if (width == 0U || height == 0U ||
        !finite_direction(camera.forward) || !finite_direction(camera.up) ||
        !std::isfinite(camera.vertical_fov_radians) ||
        !std::isfinite(camera.aspect_ratio) || !std::isfinite(camera.near_plane) ||
        !std::isfinite(camera.far_plane) || !std::isfinite(camera.jitter_x_ndc) ||
        !std::isfinite(camera.jitter_y_ndc) ||
        camera.vertical_fov_radians <= 0.0F || camera.vertical_fov_radians >= 3.13F ||
        camera.aspect_ratio <= 0.0F || camera.near_plane <= 0.0F ||
        camera.far_plane <= camera.near_plane ||
        quality.screen_space_diffuse_gi_rays == 0U ||
        quality.screen_space_diffuse_gi_rays > 8U ||
        quality.screen_space_diffuse_gi_steps < 8U ||
        !std::isfinite(quality.screen_space_diffuse_gi_max_distance) ||
        quality.screen_space_diffuse_gi_max_distance <= 0.25F ||
        !std::isfinite(quality.screen_space_diffuse_gi_history_weight) ||
        quality.screen_space_diffuse_gi_history_weight < 0.0F ||
        quality.screen_space_diffuse_gi_history_weight > 0.98F ||
        !std::isfinite(quality.screen_space_diffuse_gi_depth_tolerance) ||
        quality.screen_space_diffuse_gi_depth_tolerance <= 0.0F ||
        quality.screen_space_diffuse_gi_depth_tolerance > 0.25F ||
        frame_index > static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max())) {
        return std::nullopt;
    }

    const math::Vec3 forward = math::normalize(camera.forward);
    const math::Vec3 up_input = math::normalize(camera.up);
    const math::Vec3 right_raw = math::cross(forward, up_input);
    if (!finite_direction(right_raw)) return std::nullopt;
    const math::Vec3 right = math::normalize(right_raw);
    const math::Vec3 up = math::normalize(math::cross(right, forward));
    const float tan_half_fov = std::tan(camera.vertical_fov_radians * 0.5F);
    if (!std::isfinite(tan_half_fov) || tan_half_fov <= 0.0F) return std::nullopt;

    RuntimeScreenSpaceDiffuseGiConstants constants{};
    constants.camera_position_near[3] = camera.near_plane;
    constants.camera_forward_far[0] = forward.x;
    constants.camera_forward_far[1] = forward.y;
    constants.camera_forward_far[2] = forward.z;
    constants.camera_forward_far[3] = camera.far_plane;
    constants.camera_right_tan_half_fov[0] = right.x;
    constants.camera_right_tan_half_fov[1] = right.y;
    constants.camera_right_tan_half_fov[2] = right.z;
    constants.camera_right_tan_half_fov[3] = tan_half_fov;
    constants.camera_up_aspect[0] = up.x;
    constants.camera_up_aspect[1] = up.y;
    constants.camera_up_aspect[2] = up.z;
    constants.camera_up_aspect[3] = camera.aspect_ratio;
    constants.target_size_jitter[0] = static_cast<float>(width);
    constants.target_size_jitter[1] = static_cast<float>(height);
    constants.target_size_jitter[2] = camera.jitter_x_ndc;
    constants.target_size_jitter[3] = camera.jitter_y_ndc;
    constants.trace_parameters[0] =
        static_cast<float>(quality.screen_space_diffuse_gi_rays);
    constants.trace_parameters[1] =
        static_cast<float>(quality.screen_space_diffuse_gi_steps);
    constants.camera_position_near[0] = guide_available ? 1.0F : 0.0F;
    // Missed rays fall back to the sky irradiance, packed as irradiance / PI
    // to match the GPU PBR diffuse environment term.
    constants.camera_position_near[1] =
        std::isfinite(environment_intensity) && environment_intensity > 0.0F
        ? environment_intensity / 3.14159265358979323846F
        : 0.0F;
    constants.camera_position_near[2] =
        std::isfinite(environment_rotation_radians) ? environment_rotation_radians : 0.0F;
    constants.trace_parameters[2] = quality.screen_space_diffuse_gi_max_distance;
    constants.trace_parameters[3] =
        quality.screen_space_diffuse_gi_half_resolution ? 2.0F : 1.0F;
    constants.history_parameters[0] = history_valid ? 1.0F : 0.0F;
    constants.history_parameters[1] = static_cast<float>(frame_index);
    constants.history_parameters[2] =
        quality.screen_space_diffuse_gi_history_weight;
    constants.history_parameters[3] =
        quality.screen_space_diffuse_gi_depth_tolerance;
    return constants;
}

bool runtime_screen_space_diffuse_gi_history_is_contiguous(
    const bool was_active,
    const bool renderer_history_valid,
    const std::uint64_t previous_frame_index,
    const std::uint64_t current_frame_index,
    const bool resized,
    const bool camera_cut
) noexcept {
    return was_active && renderer_history_valid && !resized && !camera_cut &&
        previous_frame_index != std::numeric_limits<std::uint64_t>::max() &&
        current_frame_index == previous_frame_index + 1U;
}

bool runtime_screen_space_diffuse_gi_ring_slot_matches(
    const std::uint64_t frame_index,
    const std::uint32_t active_slot
) noexcept {
    return active_slot < render::max_frames_in_flight &&
        active_slot == render::frame_upload_slot_for_index(frame_index);
}

struct RuntimeScreenSpaceDiffuseGiPass::State final {
    render::Device* device = nullptr;
    std::unique_ptr<render::ShaderModule> trace_shader;
    std::unique_ptr<render::ShaderModule> upsample_shader;
    std::unique_ptr<render::ComputePipeline> trace_pipeline;
    std::unique_ptr<render::ComputePipeline> upsample_pipeline;
    std::unique_ptr<render::Buffer> constants;
    std::array<std::unique_ptr<render::Texture>, 2U> history;
    std::unique_ptr<render::Texture> half_depth;
    std::unique_ptr<render::Texture> output;
    std::unique_ptr<render::Texture> fallback_radiance;
    std::unique_ptr<render::Texture> fallback_guide;
    std::unique_ptr<render::Texture> fallback_motion;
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

RuntimeScreenSpaceDiffuseGiPass::RuntimeScreenSpaceDiffuseGiPass()
    : state_{std::make_unique<State>()} {}
RuntimeScreenSpaceDiffuseGiPass::~RuntimeScreenSpaceDiffuseGiPass() = default;
RuntimeScreenSpaceDiffuseGiPass::RuntimeScreenSpaceDiffuseGiPass(
    RuntimeScreenSpaceDiffuseGiPass&&
) noexcept = default;
RuntimeScreenSpaceDiffuseGiPass& RuntimeScreenSpaceDiffuseGiPass::operator=(
    RuntimeScreenSpaceDiffuseGiPass&&
) noexcept = default;

bool RuntimeScreenSpaceDiffuseGiPass::initialize(
    render::Device& device,
    std::string* const diagnostics
) {
    if (state_ == nullptr) {
        set_diagnostics(
            diagnostics,
            "Runtime screen-space diffuse-GI state is unavailable."
        );
        return false;
    }

    const bool metal = device.backend() == render::Backend::metal;
    render::ShaderModuleDesc trace_desc;
    trace_desc.stage = render::ShaderStage::compute;
    trace_desc.language = metal
        ? render::ShaderSourceLanguage::metal
        : render::ShaderSourceLanguage::hlsl;
    trace_desc.source = metal
        ? detail::screen_space_diffuse_gi_metal_source
        : detail::screen_space_diffuse_gi_hlsl_source;
    trace_desc.resources = detail::screen_space_diffuse_gi_trace_resources;
    trace_desc.entry_point = "vice_screen_space_diffuse_gi_trace_cs";
    trace_desc.debug_name = "VICE Runtime screen-space diffuse GI trace";
    auto trace_shader = device.create_shader_module(trace_desc);

    render::ShaderModuleDesc upsample_desc = trace_desc;
    upsample_desc.entry_point = "vice_screen_space_diffuse_gi_upsample_cs";
    upsample_desc.resources = detail::screen_space_diffuse_gi_upsample_resources;
    upsample_desc.debug_name = "VICE Runtime screen-space diffuse GI upsample";
    auto upsample_shader = device.create_shader_module(upsample_desc);

    render::ComputePipelineDesc trace_pipeline_desc;
    trace_pipeline_desc.compute_shader = trace_shader.get();
    trace_pipeline_desc.thread_group_size = {
        detail::screen_space_diffuse_gi_group_size,
        detail::screen_space_diffuse_gi_group_size,
        1U,
    };
    trace_pipeline_desc.debug_name = "VICE Runtime screen-space diffuse GI trace pipeline";
    auto trace_pipeline = trace_shader
        ? device.create_compute_pipeline(trace_pipeline_desc)
        : nullptr;

    render::ComputePipelineDesc upsample_pipeline_desc = trace_pipeline_desc;
    upsample_pipeline_desc.compute_shader = upsample_shader.get();
    upsample_pipeline_desc.debug_name =
        "VICE Runtime screen-space diffuse GI edge-aware upsample pipeline";
    auto upsample_pipeline = upsample_shader
        ? device.create_compute_pipeline(upsample_pipeline_desc)
        : nullptr;

    auto constants = render::create_frame_buffered_uniform(
        device,
        sizeof(RuntimeScreenSpaceDiffuseGiConstants),
        "VICE Runtime screen-space diffuse GI frame constants"
    );
    auto fallback_radiance = create_zero_texture(
        device,
        "VICE Runtime screen-space diffuse GI fallback radiance"
    );
    auto fallback_guide = create_zero_texture(
        device,
        "VICE Runtime screen-space diffuse GI fallback surface guide"
    );
    auto fallback_motion = create_zero_texture(
        device,
        "VICE Runtime screen-space diffuse GI fallback motion vectors"
    );
    if (!trace_shader || !upsample_shader || !trace_pipeline || !upsample_pipeline ||
        !constants || !fallback_radiance || !fallback_guide || !fallback_motion) {
        set_diagnostics(
            diagnostics,
            "VICE Runtime could not create screen-space diffuse-GI resources."
        );
        return false;
    }

    state_->device = &device;
    state_->trace_shader = std::move(trace_shader);
    state_->upsample_shader = std::move(upsample_shader);
    state_->trace_pipeline = std::move(trace_pipeline);
    state_->upsample_pipeline = std::move(upsample_pipeline);
    state_->constants = std::move(constants);
    state_->fallback_radiance = std::move(fallback_radiance);
    state_->fallback_guide = std::move(fallback_guide);
    state_->fallback_motion = std::move(fallback_motion);
    state_->available = true;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeScreenSpaceDiffuseGiPass::resize(
    const std::uint32_t width,
    const std::uint32_t height,
    const bool half_resolution,
    std::string* const diagnostics
) {
    if (state_ == nullptr || state_->device == nullptr || !state_->available) {
        set_diagnostics(
            diagnostics,
            "Runtime screen-space diffuse-GI pass is not ready."
        );
        return false;
    }
    if (width == 0U || height == 0U) {
        for (auto& texture : state_->history) texture.reset();
        state_->half_depth.reset();
        state_->output.reset();
        state_->width = 0U;
        state_->height = 0U;
        state_->trace_width = 0U;
        state_->trace_height = 0U;
        state_->scale = 0U;
        state_->history_valid = false;
        state_->published = false;
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    const std::uint32_t scale = half_resolution ? 2U : 1U;
    const std::uint32_t trace_width = (width + scale - 1U) / scale;
    const std::uint32_t trace_height = (height + scale - 1U) / scale;
    if (state_->history[0] && state_->history[1] && state_->half_depth &&
        state_->output && state_->width == width && state_->height == height &&
        state_->trace_width == trace_width && state_->trace_height == trace_height &&
        state_->scale == scale) {
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    auto first = create_radiance_texture(
        *state_->device,
        trace_width,
        trace_height,
        "VICE Runtime screen-space diffuse GI history 0"
    );
    auto second = create_radiance_texture(
        *state_->device,
        trace_width,
        trace_height,
        "VICE Runtime screen-space diffuse GI history 1"
    );
    auto half_depth = create_depth_texture(*state_->device, trace_width, trace_height);
    auto output = create_radiance_texture(
        *state_->device,
        width,
        height,
        "VICE Runtime screen-space diffuse GI full-resolution radiance"
    );
    if (!first || !second || !half_depth || !output) {
        set_diagnostics(
            diagnostics,
            "VICE Runtime could not allocate screen-space diffuse-GI history."
        );
        return false;
    }

    state_->history[0] = std::move(first);
    state_->history[1] = std::move(second);
    state_->half_depth = std::move(half_depth);
    state_->output = std::move(output);
    state_->width = width;
    state_->height = height;
    state_->trace_width = trace_width;
    state_->trace_height = trace_height;
    state_->scale = scale;
    state_->write_index = 0U;
    state_->history_valid = false;
    state_->published = false;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeScreenSpaceDiffuseGiPass::dispatch(
    render::CommandList& commands,
    render::Texture& camera_depth,
    render::Texture& previous_scene_color,
    render::Texture* const surface_guide,
    render::Texture* const motion_vectors,
    render::Texture* const previous_depth,
    const RuntimeScreenSpaceDiffuseGiConstants& constants,
    const std::uint64_t scene_frame_index,
    render::Texture* const environment_irradiance,
    render::Sampler* const environment_sampler,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->available || !state_->trace_pipeline ||
        !state_->upsample_pipeline || !state_->constants || !state_->history[0] ||
        !state_->history[1] || !state_->half_depth || !state_->output ||
        state_->width == 0U) {
        set_diagnostics(
            diagnostics,
            "Runtime screen-space diffuse-GI pass is not ready."
        );
        return false;
    }
    if (camera_depth.format() != render::TextureFormat::depth32_float ||
        camera_depth.width() != state_->width ||
        camera_depth.height() != state_->height ||
        previous_scene_color.width() != state_->width ||
        previous_scene_color.height() != state_->height) {
        set_diagnostics(
            diagnostics,
            "Runtime screen-space diffuse-GI frame inputs are incompatible."
        );
        return false;
    }
    // scene_frame_index is the index the scene renderer used to select and
    // wait for the active upload slot. Never derive it from temporal history.
    if (!runtime_screen_space_diffuse_gi_ring_slot_matches(
            scene_frame_index, render::frame_upload_slot()
        ) || environment_irradiance == nullptr || environment_sampler == nullptr) {
        // Skip this frame without failing it: publish nothing so the sky and
        // probe fallback stays in charge.
        state_->history_valid = false;
        state_->published = false;
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    const std::uint32_t write_index = state_->write_index;
    const std::uint32_t read_index = 1U - write_index;
    const bool history_valid = state_->history_valid &&
        constants.history_parameters[0] >= 0.5F;
    RuntimeScreenSpaceDiffuseGiConstants frame_constants = constants;
    frame_constants.history_parameters[0] = history_valid ? 1.0F : 0.0F;
    frame_constants.history_parameters[1] =
        static_cast<float>(scene_frame_index % 65536U);
    render::Texture& guide =
        surface_guide != nullptr ? *surface_guide : *state_->fallback_guide;
    render::Texture& motion =
        motion_vectors != nullptr ? *motion_vectors : *state_->fallback_motion;
    render::Texture& history = history_valid
        ? *state_->history[read_index]
        : *state_->fallback_radiance;
    render::Texture& depth_history =
        previous_depth != nullptr ? *previous_depth : camera_depth;

    // The active frame slot has already passed complete_pending_scene_slot.
    // Write its constants on every dispatch; setters never touch the ring.
    if (!state_->constants->write(
            0U,
            std::as_bytes(std::span{&frame_constants, 1U})
        ) ||
        !commands.set_compute_pipeline(*state_->trace_pipeline) ||
        !commands.set_compute_constant_buffer(
            detail::screen_space_diffuse_gi_constants_binding,
            *state_->constants,
            0U,
            sizeof(RuntimeScreenSpaceDiffuseGiConstants)
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_depth_binding,
            camera_depth
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_color_binding,
            previous_scene_color
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_guide_binding,
            guide
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_motion_binding,
            motion
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_previous_depth_binding,
            depth_history
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_history_binding,
            history
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_environment_binding,
            *environment_irradiance
        ) ||
        !commands.set_compute_sampler(
            detail::screen_space_diffuse_gi_environment_sampler_binding,
            *environment_sampler
        ) ||
        !commands.set_compute_storage_texture(
            detail::screen_space_diffuse_gi_output_binding,
            *state_->history[write_index]
        ) ||
        !commands.set_compute_storage_texture(
            detail::screen_space_diffuse_gi_half_depth_output_binding,
            *state_->half_depth
        ) ||
        !commands.dispatch(render::ComputeDispatchDesc{
            .group_count_x = dispatch_groups(state_->trace_width),
            .group_count_y = dispatch_groups(state_->trace_height),
            .group_count_z = 1U,
        })) {
        set_diagnostics(
            diagnostics,
            "VICE Runtime could not encode screen-space diffuse-GI tracing."
        );
        return false;
    }

    if (!commands.set_compute_pipeline(*state_->upsample_pipeline) ||
        !commands.set_compute_constant_buffer(
            detail::screen_space_diffuse_gi_constants_binding,
            *state_->constants,
            0U,
            sizeof(RuntimeScreenSpaceDiffuseGiConstants)
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_depth_binding,
            camera_depth
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_color_binding,
            previous_scene_color
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_guide_binding,
            guide
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_motion_binding,
            motion
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_previous_depth_binding,
            depth_history
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_history_binding,
            *state_->history[write_index]
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_half_depth_binding,
            *state_->half_depth
        ) ||
        !commands.set_compute_texture(
            detail::screen_space_diffuse_gi_environment_binding,
            *environment_irradiance
        ) ||
        !commands.set_compute_sampler(
            detail::screen_space_diffuse_gi_environment_sampler_binding,
            *environment_sampler
        ) ||
        !commands.set_compute_storage_texture(
            detail::screen_space_diffuse_gi_output_binding,
            *state_->output
        ) ||
        !commands.dispatch(render::ComputeDispatchDesc{
            .group_count_x = dispatch_groups(state_->width),
            .group_count_y = dispatch_groups(state_->height),
            .group_count_z = 1U,
        })) {
        set_diagnostics(
            diagnostics,
            "VICE Runtime could not encode edge-aware diffuse-GI upsampling."
        );
        return false;
    }

    state_->write_index = read_index;
    state_->history_valid = true;
    state_->published = true;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

void RuntimeScreenSpaceDiffuseGiPass::reset_history() noexcept {
    if (state_ != nullptr) {
        state_->history_valid = false;
        state_->published = false;
    }
}

bool RuntimeScreenSpaceDiffuseGiPass::available() const noexcept {
    return state_ != nullptr && state_->available;
}

bool RuntimeScreenSpaceDiffuseGiPass::history_valid() const noexcept {
    return state_ != nullptr && state_->history_valid;
}

render::Texture* RuntimeScreenSpaceDiffuseGiPass::radiance() const noexcept {
    return state_ == nullptr || !state_->published ? nullptr : state_->output.get();
}

} // namespace vice::runtime
