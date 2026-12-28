#include <vice/runtime/screen_space_ambient_occlusion.hpp>

#include "screen_space_ambient_occlusion_shaders.hpp"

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
    return (extent + detail::screen_space_ao_group_size - 1U) /
        detail::screen_space_ao_group_size;
}

} // namespace

float runtime_screen_space_ambient_occlusion_horizon(
    const float center_linear_depth,
    const float sample_linear_depth,
    const float sample_distance,
    const float radius
) noexcept {
    if (!std::isfinite(center_linear_depth) || !std::isfinite(sample_linear_depth) ||
        !std::isfinite(sample_distance) || !std::isfinite(radius) ||
        center_linear_depth <= 0.0F || sample_distance <= 0.0F || radius <= 0.0F) {
        return 0.0F;
    }
    const float closer = center_linear_depth - sample_linear_depth;
    if (closer <= 0.0F) return 0.0F;
    const float range = std::clamp(1.0F - sample_distance / (radius * 2.4F), 0.0F, 1.0F);
    return std::clamp((closer / std::max(sample_distance, 0.0001F)) * range, 0.0F, 1.0F);
}

std::optional<RuntimeScreenSpaceAmbientOcclusionConstants>
make_runtime_screen_space_ambient_occlusion_constants(
    const RuntimeRayAmbientOcclusionCamera& camera,
    const std::uint32_t width,
    const std::uint32_t height,
    const RuntimeVisualQualitySettings& quality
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

    RuntimeScreenSpaceAmbientOcclusionConstants constants{};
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
    constants.ao_parameters[0] = quality.ssao_radius_meters;
    constants.ao_parameters[1] = quality.ssao_intensity;
    constants.ao_parameters[2] = static_cast<float>(quality.ssao_slice_count);
    constants.ao_parameters[3] = static_cast<float>(quality.ssao_step_count);
    return constants;
}

struct RuntimeScreenSpaceAmbientOcclusionPass::State {
    render::Device* device = nullptr;
    std::unique_ptr<render::ShaderModule> shader;
    std::unique_ptr<render::ComputePipeline> pipeline;
    std::unique_ptr<render::Buffer> constants;
    std::unique_ptr<render::Texture> visibility;
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    bool available = false;
};

RuntimeScreenSpaceAmbientOcclusionPass::RuntimeScreenSpaceAmbientOcclusionPass()
    : state_{std::make_unique<State>()} {}
RuntimeScreenSpaceAmbientOcclusionPass::~RuntimeScreenSpaceAmbientOcclusionPass() = default;
RuntimeScreenSpaceAmbientOcclusionPass::RuntimeScreenSpaceAmbientOcclusionPass(
    RuntimeScreenSpaceAmbientOcclusionPass&&
) noexcept = default;
RuntimeScreenSpaceAmbientOcclusionPass& RuntimeScreenSpaceAmbientOcclusionPass::operator=(
    RuntimeScreenSpaceAmbientOcclusionPass&&
) noexcept = default;

