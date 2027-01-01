#include <vice/runtime/vegetation_response.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace vice::runtime {
namespace {

[[nodiscard]] float clamp01(const float value) noexcept {
    return std::clamp(value, 0.0F, 1.0F);
}

[[nodiscard]] bool finite_vec3(const math::Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] math::Vec3 normalize_or_x(const math::Vec3 value) noexcept {
    const float length_squared = math::dot(value, value);
    if (!std::isfinite(length_squared) || length_squared < 1.0e-8F) {
        return {1.0F, 0.0F, 0.0F};
    }
    return math::normalize(value);
}

[[nodiscard]] math::Vec3 rodrigues(
    const math::Vec3 value,
    const math::Vec3 axis,
    const float angle
) noexcept {
    const float cosine = std::cos(angle);
    const float sine = std::sin(angle);
    return {
        value.x * cosine +
            (axis.y * value.z - axis.z * value.y) * sine +
            axis.x * math::dot(axis, value) * (1.0F - cosine),
        value.y * cosine +
            (axis.z * value.x - axis.x * value.z) * sine +
            axis.y * math::dot(axis, value) * (1.0F - cosine),
        value.z * cosine +
            (axis.x * value.y - axis.y * value.x) * sine +
            axis.z * math::dot(axis, value) * (1.0F - cosine),
    };
}

} // namespace

bool runtime_vegetation_species_settings_valid(
    const RuntimeVegetationSpeciesSettings& settings
) noexcept {
    return std::isfinite(settings.maximum_bend_radians) &&
        settings.maximum_bend_radians >= 0.0F && settings.maximum_bend_radians <= 1.4F &&
        std::isfinite(settings.wind_sensitivity) &&
        settings.wind_sensitivity >= 0.0F && settings.wind_sensitivity <= 4.0F &&
        std::isfinite(settings.stem_stiffness) &&
        settings.stem_stiffness >= 0.0F && settings.stem_stiffness <= 1.0F &&
        std::isfinite(settings.rain_interception) &&
        settings.rain_interception >= 0.0F && settings.rain_interception <= 1.0F &&
        std::isfinite(settings.snow_retention) &&
        settings.snow_retention >= 0.0F && settings.snow_retention <= 1.0F &&
        std::isfinite(settings.frost_tolerance) &&
        settings.frost_tolerance >= 0.0F && settings.frost_tolerance <= 1.0F &&
        std::isfinite(settings.drought_sensitivity) &&
        settings.drought_sensitivity >= 0.0F && settings.drought_sensitivity <= 1.0F &&
        std::isfinite(settings.snow_load_capacity_kg_m2) &&
        settings.snow_load_capacity_kg_m2 > 0.1F &&
        settings.snow_load_capacity_kg_m2 <= 250.0F;
}

