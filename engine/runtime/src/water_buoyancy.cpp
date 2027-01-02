#include <vice/runtime/water_buoyancy.hpp>

#include <algorithm>
#include <cmath>

namespace vice::runtime {
namespace {

[[nodiscard]] bool finite_vec3(const math::Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] math::Vec3 add(const math::Vec3 a, const math::Vec3 b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

[[nodiscard]] math::Vec3 multiply(const math::Vec3 value, const float scalar) noexcept {
    return {value.x * scalar, value.y * scalar, value.z * scalar};
}

[[nodiscard]] math::Vec3 rotate(const math::Quat quaternion, const math::Vec3 value) noexcept {
    const float q_length_squared = quaternion.x * quaternion.x +
        quaternion.y * quaternion.y + quaternion.z * quaternion.z +
        quaternion.w * quaternion.w;
    if (!std::isfinite(q_length_squared) || q_length_squared < 1.0e-10F) return value;
    const float inverse_length = 1.0F / std::sqrt(q_length_squared);
    const math::Vec3 qv{
        quaternion.x * inverse_length,
        quaternion.y * inverse_length,
        quaternion.z * inverse_length,
    };
    const float qw = quaternion.w * inverse_length;
    const math::Vec3 first = math::cross(qv, value);
    const math::Vec3 second = math::cross(qv, first);
    return add(value, add(multiply(first, 2.0F * qw), multiply(second, 2.0F)));
}

[[nodiscard]] math::Vec3 clamp_magnitude(const math::Vec3 value, const float maximum) noexcept {
    const float magnitude_squared = math::dot(value, value);
    if (!std::isfinite(magnitude_squared) || magnitude_squared <= maximum * maximum) return value;
    const float magnitude = std::sqrt(magnitude_squared);
    return multiply(value, maximum / std::max(magnitude, 1.0e-6F));
}

[[nodiscard]] float magnitude(const math::Vec3 value) noexcept {
    return std::sqrt(std::max(math::dot(value, value), 0.0F));
}

} // namespace

bool runtime_water_buoyancy_settings_valid(
    const RuntimeWaterBuoyancyBodyDesc& body,
    const RuntimeWaterBuoyancySettings& settings
) noexcept {
    return std::isfinite(body.displaced_volume_m3) && body.displaced_volume_m3 > 0.0F &&
        body.displaced_volume_m3 <= 1.0e7F &&
        std::isfinite(body.half_height_m) && body.half_height_m >= 0.05F &&
        body.half_height_m <= 1.0e4F &&
        std::isfinite(body.drag_area_m2) && body.drag_area_m2 >= 0.0F &&
        body.drag_area_m2 <= 1.0e6F &&
        std::isfinite(body.drag_coefficient) && body.drag_coefficient >= 0.0F &&
        body.drag_coefficient <= 8.0F &&
        finite_vec3(body.center_of_buoyancy_local) &&
        runtime_water_surface_settings_valid(body.waves) &&
        std::isfinite(settings.water_density_kg_m3) &&
        settings.water_density_kg_m3 >= 100.0F && settings.water_density_kg_m3 <= 2'000.0F &&
        std::isfinite(settings.gravity_m_s2) && settings.gravity_m_s2 >= 0.1F &&
        settings.gravity_m_s2 <= 100.0F &&
        std::isfinite(settings.maximum_upward_acceleration_m_s2) &&
        settings.maximum_upward_acceleration_m_s2 > 0.0F &&
        settings.maximum_upward_acceleration_m_s2 <= 200.0F &&
        std::isfinite(settings.maximum_drag_acceleration_m_s2) &&
        settings.maximum_drag_acceleration_m_s2 >= 0.0F &&
        settings.maximum_drag_acceleration_m_s2 <= 200.0F &&
        std::isfinite(settings.maximum_impulse_n_s) &&
        settings.maximum_impulse_n_s > 0.0F &&
        settings.maximum_impulse_n_s <= 1.0e8F;
}

RuntimeWaterBuoyancyResult evaluate_runtime_water_buoyancy(
    const RuntimeWaterBuoyancyBodySnapshot& body_state,
    const RuntimeWaterBuoyancyBodyDesc& body,
    const RuntimeWaterBuoyancySettings& settings,
    const RuntimeRealityMatrixFrame& reality,
    const double water_datum_y_m,
    const float delta_seconds
) noexcept {
    RuntimeWaterBuoyancyResult result;
    const auto fail = [&](const char* const message) {
        result.diagnostics = message;
        return result;
    };
    if (!reality.valid || !std::isfinite(reality.unix_seconds) ||
        !runtime_water_buoyancy_settings_valid(body, settings)) {
        return fail("Invalid Reality Matrix frame or water buoyancy settings.");
    }
    if (!(std::isfinite(body_state.world_position.x) &&
          std::isfinite(body_state.world_position.y) &&
          std::isfinite(body_state.world_position.z) &&
          std::isfinite(body_state.mass_kg) && body_state.mass_kg > 0.0F &&
          finite_vec3(body_state.linear_velocity_m_s) &&
          std::isfinite(body_state.orientation.x) &&
          std::isfinite(body_state.orientation.y) &&
          std::isfinite(body_state.orientation.z) &&
          std::isfinite(body_state.orientation.w) &&
          std::isfinite(water_datum_y_m) &&
          std::isfinite(delta_seconds) && delta_seconds > 0.0F &&
          delta_seconds <= 0.25F)) {
        return fail("Invalid rigid-body snapshot, water datum or physics step duration.");
    }

    const auto sample = evaluate_runtime_water_surface_at_world_position(
        reality, body.waves, body_state.world_position.x, body_state.world_position.z
    );
    const double surface_y = water_datum_y_m + static_cast<double>(sample.height_m);
    const double bottom_y = body_state.world_position.y -
        static_cast<double>(body.half_height_m);
    const double submerged_depth = std::clamp(
        surface_y - bottom_y, 0.0, static_cast<double>(body.half_height_m) * 2.0
    );
    result.submerged_fraction = static_cast<float>(
        submerged_depth / (static_cast<double>(body.half_height_m) * 2.0)
    );
    result.surface_height_world_m = static_cast<float>(surface_y);
    result.application_point_world = body_state.world_position;
    const math::Vec3 rotated_offset = rotate(body_state.orientation, body.center_of_buoyancy_local);
    result.application_point_world.x += static_cast<double>(rotated_offset.x);
    result.application_point_world.z += static_cast<double>(rotated_offset.z);
    result.application_point_world.y = bottom_y + submerged_depth * 0.5;

    const double buoyancy_force = static_cast<double>(settings.water_density_kg_m3) *
        static_cast<double>(settings.gravity_m_s2) *
        static_cast<double>(body.displaced_volume_m3) *
        static_cast<double>(result.submerged_fraction);
    const double maximum_buoyancy_force = static_cast<double>(body_state.mass_kg) *
        static_cast<double>(settings.maximum_upward_acceleration_m_s2);
    const float resolved_buoyancy_force = static_cast<float>(
        std::min(buoyancy_force, maximum_buoyancy_force)
    );
    result.buoyancy_force_newtons = resolved_buoyancy_force;

    const math::Vec3 buoyancy_impulse{
        0.0F,
        resolved_buoyancy_force * delta_seconds,
        0.0F,
    };
    const math::Vec3 water_velocity{
        sample.velocity_x_m_s, sample.velocity_y_m_s, sample.velocity_z_m_s
    };
    const math::Vec3 relative_velocity{
        body_state.linear_velocity_m_s.x - water_velocity.x,
        body_state.linear_velocity_m_s.y - water_velocity.y,
        body_state.linear_velocity_m_s.z - water_velocity.z,
    };
    const float relative_speed = magnitude(relative_velocity);
    math::Vec3 drag_impulse{};
    if (result.submerged_fraction > 0.0F && relative_speed > 1.0e-5F &&
        body.drag_area_m2 > 0.0F && body.drag_coefficient > 0.0F &&
        settings.maximum_drag_acceleration_m_s2 > 0.0F) {
        const float drag_force_scale = -0.5F * settings.water_density_kg_m3 *
            body.drag_coefficient * body.drag_area_m2 * relative_speed;
        math::Vec3 drag_force = multiply(
            relative_velocity, drag_force_scale * result.submerged_fraction
        );
        const float maximum_drag_force =
            body_state.mass_kg * settings.maximum_drag_acceleration_m_s2;
        drag_force = clamp_magnitude(drag_force, maximum_drag_force);
        drag_impulse = multiply(drag_force, delta_seconds);
    }
    result.impulse_newton_seconds = clamp_magnitude(
        add(buoyancy_impulse, drag_impulse), settings.maximum_impulse_n_s
    );
    result.valid = true;
    return result;
}

} // namespace vice::runtime