bool RuntimeScreenSpaceAmbientOcclusionPass::initialize(
    render::Device& device,
    std::string* const diagnostics
) {
    if (state_ == nullptr) {
        set_diagnostics(diagnostics, "Runtime screen-space ambient-occlusion state is unavailable.");
        return false;
    }
    const bool metal = device.backend() == render::Backend::metal;
    render::ShaderModuleDesc shader_desc;
    shader_desc.stage = render::ShaderStage::compute;
    shader_desc.language = metal
        ? render::ShaderSourceLanguage::metal
        : render::ShaderSourceLanguage::hlsl;
    shader_desc.source = metal
        ? detail::screen_space_ao_metal_source
        : detail::screen_space_ao_hlsl_source;
    shader_desc.resources = detail::screen_space_ao_resources;
    shader_desc.entry_point = "vice_runtime_ssao_cs";
    shader_desc.debug_name = "VICE Runtime screen-space ambient occlusion";
    auto shader = device.create_shader_module(shader_desc);

    render::ComputePipelineDesc pipeline_desc;
    pipeline_desc.compute_shader = shader.get();
    pipeline_desc.thread_group_size = {
        detail::screen_space_ao_group_size,
        detail::screen_space_ao_group_size,
        1U,
    };
    pipeline_desc.debug_name = "VICE Runtime screen-space ambient-occlusion pipeline";
    auto pipeline = shader ? device.create_compute_pipeline(pipeline_desc) : nullptr;

    render::BufferDesc constants_desc;
    constants_desc.size = sizeof(RuntimeScreenSpaceAmbientOcclusionConstants);
    constants_desc.usage = render::BufferUsage::uniform;
    constants_desc.memory = render::MemoryLocation::cpu_to_gpu;
    constants_desc.debug_name = "VICE Runtime screen-space ambient-occlusion constants";
    auto constants = device.create_buffer(constants_desc);
    if (!shader || !pipeline || !constants) {
        set_diagnostics(
            diagnostics,
            "VICE Runtime could not create screen-space ambient-occlusion resources."
        );
        return false;
    }

    state_->device = &device;
    state_->shader = std::move(shader);
    state_->pipeline = std::move(pipeline);
    state_->constants = std::move(constants);
    state_->available = true;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeScreenSpaceAmbientOcclusionPass::resize(
    const std::uint32_t width,
    const std::uint32_t height,
    std::string* const diagnostics
) {
    if (state_ == nullptr || state_->device == nullptr || !state_->available) {
        set_diagnostics(diagnostics, "Runtime screen-space ambient-occlusion pass is not ready.");
        return false;
    }
    if (width == 0U || height == 0U) {
        state_->visibility.reset();
        state_->width = 0U;
        state_->height = 0U;
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }
    if (state_->visibility && state_->width == width && state_->height == height) {
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }
    render::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = render::TextureFormat::r32_float;
    desc.usage = render::TextureUsage::sampled | render::TextureUsage::storage;
    desc.debug_name = "VICE Runtime screen-space ambient-occlusion visibility";
    auto visibility = state_->device->create_texture(desc);
    if (!visibility) {
        set_diagnostics(
            diagnostics,
            "VICE Runtime could not allocate screen-space ambient-occlusion visibility."
        );
        return false;
    }
    state_->visibility = std::move(visibility);
    state_->width = width;
    state_->height = height;
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeScreenSpaceAmbientOcclusionPass::dispatch(
    render::CommandList& commands,
    render::Texture& camera_depth,
    const RuntimeScreenSpaceAmbientOcclusionConstants& constants,
    std::string* const diagnostics
) {
    if (state_ == nullptr || !state_->available || !state_->pipeline || !state_->constants ||
        !state_->visibility || state_->width == 0U || state_->height == 0U) {
        set_diagnostics(diagnostics, "Runtime screen-space ambient-occlusion pass is not ready.");
        return false;
    }
    if (camera_depth.format() != render::TextureFormat::depth32_float ||
        camera_depth.width() != state_->width || camera_depth.height() != state_->height) {
        set_diagnostics(
            diagnostics,
            "Runtime screen-space ambient-occlusion depth source is incompatible."
        );
        return false;
    }
    if (!state_->constants->write(0U, std::as_bytes(std::span{&constants, 1})) ||
        !commands.set_compute_pipeline(*state_->pipeline) ||
        !commands.set_compute_constant_buffer(
            detail::screen_space_ao_constants_binding,
            *state_->constants,
            0U,
            sizeof(RuntimeScreenSpaceAmbientOcclusionConstants)
        ) ||
        !commands.set_compute_texture(detail::screen_space_ao_depth_binding, camera_depth) ||
        !commands.set_compute_storage_texture(
            detail::screen_space_ao_visibility_binding, *state_->visibility
        ) ||
        !commands.dispatch(render::ComputeDispatchDesc{
            .group_count_x = dispatch_groups(state_->width),
            .group_count_y = dispatch_groups(state_->height),
            .group_count_z = 1U,
        })) {
        set_diagnostics(diagnostics, "VICE Runtime could not encode screen-space ambient occlusion.");
        return false;
    }
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool RuntimeScreenSpaceAmbientOcclusionPass::available() const noexcept {
    return state_ != nullptr && state_->available;
}

render::Texture* RuntimeScreenSpaceAmbientOcclusionPass::visibility() const noexcept {
    return state_ == nullptr ? nullptr : state_->visibility.get();
}

} // namespace vice::runtime
