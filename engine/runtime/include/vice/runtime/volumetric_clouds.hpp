#pragma once

#include <vice/math/math.hpp>
#include <vice/render/rhi.hpp>
#include <vice/runtime/weather.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace vice::runtime {

struct RuntimeVolumetricCloudView {
    double camera_x = 0.0;
    double camera_y = 0.0;
    double camera_z = 0.0;
    math::Vec3 forward{0.0F, 0.0F, -1.0F};
    math::Vec3 right{1.0F, 0.0F, 0.0F};
    math::Vec3 up{0.0F, 1.0F, 0.0F};
    math::Vec3 sun_direction{0.0F, 1.0F, 0.0F};
    math::Vec3 sun_color{1.0F, 1.0F, 1.0F};
    float sun_intensity = 1.0F;
    math::Vec3 moon_direction{0.0F, 1.0F, 0.0F};
    math::Vec3 moon_color{0.76F, 0.84F, 1.0F};
    float moon_direct_intensity = 0.0F;
    float moon_ambient_intensity = 0.0F;
    float tan_half_fov = 0.57735026F;
    float aspect_ratio = 1.0F;
    float near_plane = 0.05F;
    float far_plane = 100'000.0F;
    float planet_radius_m = 6'371'000.0F;
    // Planet centre relative to the camera, and whether a planet body exists.
    // Without a planet the shaders fall back to global +Y as up.
    double planet_center_from_camera_x = 0.0;
    double planet_center_from_camera_y = -6'371'000.0;
    double planet_center_from_camera_z = 0.0;
    bool planet_spherical = false;
    // Set when the weather state changed abruptly since the previous frame.
    bool weather_jumped = false;
    float jitter_x_ndc = 0.0F;
    float jitter_y_ndc = 0.0F;
    // Moonlight incident on the clouds, before ground-level cloud attenuation.
    // The volumetric light march computes its own cloud self-shadowing.
    float moon_incident_intensity = 0.0F;
};

class RuntimeVolumetricCloudPass final {
public:
    RuntimeVolumetricCloudPass();
    ~RuntimeVolumetricCloudPass();

    RuntimeVolumetricCloudPass(const RuntimeVolumetricCloudPass&) = delete;
    RuntimeVolumetricCloudPass& operator=(const RuntimeVolumetricCloudPass&) = delete;
    RuntimeVolumetricCloudPass(RuntimeVolumetricCloudPass&&) noexcept;
    RuntimeVolumetricCloudPass& operator=(RuntimeVolumetricCloudPass&&) noexcept;

    [[nodiscard]] bool initialize(render::Device& device, std::string* diagnostics = nullptr);
    [[nodiscard]] bool resize(
        std::uint32_t width,
        std::uint32_t height,
        const RuntimeVolumetricCloudQualitySettings& quality,
        std::string* diagnostics = nullptr
    );
    [[nodiscard]] bool dispatch(
        render::CommandList& commands,
        render::Texture& camera_depth,
        render::Texture* motion_vectors,
        render::Texture* atmosphere_transmittance,
        render::Texture* atmosphere_multiscatter,
        const RuntimeVolumetricCloudView& view,
        const RuntimeWeatherFrame& weather,
        const RuntimeVolumetricCloudQualitySettings& quality,
        std::uint64_t scene_frame_index,
        bool renderer_history_valid,
        std::string* diagnostics = nullptr
    );
    void reset_history() noexcept;
    void unpublish() noexcept;

    [[nodiscard]] bool available() const noexcept;
    [[nodiscard]] bool published() const noexcept;
    [[nodiscard]] render::Texture* output() const noexcept;

private:
    struct State;
    // Creates raymarch pipelines, constants and fallback textures on demand.
    [[nodiscard]] bool ensure_resources(std::string* diagnostics);
    std::unique_ptr<State> state_;
};

} // namespace vice::runtime
