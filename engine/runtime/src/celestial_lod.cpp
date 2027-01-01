#include <vice/runtime/celestial_lod.hpp>

#include <algorithm>
#include <cmath>

namespace vice::runtime {

bool runtime_celestial_body_lod_settings_valid(
    const RuntimeCelestialBodyLodSettings& settings
) noexcept {
    return std::isfinite(settings.point_threshold_pixels) &&
        settings.point_threshold_pixels >= 0.0F &&
        settings.point_threshold_pixels <= 16.0F &&
        std::isfinite(settings.mesh_threshold_pixels) &&
        settings.mesh_threshold_pixels >= 16.0F &&
        settings.mesh_threshold_pixels <= 8192.0F &&
        std::isfinite(settings.mesh_distance_radii) &&
        settings.mesh_distance_radii >= 1.0F &&
        settings.mesh_distance_radii <= 1'000.0F &&
        std::isfinite(settings.terrain_distance_radii) &&
        settings.terrain_distance_radii >= 1.0F &&
        settings.terrain_distance_radii < settings.mesh_distance_radii;
}

RuntimeCelestialBodyLodFrame evaluate_runtime_celestial_body_lod(
    const RuntimeCelestialBodyLodInput& input,
    const RuntimeCelestialBodyLodSettings& settings
) noexcept {
    RuntimeCelestialBodyLodFrame frame{};
    const bool valid_kind =
        input.kind == RuntimeCelestialBodyKind::star ||
        input.kind == RuntimeCelestialBodyKind::rocky_planet ||
        input.kind == RuntimeCelestialBodyKind::gas_giant ||
        input.kind == RuntimeCelestialBodyKind::moon;
    if (!runtime_celestial_body_lod_settings_valid(settings) || !valid_kind ||
        !std::isfinite(input.physical_radius_km) || input.physical_radius_km <= 0.0 ||
        !std::isfinite(input.observer_distance_km) ||
        input.observer_distance_km <= input.physical_radius_km ||
        !std::isfinite(input.vertical_fov_radians) ||
        input.vertical_fov_radians <= 0.01F ||
        input.vertical_fov_radians >= 3.0F ||
        input.viewport_height_pixels == 0U) {
        return frame;
    }

    const double angular_radius = std::asin(std::clamp(
        input.physical_radius_km / input.observer_distance_km, 0.0, 1.0
    ));
    const double angular_diameter = 2.0 * angular_radius;
    const double projected = 2.0 * std::tan(angular_radius) /
        std::tan(static_cast<double>(input.vertical_fov_radians) * 0.5) *
        static_cast<double>(input.viewport_height_pixels) * 0.5;
    const double distance_radii = input.observer_distance_km / input.physical_radius_km;

    frame.valid = std::isfinite(angular_diameter) && std::isfinite(projected) &&
        std::isfinite(distance_radii);
    if (!frame.valid) return RuntimeCelestialBodyLodFrame{};

    frame.angular_diameter_radians = static_cast<float>(angular_diameter);
    frame.projected_diameter_pixels = static_cast<float>(projected);
    frame.distance_in_body_radii = static_cast<float>(distance_radii);

    if (projected < settings.point_threshold_pixels) {
        frame.mode = RuntimeCelestialBodyLodMode::point;
    } else if (input.kind == RuntimeCelestialBodyKind::star) {
        // Stars (including the Sun) remain finite-distance analytic emitters;
        // a stellar photosphere never transitions to a terrain mesh.
        frame.mode = RuntimeCelestialBodyLodMode::analytic_sphere;
    } else if (distance_radii <= settings.terrain_distance_radii) {
        frame.mode = RuntimeCelestialBodyLodMode::terrain_streaming;
    } else if (projected >= settings.mesh_threshold_pixels &&
        distance_radii <= settings.mesh_distance_radii) {
        frame.mode = RuntimeCelestialBodyLodMode::near_field_mesh;
    } else {
        frame.mode = RuntimeCelestialBodyLodMode::analytic_sphere;
    }
    return frame;
}

} // namespace vice::runtime
