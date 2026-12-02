#pragma once

#include <cmath>
#include <cstdint>

namespace vice::world {

enum class LightType : std::uint8_t {
    directional = 1,
    point = 2,
    spot = 3,
};

struct LightColor {
    float red = 1.0F;
    float green = 1.0F;
    float blue = 1.0F;

    friend bool operator==(const LightColor&, const LightColor&) = default;
};

struct Light {
    LightType type = LightType::directional;
    LightColor color{};
    float intensity = 1.0F;
    // Directional lights ignore range. Local lights require a positive range.
    float range = 0.0F;
    bool enabled = true;
    // The beam axis is relative to the entity rotation. Angle is measured from
    // the axis to the outer edge of the beam.
    float spot_half_angle_degrees = 35.0F;
    float spot_axis_x = 0.0F;
    float spot_axis_y = 0.0F;
    float spot_axis_z = -1.0F;
    // Optical origin measured in meters along the local beam axis.
    float spot_origin_offset = 0.0F;

    friend bool operator==(const Light&, const Light&) = default;
};

[[nodiscard]] inline bool valid(const Light& light) noexcept {
    if (light.type != LightType::directional && light.type != LightType::point &&
        light.type != LightType::spot) return false;
    if (!std::isfinite(light.color.red) || !std::isfinite(light.color.green) ||
        !std::isfinite(light.color.blue) || light.color.red < 0.0F ||
        light.color.green < 0.0F || light.color.blue < 0.0F ||
        !std::isfinite(light.intensity) || light.intensity < 0.0F ||
        !std::isfinite(light.range) || light.range < 0.0F) {
        return false;
    }
    if (light.type != LightType::directional && light.range <= 0.0F) return false;
    if (light.type != LightType::spot) return true;
    const float axis_length_squared = light.spot_axis_x * light.spot_axis_x +
        light.spot_axis_y * light.spot_axis_y + light.spot_axis_z * light.spot_axis_z;
    return std::isfinite(axis_length_squared) && axis_length_squared > 1e-8F &&
        std::isfinite(light.spot_half_angle_degrees) && light.spot_half_angle_degrees >= 1.0F &&
        light.spot_half_angle_degrees <= 89.0F && std::isfinite(light.spot_origin_offset) &&
        light.spot_origin_offset >= 0.0F;
}

} // namespace vice::world
