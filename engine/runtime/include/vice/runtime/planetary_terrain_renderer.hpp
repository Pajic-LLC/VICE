#pragma once

#include <vice/math/math.hpp>
#include <vice/render/rhi.hpp>
#include <vice/world/planetary_body.hpp>
#include <vice/runtime/planetary_terrain_gpu.hpp>
#include <vice/runtime/weather.hpp>

#include <cstddef>
#include <cstdint>
#include <array>
#include <memory>
#include <span>
#include <string>

namespace vice::runtime {

struct PlanetaryTerrainRenderSettings {
    std::uint32_t maximum_draw_tiles = 256U;
    double maximum_camera_relative_anchor_m = 20'000'000.0;
};

struct PlanetaryAtmosphereGpuResources {
    render::Texture* transmittance = nullptr;
    render::Texture* multiscatter = nullptr;
    bool lut_enabled = false;
};

class PlanetaryAtmosphereGpuCache final {
public:
    [[nodiscard]] bool update(
        render::Device& device,
        float planet_radius_m,
        float normalized_turbidity,
        RenderQualityTier tier,
        bool spherical,
        std::string* diagnostics = nullptr
    );
    [[nodiscard]] PlanetaryAtmosphereGpuResources current() const noexcept;
    [[nodiscard]] std::size_t allocated_texture_count() const noexcept;
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }
    void reset() noexcept;

private:
    render::Device* device_ = nullptr;
    std::array<std::unique_ptr<render::Texture>, render::max_frames_in_flight> transmittance_{};
    std::array<std::unique_ptr<render::Texture>, render::max_frames_in_flight> multiscatter_{};
    std::array<float, render::max_frames_in_flight> radius_m_{};
    std::array<float, render::max_frames_in_flight> turbidity_{};
    std::array<RenderQualityTier, render::max_frames_in_flight> tier_{};
    std::uint64_t generation_ = 0U;
};

// Weather and cloud shadow inputs for the terrain HDR pass, bound as a
// separate constant buffer (b1 / Metal buffer 1). Layout matches the PBR
// scene frame weather block so terrain receives the same cloud shadow.
struct PlanetaryTerrainWeather {
    RenderQualityTier atmosphere_tier = RenderQualityTier::medium;
    std::array<float, 4> cloud_shadow_parameters{};
    std::array<float, 4> cloud_shadow_animation{};
    std::array<float, 4> cloud_shadow_camera{};
    std::array<std::array<float, 4>, runtime_weather_layer_count> weather_layer_parameters{};
    std::array<std::array<float, 4>, runtime_weather_layer_count> weather_layer_shape{};
    std::array<std::array<float, 4>, runtime_weather_layer_count> weather_layer_origin{};
    std::array<float, 4> weather_environment_parameters{};
    std::array<float, 4> weather_planet_center{};
    render::Texture* atmosphere_transmittance = nullptr;
    render::Texture* atmosphere_multiscatter = nullptr;

    // Four cascades use the same camera-relative matrices, split distances,
    // contact-hardening parameters and depth maps as the main PBR receiver.
    std::array<math::Mat4, 4> sun_shadow_view_projection{};
    std::array<float, 4> sun_shadow_cascade_splits{};
    std::array<float, 4> sun_shadow_metadata{};
    std::array<float, 4> sun_shadow_quality_parameters{};
    std::array<float, 4> sky_irradiance{};
    // x: soil moisture, y: canopy wetness, z: persistent snow cover, w: surface ice.
    std::array<float, 4> surface_state_parameters{};
    std::array<render::Texture*, 4> sun_shadow_maps{};
    render::Texture* cloud_volume = nullptr;
};

struct PlanetaryTerrainMaterial {
    math::Vec3 base_color{0.32F, 0.34F, 0.30F};
    float roughness = 0.82F;
    math::Vec3 sun_direction_camera{0.0F, 1.0F, 0.0F};
    float sun_intensity = 1.0F;
    math::Vec3 sun_color{1.0F, 0.96F, 0.88F};
    float ambient_intensity = 0.12F;
};

