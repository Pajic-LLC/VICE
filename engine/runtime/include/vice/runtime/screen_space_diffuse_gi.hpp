#pragma once

#include <vice/math/math.hpp>
#include <vice/render/constant_ring.hpp>
#include <vice/runtime/ray_reflections.hpp>
#include <vice/runtime/visual_quality.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace vice::runtime {

struct RuntimeScreenSpaceDiffuseGiConstants final {
    float camera_position_near[4]{};
    float camera_forward_far[4]{};
    float camera_right_tan_half_fov[4]{};
    float camera_up_aspect[4]{};
    float target_size_jitter[4]{};
    float trace_parameters[4]{};
    float history_parameters[4]{};
};

static_assert(sizeof(RuntimeScreenSpaceDiffuseGiConstants) == 112U);

[[nodiscard]] std::optional<RuntimeScreenSpaceDiffuseGiConstants>
make_runtime_screen_space_diffuse_gi_constants(
    const RuntimeRayReflectionsCamera& camera,
    std::uint32_t width,
    std::uint32_t height,
    const RuntimeVisualQualitySettings& quality,
    std::uint64_t frame_index,
    bool history_valid,
    bool guide_available,
    float environment_intensity = 0.0F,
    float environment_rotation_radians = 0.0F
) noexcept;

[[nodiscard]] bool runtime_screen_space_diffuse_gi_history_is_contiguous(
    bool was_active,
    bool renderer_history_valid,
    std::uint64_t previous_frame_index,
    std::uint64_t current_frame_index,
    bool resized,
    bool camera_cut
) noexcept;

[[nodiscard]] bool runtime_screen_space_diffuse_gi_ring_slot_matches(
    std::uint64_t frame_index,
    std::uint32_t active_slot
) noexcept;

class RuntimeScreenSpaceDiffuseGiPass final {
public:
    RuntimeScreenSpaceDiffuseGiPass();
    ~RuntimeScreenSpaceDiffuseGiPass();

    RuntimeScreenSpaceDiffuseGiPass(const RuntimeScreenSpaceDiffuseGiPass&) = delete;
    RuntimeScreenSpaceDiffuseGiPass& operator=(const RuntimeScreenSpaceDiffuseGiPass&) = delete;
    RuntimeScreenSpaceDiffuseGiPass(RuntimeScreenSpaceDiffuseGiPass&&) noexcept;
    RuntimeScreenSpaceDiffuseGiPass& operator=(RuntimeScreenSpaceDiffuseGiPass&&) noexcept;

    [[nodiscard]] bool initialize(render::Device& device, std::string* diagnostics = nullptr);
    [[nodiscard]] bool resize(
        std::uint32_t width,
        std::uint32_t height,
        bool half_resolution,
        std::string* diagnostics = nullptr
    );
    [[nodiscard]] bool dispatch(
        render::CommandList& commands,
        render::Texture& camera_depth,
        render::Texture& previous_scene_color,
        render::Texture* surface_guide,
        render::Texture* motion_vectors,
        render::Texture* previous_depth,
        const RuntimeScreenSpaceDiffuseGiConstants& constants,
        std::uint64_t scene_frame_index,
        render::Texture* environment_irradiance,
        render::Sampler* environment_sampler,
        std::string* diagnostics = nullptr
    );
    void reset_history() noexcept;

    [[nodiscard]] bool available() const noexcept;
    [[nodiscard]] bool history_valid() const noexcept;
    [[nodiscard]] render::Texture* radiance() const noexcept;

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace vice::runtime
