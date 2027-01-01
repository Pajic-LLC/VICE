#pragma once

#include <vice/math/math.hpp>
#include <vice/runtime/reality_matrix.hpp>

namespace vice::runtime {

struct RuntimeVegetationSpeciesSettings {
    float maximum_bend_radians = 0.48F;
    float wind_sensitivity = 1.0F;
    float stem_stiffness = 0.45F;
    float rain_interception = 0.75F;
    float snow_retention = 0.25F;
    float frost_tolerance = 0.35F;
    float drought_sensitivity = 0.8F;
    float snow_load_capacity_kg_m2 = 18.0F;
};

struct RuntimeVegetationResponse {
    math::Vec3 wind_direction_world{1.0F, 0.0F, 0.0F};
    float wind_speed_m_s = 0.0F;
    float gust_factor = 1.0F;
    float bend_angle_radians = 0.0F;
    float canopy_wetness = 0.0F;
    float snow_load_kg_m2 = 0.0F;
    float frost_coverage = 0.0F;
    float drought_stress = 0.0F;
    float growth_factor = 1.0F;
    float leaf_sheen = 0.0F;
    float leaf_darkening = 0.0F;
    float snow_droop_fraction = 0.0F;
};

struct RuntimeVegetationDeformedVertex {
    math::Vec3 position{};
    math::Vec3 normal{0.0F, 1.0F, 0.0F};
};

[[nodiscard]] bool runtime_vegetation_species_settings_valid(
    const RuntimeVegetationSpeciesSettings& settings
) noexcept;

// Wind, wetness, snow, frost and growth response are all derived from the
// same deterministic Reality Matrix frame used by terrain and water.
[[nodiscard]] RuntimeVegetationResponse evaluate_runtime_vegetation_response(
    const RuntimeRealityMatrixFrame& reality,
    const RuntimeVegetationSpeciesSettings& species
) noexcept;

// CPU reference deformation for validation and collision proxies. GPU foliage
// shaders can use the same bend angle/direction/snow-droop terms in vertex space.
[[nodiscard]] RuntimeVegetationDeformedVertex deform_runtime_vegetation_vertex(
    const math::Vec3 local_position,
    const math::Vec3 local_normal,
    float plant_height_m,
    const RuntimeVegetationResponse& response
) noexcept;

} // namespace vice::runtime
