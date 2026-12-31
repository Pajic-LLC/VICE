#pragma once

#include <array>
#include <vice/runtime/render_quality.hpp>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vice::runtime {

struct PlanetaryAtmosphereProfile {
    float planet_radius_m = 6'371'000.0F;
    float atmosphere_height_m = 80'000.0F;
    float rayleigh_scale_height_m = 8'500.0F;
    float mie_scale_height_m = 1'200.0F;
    float ozone_centre_height_m = 25'000.0F;
    float ozone_half_width_m = 15'000.0F;
    float rayleigh_strength = 1.0F;
    float mie_strength = 0.35F;
    float ozone_strength = 1.0F;
    float turbidity = 2.0F;
};

struct PlanetaryAtmosphereTierPlan {
    bool analytic_only = false;
    std::uint32_t transmittance_width = 128U;
    std::uint32_t transmittance_height = 32U;
    std::uint32_t multiscatter_width = 32U;
    std::uint32_t multiscatter_height = 16U;
    std::uint32_t cloud_resolution_scale = 4U;
    std::uint32_t cloud_view_steps = 12U;
    std::uint32_t cloud_light_steps = 2U;
    // Target budgets, not measured timings; M2 Pro 16 GB Medium reference.
    float target_terrain_atmosphere_ms = 0.8F;
    float target_cloud_ms = 2.0F;
};

[[nodiscard]] PlanetaryAtmosphereTierPlan planetary_atmosphere_tier_plan(
    RenderQualityTier tier
) noexcept;

struct PlanetaryAtmosphereLutData {
    std::uint32_t transmittance_width = 128U;
    std::uint32_t transmittance_height = 32U;
    std::uint32_t multiscatter_width = 32U;
    std::uint32_t multiscatter_height = 16U;
    std::vector<std::array<float, 4>> transmittance;
    std::vector<std::array<float, 4>> multiscatter;
    PlanetaryAtmosphereProfile profile{};
};

struct PlanetaryAerialPerspective {
    std::array<float, 3> transmittance{1.0F, 1.0F, 1.0F};
    std::array<float, 3> in_scattering{};
};

[[nodiscard]] bool planetary_atmosphere_profile_valid(
    const PlanetaryAtmosphereProfile& profile
) noexcept;

// Original CPU reference implementation. LUT rows encode altitude and columns
// encode local zenith cosine. Tables are stable until the profile changes.
[[nodiscard]] bool build_planetary_atmosphere_luts(
    const PlanetaryAtmosphereProfile& profile,
    PlanetaryAtmosphereLutData& output,
    RenderQualityTier tier,
    std::string* diagnostics = nullptr
);

[[nodiscard]] bool build_planetary_atmosphere_luts(
    const PlanetaryAtmosphereProfile& profile,
    PlanetaryAtmosphereLutData& output,
    std::string* diagnostics = nullptr
);

[[nodiscard]] std::array<float, 3> sample_planetary_transmittance(
    const PlanetaryAtmosphereLutData& lut,
    float altitude_m,
    float view_zenith_cosine
) noexcept;

[[nodiscard]] std::array<float, 3> sample_planetary_multiscatter(
    const PlanetaryAtmosphereLutData& lut,
    float altitude_m,
    float sun_zenith_cosine
) noexcept;

[[nodiscard]] PlanetaryAerialPerspective evaluate_planetary_aerial_perspective(
    const PlanetaryAtmosphereLutData& lut,
    std::array<float, 3> planet_centre_from_camera,
    std::array<float, 3> point_from_camera,
    std::array<float, 3> sun_direction
) noexcept;

[[nodiscard]] float planetary_atmosphere_transmittance_for_optical_depth(
    float optical_depth
) noexcept;

// Returns 1 for a cloud in front of the receiver, 0 behind it, with a small
// configurable soft transition to avoid depth-edge popping.
[[nodiscard]] float planetary_cloud_composite_visibility(
    float scene_distance_m,
    float cloud_mean_distance_m,
    float transition_width_m
) noexcept;

struct PlanetaryCloudLayerSpan {
    float base_altitude_m = 400.0F;
    float top_altitude_m = 1'200.0F;
};

struct PlanetaryCloudRayGeometry {
    float planet_radius_m = 6'371'000.0F;
    bool spherical = true;
    float camera_altitude_m = 0.0F;
    std::array<float, 3> planet_centre_from_camera{0.0F, -6'371'000.0F, 0.0F};
    std::array<float, 3> ray_direction{0.0F, 1.0F, 0.0F};
};

struct PlanetaryCloudInterval {
    bool valid = false;
    float start_m = 0.0F;
    float end_m = 0.0F;
};

// CPU reference matching vice_cloud_layer_interval in volumetric_clouds_shaders.hpp
// (both HLSL and Metal), including planet-surface occlusion for downward rays.
[[nodiscard]] PlanetaryCloudInterval planetary_cloud_layer_interval(
    const PlanetaryCloudRayGeometry& geometry,
    float base_altitude_m,
    float top_altitude_m
) noexcept;

// CPU reference matching the multi-layer interval union in vice_volumetric_cloud_trace_cs.
[[nodiscard]] PlanetaryCloudInterval planetary_cloud_layers_trace_interval(
    const PlanetaryCloudRayGeometry& geometry,
    std::span<const PlanetaryCloudLayerSpan> layers,
    float max_distance_m = 250'000.0F
) noexcept;

} // namespace vice::runtime
