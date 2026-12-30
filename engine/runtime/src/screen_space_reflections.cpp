#include <vice/runtime/screen_space_reflections.hpp>

#include "screen_space_reflections_shaders.hpp"
#include <vice/render/constant_ring.hpp>

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>

namespace vice::runtime {
namespace {

void set_diagnostics(std::string* const diagnostics, std::string message) {
    if (diagnostics != nullptr) *diagnostics = std::move(message);
}

[[nodiscard]] std::uint32_t dispatch_groups(const std::uint32_t extent) noexcept {
    return (extent + detail::screen_space_reflections_group_size - 1U) /
        detail::screen_space_reflections_group_size;
}

[[nodiscard]] std::unique_ptr<render::Texture> create_radiance_texture(
    render::Device& device,
    const std::uint32_t width,
    const std::uint32_t height,
    const char* debug_name
) {
    render::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = render::TextureFormat::rgba16_float;
    desc.usage = render::TextureUsage::sampled | render::TextureUsage::storage;
    desc.debug_name = debug_name;
    return device.create_texture(desc);
}

} // namespace

bool runtime_screen_space_reflections_eligible(
    const float roughness,
    const float max_roughness
) noexcept {
    return std::isfinite(roughness) && std::isfinite(max_roughness) &&
        roughness >= 0.0F && max_roughness > 0.0F && roughness <= max_roughness;
}

float runtime_screen_space_reflections_edge_confidence(
    const float hit_u,
    const float hit_v
) noexcept {
    if (!std::isfinite(hit_u) || !std::isfinite(hit_v)) return 0.0F;
    const float edge = std::min(std::min(hit_u, hit_v), std::min(1.0F - hit_u, 1.0F - hit_v));
    return std::clamp(edge * 12.0F, 0.0F, 1.0F);
}

std::optional<RuntimeScreenSpaceReflectionsConstants>
make_runtime_screen_space_reflections_constants(
    const RuntimeRayReflectionsCamera& camera,
    const std::uint32_t width,
    const std::uint32_t height,
    const RuntimeVisualQualitySettings& quality,
    const std::uint32_t frame_index,
    const bool history_valid,
    const bool guide_available,
    const bool half_resolution,
    const math::Mat4& previous_view_projection
) noexcept {
    if (width == 0U || height == 0U || camera.near_plane <= 0.0F ||
        camera.far_plane <= camera.near_plane || camera.vertical_fov_radians <= 0.0F ||
        camera.aspect_ratio <= 0.0F) {
        return std::nullopt;
    }
    const math::Vec3 forward = math::normalize(camera.forward);
    const math::Vec3 up_input = math::normalize(camera.up);
    const math::Vec3 right_raw = math::cross(forward, up_input);
    if (math::dot(right_raw, right_raw) < 1.0e-8F) return std::nullopt;
    const math::Vec3 right = math::normalize(right_raw);
    const math::Vec3 up = math::normalize(math::cross(right, forward));
    const float tan_half_fov = std::tan(camera.vertical_fov_radians * 0.5F);
    if (!std::isfinite(tan_half_fov) || tan_half_fov <= 0.0F) return std::nullopt;

    const std::uint32_t scale = half_resolution ? 2U : 1U;
    RuntimeScreenSpaceReflectionsConstants constants{};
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
    constants.trace_parameters[0] = static_cast<float>(quality.ssr_step_count);
    constants.trace_parameters[1] = quality.ssr_max_roughness;
    constants.trace_parameters[2] = guide_available ? 1.0F : 0.0F;
    constants.trace_parameters[3] = static_cast<float>(scale);
    constants.history_parameters[0] = history_valid ? 1.0F : 0.0F;
    constants.history_parameters[1] = static_cast<float>(frame_index);
    constants.history_parameters[2] = static_cast<float>(width);
    constants.history_parameters[3] = static_cast<float>(height);
    constants.camera_position[0] = camera.position.x;
    constants.camera_position[1] = camera.position.y;
    constants.camera_position[2] = camera.position.z;
    constants.camera_position[3] = history_valid ? 1.0F : 0.0F;
    for (std::size_t index = 0; index < 16U; ++index) {
        constants.previous_view_projection[index] = previous_view_projection.values[index];
    }
    return constants;
}

struct RuntimeScreenSpaceReflectionsPass::State {
    render::Device* device = nullptr;
    std::unique_ptr<render::ShaderModule> shader;
    std::unique_ptr<render::ComputePipeline> pipeline;
    std::unique_ptr<render::Buffer> constants;
    std::unique_ptr<render::Texture> radiance[2];
    std::unique_ptr<render::Texture> fallback_radiance;
    std::unique_ptr<render::Texture> fallback_guide;
    std::unique_ptr<render::Texture> fallback_motion;
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    std::uint32_t output_width = 0U;
    std::uint32_t output_height = 0U;
    std::uint32_t write_index = 0U;
    bool history_valid = false;
    bool published = false;
    bool available = false;
};

RuntimeScreenSpaceReflectionsPass::RuntimeScreenSpaceReflectionsPass()
    : state_{std::make_unique<State>()} {}
RuntimeScreenSpaceReflectionsPass::~RuntimeScreenSpaceReflectionsPass() = default;
RuntimeScreenSpaceReflectionsPass::RuntimeScreenSpaceReflectionsPass(
    RuntimeScreenSpaceReflectionsPass&&
) noexcept = default;
RuntimeScreenSpaceReflectionsPass& RuntimeScreenSpaceReflectionsPass::operator=(
    RuntimeScreenSpaceReflectionsPass&&
) noexcept = default;

bool RuntimeScreenSpaceReflectionsPass::initialize(
    render::Device& device,
    std::string* const diagnostics
) {
    if (state_ == nullptr) {
        set_diagnostics(diagnostics, "Runtime screen-space reflection state is unavailable.");
        return false;
    }
    const bool metal = device.backend() == render::Backend::metal;
    render::ShaderModuleDesc shader_desc;
    shader_desc.stage = render::ShaderStage::compute;
    shader_desc.language = metal
        ? render::ShaderSourceLanguage::metal
        : render::ShaderSourceLanguage::hlsl;
    shader_desc.source = metal
        ? detail::screen_space_reflections_metal_source
        : detail::screen_space_reflections_hlsl_source;
    shader_desc.resources = detail::screen_space_reflections_resources;
    shader_desc.entry_point = "vice_screen_space_reflections_cs";
    shader_desc.debug_name = "VICE Runtime screen-space reflections";
    auto shader = device.create_shader_module(shader_desc);

    render::ComputePipelineDesc pipeline_desc;
    pipeline_desc.compute_shader = shader.get();
    pipeline_desc.thread_group_size = {
        detail::screen_space_reflections_group_size,
        detail::screen_space_reflections_group_size,
        1U,
    };
    pipeline_desc.debug_name = "VICE Runtime screen-space reflection pipeline";
    auto pipeline = shader ? device.create_compute_pipeline(pipeline_desc) : nullptr;
    auto constants = render::create_frame_buffered_uniform(
        device,
        sizeof(RuntimeScreenSpaceReflectionsConstants),
        "VICE Runtime screen-space reflection constants"
    );
    auto fallback_radiance = create_radiance_texture(
        device, 1U, 1U, "VICE Runtime screen-space reflection fallback radiance"
    );
    render::TextureDesc guide_desc;
    guide_desc.width = 1U;
    guide_desc.height = 1U;
    guide_desc.format = render::TextureFormat::rgba16_float;
    guide_desc.usage = render::TextureUsage::sampled;
    guide_desc.debug_name = "VICE Runtime screen-space reflection fallback guide";
    auto fallback_guide = device.create_texture(guide_desc);
    auto fallback_motion = device.create_texture(guide_desc);
    if (!shader || !pipeline || !constants || !fallback_radiance || !fallback_guide ||
        !fallback_motion) {
        set_diagnostics(
            diagnostics,
            "VICE Runtime could not create screen-space reflection resources."
        );
        return false;
    }

    state_->device = &device;
    state_->shader = std::move(shader);
    state_->pipeline = std::move(pipeline);
    state_->constants = std::move(constants);
    state_->fallback_radiance = std::move(fallback_radiance);
    state_->fallback_guide = std::move(fallback_guide);
    state_->fallback_motion = std::move(fallback_motion);
    state_->available = true;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeScreenSpaceReflectionsPass::resize(
    const std::uint32_t width,
    const std::uint32_t height,
    const bool half_resolution,
    std::string* const diagnostics
) {
    if (state_ == nullptr || state_->device == nullptr || !state_->available) {
        set_diagnostics(diagnostics, "Runtime screen-space reflection pass is not ready.");
        return false;
    }
    if (width == 0U || height == 0U) {
        state_->radiance[0].reset();
        state_->radiance[1].reset();
        state_->width = 0U;
        state_->height = 0U;
        state_->history_valid = false;
        state_->published = false;
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }
    const std::uint32_t output_width = width;
    const std::uint32_t output_height = height;
    (void)half_resolution;
    if (state_->radiance[0] && state_->radiance[1] && state_->width == width &&
        state_->height == height && state_->output_width == output_width &&
        state_->output_height == output_height) {
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }
    auto first = create_radiance_texture(
        *state_->device, output_width, output_height,
        "VICE Runtime screen-space reflection radiance 0"
    );
    auto second = create_radiance_texture(
        *state_->device, output_width, output_height,
        "VICE Runtime screen-space reflection radiance 1"
    );
    if (!first || !second) {
        set_diagnostics(diagnostics, "VICE Runtime could not allocate screen-space reflections.");
        return false;
    }
    state_->radiance[0] = std::move(first);
    state_->radiance[1] = std::move(second);
    state_->width = width;
    state_->height = height;
    state_->output_width = output_width;
    state_->output_height = output_height;
    state_->write_index = 0U;
    state_->history_valid = false;
    state_->published = false;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeScreenSpaceReflectionsPass::dispatch(
    render::CommandList& commands,
    render::Texture& camera_depth,
    render::Texture& previous_scene_color,
    render::Texture* const surface_guide,
    render::Texture* const motion_vectors,
    render::Texture* const previous_depth,
    const RuntimeScreenSpaceReflectionsConstants& constants,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->available || !state_->pipeline || !state_->constants ||
        !state_->radiance[0] || !state_->radiance[1] || state_->width == 0U) {
        set_diagnostics(diagnostics, "Runtime screen-space reflection pass is not ready.");
        return false;
    }
    if (camera_depth.format() != render::TextureFormat::depth32_float ||
        camera_depth.width() != state_->width || camera_depth.height() != state_->height) {
        set_diagnostics(diagnostics, "Runtime screen-space reflection depth source is incompatible.");
        return false;
    }

    const std::uint32_t write_index = state_->write_index;
    const std::uint32_t read_index = 1U - write_index;
    render::Texture& guide = surface_guide != nullptr ? *surface_guide : *state_->fallback_guide;
    render::Texture& motion = motion_vectors != nullptr ? *motion_vectors : *state_->fallback_motion;
    render::Texture& history_depth = previous_depth != nullptr ? *previous_depth : camera_depth;
    render::Texture& history = state_->history_valid
        ? *state_->radiance[read_index]
        : *state_->fallback_radiance;

    // Ring slots are written every frame after the scene renderer waits for
    // the active upload slot. Setters only store requested quality state.
    if (!state_->constants->write(0U, std::as_bytes(std::span{&constants, 1})) ||
        !commands.set_compute_pipeline(*state_->pipeline) ||
        !commands.set_compute_constant_buffer(
            detail::screen_space_reflections_constants_binding,
            *state_->constants,
            0U,
            sizeof(RuntimeScreenSpaceReflectionsConstants)
        ) ||
        !commands.set_compute_texture(detail::screen_space_reflections_depth_binding, camera_depth) ||
        !commands.set_compute_texture(
            detail::screen_space_reflections_color_binding, previous_scene_color
        ) ||
        !commands.set_compute_texture(detail::screen_space_reflections_guide_binding, guide) ||
        !commands.set_compute_texture(detail::screen_space_reflections_motion_binding, motion) ||
        !commands.set_compute_texture(
            detail::screen_space_reflections_previous_depth_binding, history_depth
        ) ||
        !commands.set_compute_texture(detail::screen_space_reflections_history_binding, history) ||
        !commands.set_compute_storage_texture(
            detail::screen_space_reflections_output_binding, *state_->radiance[write_index]
        ) ||
        !commands.dispatch(render::ComputeDispatchDesc{
            .group_count_x = dispatch_groups(
                constants.trace_parameters[3] >= 1.5F
                    ? (state_->width + 1U) / 2U
                    : state_->width
            ),
            .group_count_y = dispatch_groups(
                constants.trace_parameters[3] >= 1.5F
                    ? (state_->height + 1U) / 2U
                    : state_->height
            ),
            .group_count_z = 1U,
        })) {
        set_diagnostics(diagnostics, "VICE Runtime could not encode screen-space reflections.");
        return false;
    }
    state_->write_index = read_index;
    state_->history_valid = constants.history_parameters[0] >= 0.5F;
    state_->published = constants.camera_position[3] >= 0.5F;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

void RuntimeScreenSpaceReflectionsPass::reset_history() noexcept {
    if (state_ != nullptr) {
        state_->history_valid = false;
        state_->published = false;
    }
}

void RuntimeScreenSpaceReflectionsPass::unpublish() noexcept {
    if (state_ != nullptr) state_->published = false;
}

bool RuntimeScreenSpaceReflectionsPass::available() const noexcept {
    return state_ != nullptr && state_->available;
}

render::Texture* RuntimeScreenSpaceReflectionsPass::radiance() const noexcept {
    if (state_ == nullptr || !state_->published) return nullptr;
    return state_->radiance[1U - state_->write_index].get();
}

render::Texture* RuntimeScreenSpaceReflectionsPass::fallback_radiance() const noexcept {
    return state_ == nullptr ? nullptr : state_->fallback_radiance.get();
}

render::Texture* RuntimeScreenSpaceReflectionsPass::fallback_guide() const noexcept {
    return state_ == nullptr ? nullptr : state_->fallback_guide.get();
}

} // namespace vice::runtime