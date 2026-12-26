#pragma once

#include <vice/render/rhi.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace vice::runtime {

struct RuntimeRayAmbientOcclusionTemporalConstants {
    float target_size_history[4]{};
    float rejection_parameters[4]{};
};

static_assert(sizeof(RuntimeRayAmbientOcclusionTemporalConstants) == 32U);

[[nodiscard]] float runtime_ray_ambient_occlusion_temporal_history_weight(
    float base_history_weight,
    float velocity_x,
    float velocity_y,
    float motion_rejection,
    bool history_valid
) noexcept;

// Metric previous-view depth in metres (motion.z and reconstructed history),
// not nonlinear device depth. Keep a bounded tolerance at distant silhouettes.
[[nodiscard]] bool runtime_ray_ambient_occlusion_temporal_depth_accept(
    float expected_view_distance,
    float history_view_distance,
    float relative_depth_threshold = 0.015F
) noexcept;

[[nodiscard]] float runtime_ray_ambient_occlusion_temporal_clamp_history(
    float history_visibility,
    float neighborhood_min,
    float neighborhood_max
) noexcept;

[[nodiscard]] std::optional<RuntimeRayAmbientOcclusionTemporalConstants>
make_runtime_ray_ambient_occlusion_temporal_constants(
    std::uint32_t width,
    std::uint32_t height,
    bool history_valid,
    float base_history_weight = 0.88F,
    float relative_depth_threshold = 0.015F,
    float motion_rejection = 32.0F,
    float near_plane = 0.05F,
    float far_plane = 1000.0F
) noexcept;

class RuntimeRayAmbientOcclusionTemporalPass final {
public:
    RuntimeRayAmbientOcclusionTemporalPass();
    ~RuntimeRayAmbientOcclusionTemporalPass();

    RuntimeRayAmbientOcclusionTemporalPass(const RuntimeRayAmbientOcclusionTemporalPass&) = delete;
    RuntimeRayAmbientOcclusionTemporalPass& operator=(const RuntimeRayAmbientOcclusionTemporalPass&) = delete;
    RuntimeRayAmbientOcclusionTemporalPass(RuntimeRayAmbientOcclusionTemporalPass&&) noexcept;
    RuntimeRayAmbientOcclusionTemporalPass& operator=(RuntimeRayAmbientOcclusionTemporalPass&&) noexcept;

    [[nodiscard]] bool initialize(
        render::Device& device,
        const std::filesystem::path& shader_manifest,
        std::string* diagnostics = nullptr
    );

    [[nodiscard]] bool resize(
        std::uint32_t width,
        std::uint32_t height,
        std::string* diagnostics = nullptr
    );

    [[nodiscard]] bool dispatch(
        render::CommandList& commands,
        render::Texture& current_visibility,
        render::Texture& motion_vectors,
        render::Texture& current_depth,
        render::Texture& previous_depth,
        const RuntimeRayAmbientOcclusionTemporalConstants& constants,
        std::uint64_t frame_index,
        std::string* diagnostics = nullptr
    );

    [[nodiscard]] bool available() const noexcept;
    [[nodiscard]] render::Texture* visibility() const noexcept;

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace vice::runtime