// clip_from_camera is projection-only. world_to_camera_rotation must contain
// camera orientation but no translation. The camera origin is supplied as a
// double-precision GlobalPosition so tile anchors are rebased before float math.
struct PlanetaryTerrainCameraFrame {
    world::GlobalPosition camera_position{};
    math::Mat4 clip_from_camera = math::identity();
    math::Mat4 world_to_camera_rotation = math::identity();
};

struct PlanetaryTerrainRenderResult {
    std::size_t drawn_tiles = 0U;
    std::size_t missing_gpu_tiles = 0U;
    std::uint64_t triangles = 0U;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

// Draws cached planetary terrain inside an already-open HDR color/depth pass.
// Callers provide a camera-relative projection frame and one body pose. The
// renderer rebases each tile anchor in double precision, then records float
// camera-space transforms and indexed draws. It owns its shader/pipeline and
// frame-buffered constant rings; the Device must outlive this object.
// Uses the runtime's weather, cascaded contact-hardening shadows and cached atmospheric LUTs.
class PlanetaryTerrainRenderer final {
public:
    explicit PlanetaryTerrainRenderer(PlanetaryTerrainRenderSettings settings = {});
    ~PlanetaryTerrainRenderer();

    PlanetaryTerrainRenderer(const PlanetaryTerrainRenderer&) = delete;
    PlanetaryTerrainRenderer& operator=(const PlanetaryTerrainRenderer&) = delete;
    PlanetaryTerrainRenderer(PlanetaryTerrainRenderer&&) noexcept = default;
    PlanetaryTerrainRenderer& operator=(PlanetaryTerrainRenderer&&) noexcept = default;

    [[nodiscard]] bool initialize(
        render::Device& device,
        render::TextureFormat color_format,
        std::string* diagnostics = nullptr
    );

    [[nodiscard]] bool valid() const noexcept;

    // The caller must have begun the destination HDR render pass and must have
    // set the frame upload slot for the current in-flight frame. LUT uploads are
    // profile-cached and only occur after an atmosphere parameter change.
    [[nodiscard]] PlanetaryTerrainRenderResult draw(
        render::CommandList& commands,
        const PlanetaryTerrainGpuCache& cache,
        std::span<const world::PlanetaryTerrainTileId> draw_tiles,
        const world::PlanetaryBodyDesc& body,
        const world::PlanetaryBodyPose& pose,
        const PlanetaryTerrainCameraFrame& camera,
        const PlanetaryTerrainMaterial& material = {},
        const PlanetaryTerrainWeather* weather = nullptr
    );

    // Records terrain depth into the scene depth prepass for temporal consumers.
    [[nodiscard]] PlanetaryTerrainRenderResult draw_depth(
        render::CommandList& commands,
        const PlanetaryTerrainGpuCache& cache,
        std::span<const world::PlanetaryTerrainTileId> draw_tiles,
        const world::PlanetaryBodyDesc& body,
        const world::PlanetaryBodyPose& pose,
        const PlanetaryTerrainCameraFrame& camera
    );

    // Records terrain reprojection into an already-open motion-vector pass.
    [[nodiscard]] PlanetaryTerrainRenderResult draw_motion_vectors(
        render::CommandList& commands,
        const PlanetaryTerrainGpuCache& cache,
        std::span<const world::PlanetaryTerrainTileId> draw_tiles,
        const world::PlanetaryBodyDesc& body,
        const world::PlanetaryBodyPose& pose,
        const PlanetaryTerrainCameraFrame& camera,
        const world::PlanetaryBodyDesc& previous_body,
        const world::PlanetaryBodyPose& previous_pose,
        const PlanetaryTerrainCameraFrame& previous_camera
    );

    [[nodiscard]] std::uint32_t maximum_draw_tiles() const noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vice::runtime