RuntimeVegetationResponse evaluate_runtime_vegetation_response(
    const RuntimeRealityMatrixFrame& reality,
    const RuntimeVegetationSpeciesSettings& species
) noexcept {
    RuntimeVegetationResponse result;
    if (!reality.valid || !runtime_vegetation_species_settings_valid(species) ||
        !std::isfinite(reality.meteorology.temperature_c) ||
        !std::isfinite(reality.surface.vegetation_moisture) ||
        !std::isfinite(reality.surface.vegetation_heat_stress) ||
        !std::isfinite(reality.surface.canopy_wetness) ||
        !std::isfinite(reality.surface.snow_water_equivalent_mm)) {
        return result;
    }

    math::Vec3 weighted_wind{};
    float total_weight = 0.0F;
    for (const auto& layer : reality.meteorology.weather.layers) {
        const float weight = clamp01(layer.coverage) * clamp01(layer.density);
        if (!std::isfinite(layer.wind_x_m_s) || !std::isfinite(layer.wind_y_m_s) ||
            !std::isfinite(layer.wind_z_m_s)) continue;
        weighted_wind.x += layer.wind_x_m_s * weight;
        weighted_wind.y += layer.wind_y_m_s * weight;
        weighted_wind.z += layer.wind_z_m_s * weight;
        total_weight += weight;
    }
    if (total_weight > 1.0e-4F) {
        weighted_wind.x /= total_weight;
        weighted_wind.y /= total_weight;
        weighted_wind.z /= total_weight;
    } else if (!reality.meteorology.weather.layers.empty()) {
        const auto& fallback = reality.meteorology.weather.layers.front();
        weighted_wind = {fallback.wind_x_m_s, fallback.wind_y_m_s, fallback.wind_z_m_s};
    }
    const math::Vec3 horizontal_wind{weighted_wind.x, 0.0F, weighted_wind.z};
    const float wind_speed = std::sqrt(std::max(math::dot(horizontal_wind, horizontal_wind), 0.0F));
    if (!std::isfinite(wind_speed)) return result;
    result.wind_speed_m_s = wind_speed;
    result.wind_direction_world = normalize_or_x(horizontal_wind);

    // Storm state supplies a deterministic gust boost, without using wall-clock noise.
    const float gust = std::clamp(1.0F + reality.storm.convective_intensity * 0.65F, 1.0F, 1.8F);
    result.gust_factor = gust;
    const float normalized_wind = clamp01(wind_speed / 32.0F);
    const float flexibility = 1.0F - species.stem_stiffness;
    result.bend_angle_radians = species.maximum_bend_radians *
        std::pow(normalized_wind, 1.35F) * species.wind_sensitivity *
        (0.25F + 0.75F * flexibility) * gust;
    result.bend_angle_radians = std::clamp(
        result.bend_angle_radians, 0.0F, species.maximum_bend_radians
    );

    result.canopy_wetness = clamp01(reality.surface.canopy_wetness * species.rain_interception);
    const float snow_water_m = std::max(reality.surface.snow_water_equivalent_mm, 0.0F) * 0.001F;
    result.snow_load_kg_m2 = snow_water_m * 120.0F * species.snow_retention;
    result.snow_droop_fraction = clamp01(
        result.snow_load_kg_m2 / species.snow_load_capacity_kg_m2
    );
    const float temperature = reality.meteorology.temperature_c;
    result.frost_coverage = clamp01((-temperature) / 12.0F) * (1.0F - species.frost_tolerance);
    const float soil_moisture = clamp01(reality.surface.vegetation_moisture);
    const float heat_stress = clamp01(reality.surface.vegetation_heat_stress);
    result.drought_stress = clamp01(
        (1.0F - soil_moisture) * species.drought_sensitivity * 0.7F + heat_stress * 0.3F
    );
    result.growth_factor = clamp01(
        soil_moisture * (1.0F - result.drought_stress) * (1.0F - result.frost_coverage)
    );
    result.leaf_sheen = result.canopy_wetness;
    result.leaf_darkening = clamp01(result.canopy_wetness * 0.12F + result.drought_stress * 0.18F);
    return result;
}

RuntimeVegetationDeformedVertex deform_runtime_vegetation_vertex(
    const math::Vec3 local_position,
    const math::Vec3 local_normal,
    const float plant_height_m,
    const RuntimeVegetationResponse& response
) noexcept {
    RuntimeVegetationDeformedVertex result{local_position, math::normalize(local_normal)};
    if (!finite_vec3(local_position) || !finite_vec3(local_normal) ||
        !std::isfinite(plant_height_m) || plant_height_m <= 0.01F ||
        !std::isfinite(response.bend_angle_radians) ||
        !std::isfinite(response.snow_droop_fraction)) {
        return result;
    }
    const float height_fraction = clamp01(local_position.y / plant_height_m);
    if (height_fraction <= 1.0e-5F) return result;

    const math::Vec3 direction = normalize_or_x(response.wind_direction_world);
    const math::Vec3 up{0.0F, 1.0F, 0.0F};
    const math::Vec3 axis = normalize_or_x(math::cross(up, direction));
    const float weighted_angle = response.bend_angle_radians *
        height_fraction * height_fraction;
    result.position = rodrigues(local_position, axis, weighted_angle);
    result.normal = math::normalize(rodrigues(result.normal, axis, weighted_angle));

    const float snow_sag = clamp01(response.snow_droop_fraction) *
        plant_height_m * 0.12F * height_fraction * height_fraction;
    result.position.y -= snow_sag;
    return result;
}

} // namespace vice::runtime
