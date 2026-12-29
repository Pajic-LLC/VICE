#pragma once

#include <vice/math/math.hpp>
#include <vice/render/rhi.hpp>
#include <vice/runtime/ray_reflections.hpp>
#include <vice/runtime/visual_quality.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace vice::runtime {

struct RuntimeScreenSpaceReflectionsConstants {
    float camera_position_near[4]{};
    float camera_forward_far[4]{};
    float camera_right_tan_half_fov[4]{};
    float camera_up_aspect[4]{};
    float target_size_jitter[4]{};
    float trace_parameters[4]{};
    float history_parameters[4]{};
    float camera_position[4]{};
    float previous_view_projection[16]{};
};

static_assert(sizeof(RuntimeScreenSpaceReflectionsConstants) == 192U);

[[nodiscard]] constexpr bool runtime_screen_space_reflections_needed(
    const bool ray_reflections_active,
    const bool screen_space_enabled
) noexcept {
    return screen_space_enabled && !ray_reflections_active;
}

[[nodiscard]] bool runtime_screen_space_reflections_eligible(
    float roughness,
    float max_roughness
) noexcept;

[[nodiscard]] float runtime_screen_space_reflections_edge_confidence(
    float hit_u,
    float hit_v
) noexcept;

[[nodiscard]] std::optional<RuntimeScreenSpaceReflectionsConstants>
make_runtime_screen_space_reflections_constants(
    const RuntimeRayReflectionsCamera& camera,
    std::uint32_t width,
    std::uint32_t height,
    const RuntimeVisualQualitySettings& quality,
    std::uint32_t frame_index,
    bool history_valid,
    bool guide_available,
    bool half_resolution,
    const math::Mat4& previous_view_projection
) noexcept;

class RuntimeScreenSpaceReflectionsPass final {
public:
    RuntimeScreenSpaceReflectionsPass();
    ~RuntimeScreenSpaceReflectionsPass();

    RuntimeScreenSpaceReflectionsPass(const RuntimeScreenSpaceReflectionsPass&) = delete;
    RuntimeScreenSpaceReflectionsPass& operator=(
        const RuntimeScreenSpaceReflectionsPass&
    ) = delete;
    RuntimeScreenSpaceReflectionsPass(RuntimeScreenSpaceReflectionsPass&&) noexcept;
    RuntimeScreenSpaceReflectionsPass& operator=(
        RuntimeScreenSpaceReflectionsPass&&
    ) noexcept;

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
        const RuntimeScreenSpaceReflectionsConstants& constants,
        std::string* diagnostics = nullptr
    );
    void reset_history() noexcept;
    void unpublish() noexcept;

    [[nodiscard]] bool available() const noexcept;
    [[nodiscard]] render::Texture* radiance() const noexcept;
    [[nodiscard]] render::Texture* fallback_radiance() const noexcept;
    [[nodiscard]] render::Texture* fallback_guide() const noexcept;

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace vice::runtime