#pragma once

#include <vice/math/math.hpp>
#include <vice/render/rhi.hpp>
#include <vice/runtime/ray_ambient_occlusion.hpp>
#include <vice/runtime/visual_quality.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace vice::runtime {

struct RuntimeScreenSpaceAmbientOcclusionConstants {
    float camera_position_near[4]{};
    float camera_forward_far[4]{};
    float camera_right_tan_half_fov[4]{};
    float camera_up_aspect[4]{};
    float target_size_jitter[4]{};
    float ao_parameters[4]{};
};

static_assert(sizeof(RuntimeScreenSpaceAmbientOcclusionConstants) == 96U);

[[nodiscard]] constexpr bool runtime_screen_space_ambient_occlusion_needed(
    const bool ray_ambient_occlusion_active,
    const bool screen_space_enabled
) noexcept {
    return screen_space_enabled && !ray_ambient_occlusion_active;
}

[[nodiscard]] float runtime_screen_space_ambient_occlusion_horizon(
    float center_linear_depth,
    float sample_linear_depth,
    float sample_distance,
    float radius
) noexcept;

[[nodiscard]] std::optional<RuntimeScreenSpaceAmbientOcclusionConstants>
make_runtime_screen_space_ambient_occlusion_constants(
    const RuntimeRayAmbientOcclusionCamera& camera,
    std::uint32_t width,
    std::uint32_t height,
    const RuntimeVisualQualitySettings& quality
) noexcept;

class RuntimeScreenSpaceAmbientOcclusionPass final {
public:
    RuntimeScreenSpaceAmbientOcclusionPass();
    ~RuntimeScreenSpaceAmbientOcclusionPass();

    RuntimeScreenSpaceAmbientOcclusionPass(const RuntimeScreenSpaceAmbientOcclusionPass&) = delete;
    RuntimeScreenSpaceAmbientOcclusionPass& operator=(
        const RuntimeScreenSpaceAmbientOcclusionPass&
    ) = delete;
    RuntimeScreenSpaceAmbientOcclusionPass(RuntimeScreenSpaceAmbientOcclusionPass&&) noexcept;
    RuntimeScreenSpaceAmbientOcclusionPass& operator=(
        RuntimeScreenSpaceAmbientOcclusionPass&&
    ) noexcept;

    [[nodiscard]] bool initialize(render::Device& device, std::string* diagnostics = nullptr);
    [[nodiscard]] bool resize(
        std::uint32_t width,
        std::uint32_t height,
        std::string* diagnostics = nullptr
    );
    [[nodiscard]] bool dispatch(
        render::CommandList& commands,
        render::Texture& camera_depth,
        const RuntimeScreenSpaceAmbientOcclusionConstants& constants,
        std::string* diagnostics = nullptr
    );

    [[nodiscard]] bool available() const noexcept;
    [[nodiscard]] render::Texture* visibility() const noexcept;

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace vice::runtime
