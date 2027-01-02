#include <vice/runtime/lunar_terrain.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

namespace vice::runtime {
namespace {

constexpr double pi = 3.14159265358979323846;
constexpr double lunar_radius_km = 1'737.4;
constexpr double lunar_rotation_seconds = 27.321661 * 86'400.0;

[[nodiscard]] std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

[[nodiscard]] double unit_hash(const std::uint64_t value) noexcept {
    return static_cast<double>(splitmix64(value) >> 11U) /
        9'007'199'254'740'992.0;
}

[[nodiscard]] double wrap_degrees(const double degrees) noexcept {
    double wrapped = std::fmod(degrees + 180.0, 360.0);
    if (wrapped < 0.0) wrapped += 360.0;
    return wrapped - 180.0;
}

[[nodiscard]] world::PlanetaryBodyDesc make_lunar_body(
    const RuntimeLunarTerrainControllerSettings& settings
) {
    world::PlanetaryBodyDesc body{};
    body.id = world::PersistentId{world::PersistentId::Bytes{
        0x56U, 0x49U, 0x43U, 0x45U, 0x2DU, 0x4DU, 0x4FU, 0x4FU,
        0x4EU, 0x2DU, 0x54U, 0x45U, 0x52U, 0x52U, 0x41U, 0x49U
    }};
    body.equatorial_radius_m = 1'737'400.0;
    body.polar_radius_m = 1'735'970.0;
    body.gravitational_parameter_m3_s2 = 4.9048695e12;
    body.rotation_period_seconds = lunar_rotation_seconds;
    body.rotation_epoch_unix_seconds = settings.terrain.simulation_epoch_unix_seconds;
    body.equatorial_to_global_at_epoch = {};
    return body;
}

[[nodiscard]] bool finite_global(const world::GlobalPosition& position) noexcept {
    return std::isfinite(position.x) && std::isfinite(position.y) &&
        std::isfinite(position.z);
}

[[nodiscard]] bool finite_quaternion(
    const world::PlanetaryQuaternion& quaternion
) noexcept {
    const double length_squared = quaternion.x * quaternion.x +
        quaternion.y * quaternion.y + quaternion.z * quaternion.z +
        quaternion.w * quaternion.w;
    return std::isfinite(length_squared) && length_squared > 1.0e-12;
}

[[nodiscard]] world::PlanetaryQuaternion normalized_quaternion(
    const world::PlanetaryQuaternion& quaternion
) noexcept {
    const double length = std::sqrt(
        quaternion.x * quaternion.x + quaternion.y * quaternion.y +
        quaternion.z * quaternion.z + quaternion.w * quaternion.w
    );
    if (!(length > 1.0e-9) || !std::isfinite(length)) return {};
    return {
        quaternion.x / length,
        quaternion.y / length,
        quaternion.z / length,
        quaternion.w / length
    };
}

struct Vector3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

[[nodiscard]] Vector3d cross(const Vector3d a, const Vector3d b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

[[nodiscard]] double dot(const Vector3d a, const Vector3d b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] Vector3d normalized(const Vector3d value) noexcept {
    const double length = std::sqrt(dot(value, value));
    if (!(length > 1.0e-12) || !std::isfinite(length)) return {};
    return {value.x / length, value.y / length, value.z / length};
}

[[nodiscard]] Vector3d rotate(
    const world::PlanetaryQuaternion quaternion,
    const Vector3d value
) noexcept {
    const Vector3d q{quaternion.x, quaternion.y, quaternion.z};
    const Vector3d t{
        2.0 * (q.y * value.z - q.z * value.y),
        2.0 * (q.z * value.x - q.x * value.z),
        2.0 * (q.x * value.y - q.y * value.x)
    };
    const Vector3d q_cross_t{
        q.y * t.z - q.z * t.y,
        q.z * t.x - q.x * t.z,
        q.x * t.y - q.y * t.x
    };
    return {
        value.x + quaternion.w * t.x + q_cross_t.x,
        value.y + quaternion.w * t.y + q_cross_t.y,
        value.z + quaternion.w * t.z + q_cross_t.z
    };
}

[[nodiscard]] Vector3d local_eus_to_global_double(
    const math::Vec3 local,
    const double latitude_degrees,
    const double longitude_degrees,
    const world::PlanetaryQuaternion observer_body_to_global
) noexcept {
    const double latitude = latitude_degrees * pi / 180.0;
    const double longitude = longitude_degrees * pi / 180.0;
    const double sin_latitude = std::sin(latitude);
    const double cos_latitude = std::cos(latitude);
    const double sin_longitude = std::sin(longitude);
    const double cos_longitude = std::cos(longitude);
    const Vector3d east{-sin_longitude, 0.0, -cos_longitude};
    const Vector3d up{
        cos_latitude * cos_longitude,
        sin_latitude,
        -cos_latitude * sin_longitude
    };
    const Vector3d south{
        sin_latitude * cos_longitude,
        -cos_latitude,
        -sin_latitude * sin_longitude
    };
    const Vector3d body_direction{
        east.x * local.x + up.x * local.y + south.x * local.z,
        east.y * local.x + up.y * local.y + south.y * local.z,
        east.z * local.x + up.z * local.y + south.z * local.z
    };
    return normalized(rotate(
        normalized_quaternion(observer_body_to_global), body_direction
    ));
}

[[nodiscard]] world::PlanetaryQuaternion quaternion_from_basis(
    const Vector3d x_axis,
    const Vector3d y_axis,
    const Vector3d z_axis
) noexcept {
    const double m00 = x_axis.x, m01 = y_axis.x, m02 = z_axis.x;
    const double m10 = x_axis.y, m11 = y_axis.y, m12 = z_axis.y;
    const double m20 = x_axis.z, m21 = y_axis.z, m22 = z_axis.z;
    const double trace = m00 + m11 + m22;
    world::PlanetaryQuaternion q{};
    if (trace > 0.0) {
        const double scale = std::sqrt(trace + 1.0) * 2.0;
        q.w = 0.25 * scale;
        q.x = (m21 - m12) / scale;
        q.y = (m02 - m20) / scale;
        q.z = (m10 - m01) / scale;
    } else if (m00 > m11 && m00 > m22) {
        const double scale = std::sqrt(1.0 + m00 - m11 - m22) * 2.0;
        q.w = (m21 - m12) / scale;
        q.x = 0.25 * scale;
        q.y = (m01 + m10) / scale;
        q.z = (m02 + m20) / scale;
    } else if (m11 > m22) {
        const double scale = std::sqrt(1.0 + m11 - m00 - m22) * 2.0;
        q.w = (m02 - m20) / scale;
        q.x = (m01 + m10) / scale;
        q.y = 0.25 * scale;
        q.z = (m12 + m21) / scale;
    } else {
        const double scale = std::sqrt(1.0 + m22 - m00 - m11) * 2.0;
        q.w = (m10 - m01) / scale;
        q.x = (m02 + m20) / scale;
        q.y = (m12 + m21) / scale;
        q.z = 0.25 * scale;
    }
    return normalized_quaternion(q);
}

} // namespace

math::Vec3 runtime_local_eus_direction_to_global(
    const math::Vec3 local_eus_direction,
    const double observer_latitude_degrees,
    const double observer_longitude_degrees,
    const world::PlanetaryQuaternion observer_body_to_global
) noexcept {
    if (!std::isfinite(local_eus_direction.x) ||
        !std::isfinite(local_eus_direction.y) ||
        !std::isfinite(local_eus_direction.z) ||
        !std::isfinite(observer_latitude_degrees) ||
        observer_latitude_degrees < -90.0 || observer_latitude_degrees > 90.0 ||
        !std::isfinite(observer_longitude_degrees) ||
        !finite_quaternion(observer_body_to_global)) {
        return {};
    }
    const Vector3d direction = local_eus_to_global_double(
        local_eus_direction, observer_latitude_degrees,
        observer_longitude_degrees, observer_body_to_global
    );
    return {
        static_cast<float>(direction.x),
        static_cast<float>(direction.y),
        static_cast<float>(direction.z)
    };
}

std::optional<world::PlanetaryQuaternion> runtime_lunar_body_orientation_to_global(
    const math::Vec3 selenographic_x_local_eus,
    const math::Vec3 selenographic_y_local_eus,
    const math::Vec3 selenographic_z_local_eus,
    const double observer_latitude_degrees,
    const double observer_longitude_degrees,
    const world::PlanetaryQuaternion observer_body_to_global
) noexcept {
    const auto finite_axis = [](const math::Vec3 axis) noexcept {
        return std::isfinite(axis.x) && std::isfinite(axis.y) && std::isfinite(axis.z);
    };
    if (!finite_quaternion(observer_body_to_global) ||
        !finite_axis(selenographic_x_local_eus) ||
        !finite_axis(selenographic_y_local_eus) ||
        !finite_axis(selenographic_z_local_eus) ||
        !std::isfinite(observer_latitude_degrees) ||
        observer_latitude_degrees < -90.0 || observer_latitude_degrees > 90.0 ||
        !std::isfinite(observer_longitude_degrees)) {
        return std::nullopt;
    }
    const Vector3d x = normalized(local_eus_to_global_double(
        selenographic_x_local_eus, observer_latitude_degrees,
        observer_longitude_degrees, observer_body_to_global
    ));
    Vector3d y = normalized(local_eus_to_global_double(
        selenographic_y_local_eus, observer_latitude_degrees,
        observer_longitude_degrees, observer_body_to_global
    ));
    const Vector3d z_reference = normalized(local_eus_to_global_double(
        selenographic_z_local_eus, observer_latitude_degrees,
        observer_longitude_degrees, observer_body_to_global
    ));
    if (dot(x, x) < 0.9 || dot(y, y) < 0.9 || dot(z_reference, z_reference) < 0.9) {
        return std::nullopt;
    }
    y = normalized({
        y.x - dot(y, x) * x.x,
        y.y - dot(y, x) * x.y,
        y.z - dot(y, x) * x.z
    });
    if (dot(y, y) < 0.9) return std::nullopt;
    Vector3d z = normalized(cross(x, y));
    if (dot(z, z_reference) < 0.0) {
        y = {-y.x, -y.y, -y.z};
        z = {-z.x, -z.y, -z.z};
    }
    return quaternion_from_basis(x, y, z);
}

PlanetaryTerrainMaterial runtime_lunar_terrain_material() noexcept {
    PlanetaryTerrainMaterial material{};
    material.base_color = {0.43F, 0.42F, 0.40F};
    material.roughness = 0.94F;
    material.sun_direction_camera = {0.0F, 1.0F, 0.0F};
    material.sun_intensity = 1.0F;
    material.sun_color = {1.0F, 0.985F, 0.96F};
    material.ambient_intensity = 0.075F;
    return material;
}

double runtime_lunar_terrain_elevation_m(
    const double latitude_degrees,
    const double longitude_degrees
) noexcept {
    if (!std::isfinite(latitude_degrees) || !std::isfinite(longitude_degrees) ||
        latitude_degrees < -90.0 || latitude_degrees > 90.0) {
        return 0.0;
    }

    struct Mare {
        double latitude;
        double longitude;
        double radius_degrees;
    };
    constexpr std::array<Mare, 10> maria{{
        {-18.0, -57.0, 24.0}, // Oceanus Procellarum
        {32.0, -15.0, 15.0},  // Mare Imbrium
        {28.0, 17.0, 10.0},   // Mare Serenitatis
        {8.0, 31.0, 12.0},    // Mare Tranquillitatis
        {17.0, 59.0, 10.0},   // Mare Crisium
        {-7.0, 51.0, 13.0},   // Mare Fecunditatis
        {-21.0, -16.0, 11.0}, // Mare Nubium
        {-24.0, -39.0, 9.0},  // Mare Humorum
        {56.0, 0.0, 12.0},    // Mare Frigoris
        {13.0, 3.0, 6.0},     // Mare Vaporum
    }};

    const double lat = latitude_degrees * pi / 180.0;
    const double lon = longitude_degrees * pi / 180.0;
    const double cos_latitude = std::max(std::abs(std::cos(lat)), 0.02);
    double mare_coverage = 0.0;
    for (const auto& mare : maria) {
        const double delta_latitude = latitude_degrees - mare.latitude;
        const double delta_longitude =
            wrap_degrees(longitude_degrees - mare.longitude) * cos_latitude;
        const double distance_degrees = std::sqrt(
            delta_latitude * delta_latitude +
            delta_longitude * delta_longitude
        );
        const double normalized = distance_degrees / mare.radius_degrees;
        const double normalized_squared = normalized * normalized;
        const double weight = std::exp(-0.5 * normalized_squared * normalized_squared);
        mare_coverage = std::max(mare_coverage, weight);
    }
    const double highland_noise =
        260.0 * std::sin(lat * 13.0 + std::cos(lon * 5.0)) *
            std::cos(lon * 9.0 - lat * 3.0) +
        115.0 * std::sin(lat * 37.0 + lon * 21.0) +
        42.0 * std::cos(lat * 91.0 - lon * 57.0);
    double elevation = 1'650.0 - mare_coverage * 4'700.0 + highland_noise;

    constexpr std::array<double, 4> crater_cell_degrees{30.0, 6.0, 1.2, 0.3};
    constexpr std::array<double, 4> crater_density{0.42, 0.58, 0.72, 0.82};
    const double longitude_wrapped = wrap_degrees(longitude_degrees);

    for (std::size_t level = 0; level < crater_cell_degrees.size(); ++level) {
        const double cell_degrees = crater_cell_degrees[level];
        const auto latitude_cell = static_cast<std::int64_t>(
            std::floor((latitude_degrees + 90.0) / cell_degrees)
        );
        const auto longitude_cell = static_cast<std::int64_t>(
            std::floor((longitude_wrapped + 180.0) / cell_degrees)
        );
        const std::int64_t longitude_cells = static_cast<std::int64_t>(
            std::ceil(360.0 / cell_degrees)
        );
        for (std::int64_t dy = -1; dy <= 1; ++dy) {
            for (std::int64_t dx = -1; dx <= 1; ++dx) {
                const std::int64_t y = latitude_cell + dy;
                std::int64_t x = (longitude_cell + dx) % longitude_cells;
                if (x < 0) x += longitude_cells;
                const std::uint64_t key =
                    splitmix64(static_cast<std::uint64_t>(level + 1U) * 0x9E3779B9ULL) ^
                    splitmix64(static_cast<std::uint64_t>(y) + 0xD1B54A32D192ED03ULL) ^
                    splitmix64(static_cast<std::uint64_t>(x) + 0x94D049BB133111EBULL);
                if (unit_hash(key) > crater_density[level]) continue;

                const double center_latitude = std::clamp(
                    -90.0 + (static_cast<double>(y) + unit_hash(key ^ 0xA0761D6478BD642FULL)) *
                        cell_degrees,
                    -89.95, 89.95
                );
                const double center_longitude = -180.0 +
                    (static_cast<double>(x) + unit_hash(key ^ 0xE7037ED1A0B428DBULL)) *
                        cell_degrees;
                const double radius_degrees = cell_degrees *
                    (0.012 + 0.055 * unit_hash(key ^ 0x8EBC6AF09C88C6E3ULL));
                const double radius_km = std::max(
                    radius_degrees * pi / 180.0 * lunar_radius_km, 0.05
                );
                const double crater_delta_latitude =
                    (latitude_degrees - center_latitude) * pi / 180.0;
                const double crater_delta_longitude =
                    wrap_degrees(longitude_degrees - center_longitude) *
                    pi / 180.0 * cos_latitude;
                const double distance_km = std::sqrt(
                    crater_delta_latitude * crater_delta_latitude +
                    crater_delta_longitude * crater_delta_longitude
                ) * lunar_radius_km;
                const double normalized_radius = distance_km / radius_km;
                if (normalized_radius > 1.25) continue;

                const double depth_m = radius_km * 1'000.0 * 0.035;
                if (normalized_radius < 1.0) {
                    const double bowl = 1.0 - normalized_radius * normalized_radius;
                    elevation -= depth_m * bowl * bowl;
                }
                const double rim_distance = (normalized_radius - 1.0) / 0.075;
                elevation += depth_m * 0.16 * std::exp(-0.5 * rim_distance * rim_distance);
            }
        }
    }

    return std::clamp(elevation, -9'000.0, 12'000.0);
}

RuntimeLunarTerrainController::RuntimeLunarTerrainController(
    jobs::Scheduler& scheduler,
    render::Device& device,
    RuntimeLunarTerrainControllerSettings settings
)
    : settings_(std::move(settings)),
      body_(make_lunar_body(settings_)) {
    if (!settings_.terrain.build.elevation_m) {
        settings_.terrain.build.elevation_m = runtime_lunar_terrain_elevation_m;
    }
    settings_.terrain.lod.maximum_level = std::clamp(
        settings_.terrain.lod.maximum_level, std::uint8_t{8U}, std::uint8_t{14U}
    );
    settings_.terrain.lod.maximum_selected_tiles = std::clamp(
        settings_.terrain.lod.maximum_selected_tiles, 256U, 2'048U
    );
    settings_.terrain.lod.target_error_pixels = std::clamp(
        settings_.terrain.lod.target_error_pixels, 1.5, 4.0
    );
    settings_.terrain.streaming.maximum_pending_tasks = std::min(
        settings_.terrain.streaming.maximum_pending_tasks, 8U
    );
    settings_.terrain.streaming.maximum_publish_per_pump = std::min(
        settings_.terrain.streaming.maximum_publish_per_pump, 4U
    );
    settings_.terrain.streaming.maximum_tracked_tiles = std::min(
        settings_.terrain.streaming.maximum_tracked_tiles, 4'096U
    );
    settings_.terrain.streaming.maximum_resident_bytes = std::min(
        settings_.terrain.streaming.maximum_resident_bytes, std::uint64_t{256ULL * 1024ULL * 1024ULL}
    );
    settings_.terrain.streaming.maximum_tile_bytes = std::min(
        settings_.terrain.streaming.maximum_tile_bytes, std::uint64_t{16ULL * 1024ULL * 1024ULL}
    );
    settings_.terrain.streaming.maximum_completed_pending_bytes = std::min(
        settings_.terrain.streaming.maximum_completed_pending_bytes, std::uint64_t{64ULL * 1024ULL * 1024ULL}
    );
    settings_.terrain.gpu.maximum_cached_tiles = std::min(
        settings_.terrain.gpu.maximum_cached_tiles, 4'096U
    );
    settings_.terrain.gpu.maximum_uploads_per_sync = std::min(
        settings_.terrain.gpu.maximum_uploads_per_sync, 4U
    );
    settings_.terrain.gpu.maximum_resident_bytes = std::min(
        settings_.terrain.gpu.maximum_resident_bytes, std::uint64_t{128ULL * 1024ULL * 1024ULL}
    );
    settings_.terrain.gpu.maximum_single_tile_bytes = std::min(
        settings_.terrain.gpu.maximum_single_tile_bytes, std::uint64_t{16ULL * 1024ULL * 1024ULL}
    );
    terrain_world_ = std::make_unique<PlanetaryTerrainWorld>(
        scheduler, device, body_, settings_.terrain
    );
}

RuntimeLunarTerrainController::~RuntimeLunarTerrainController() = default;

bool RuntimeLunarTerrainController::valid() const noexcept {
    return terrain_world_ != nullptr && terrain_world_->valid();
}

RuntimeLunarTerrainFrameResult RuntimeLunarTerrainController::update_and_submit(
    RuntimeSceneRenderer& scene,
    const RuntimeLunarTerrainFrameInput& input,
    const PlanetaryTerrainMaterial material
) {
    RuntimeLunarTerrainFrameResult result{};
    if (!valid()) {
        scene.set_far_field_moon_visible(true);
        result.diagnostics = "Lunar terrain controller is not initialized.";
        return result;
    }

    const double direction_length = std::sqrt(
        static_cast<double>(input.moon_direction_global.x) * input.moon_direction_global.x +
        static_cast<double>(input.moon_direction_global.y) * input.moon_direction_global.y +
        static_cast<double>(input.moon_direction_global.z) * input.moon_direction_global.z
    );
    if (!world::valid(input.clock) || !finite_global(input.observer_global) ||
        !std::isfinite(input.moon_distance_km) ||
        input.moon_distance_km <= lunar_radius_km ||
        !std::isfinite(direction_length) || direction_length < 0.9 || direction_length > 1.1 ||
        !finite_quaternion(input.moon_orientation_global) ||
        input.viewport_height_pixels == 0U ||
        !std::isfinite(input.vertical_fov_radians) ||
        input.vertical_fov_radians <= 0.01F || input.vertical_fov_radians >= 3.0F) {
        clear_scene(scene);
        result.diagnostics = "Lunar terrain frame input is invalid.";
        return result;
    }

    RuntimeCelestialBodyLodInput lod_input{};
    lod_input.kind = RuntimeCelestialBodyKind::moon;
    lod_input.physical_radius_km = lunar_radius_km;
    lod_input.observer_distance_km = input.moon_distance_km;
    lod_input.vertical_fov_radians = input.vertical_fov_radians;
    lod_input.viewport_height_pixels = input.viewport_height_pixels;
    result.lod = evaluate_runtime_celestial_body_lod(lod_input, settings_.lod);
    if (!result.lod.valid) {
        clear_scene(scene);
        result.diagnostics = "Lunar celestial LOD evaluation failed.";
        return result;
    }

    if (result.lod.mode == RuntimeCelestialBodyLodMode::point ||
        result.lod.mode == RuntimeCelestialBodyLodMode::analytic_sphere) {
        terrain_world_->clear_scene(scene);
        scene.set_far_field_moon_visible(true);
        result.valid = true;
        return result;
    }

    const double inverse_direction_length = 1.0 / direction_length;
    const double direction_x = input.moon_direction_global.x * inverse_direction_length;
    const double direction_y = input.moon_direction_global.y * inverse_direction_length;
    const double direction_z = input.moon_direction_global.z * inverse_direction_length;
    const double distance_m = input.moon_distance_km * 1'000.0;
    world::PlanetaryBodyDesc body_override = body_;
    body_override.center = {
        input.observer_global.x + direction_x * distance_m,
        input.observer_global.y + direction_y * distance_m,
        input.observer_global.z + direction_z * distance_m
    };
    body_override.equatorial_to_global_at_epoch =
        normalized_quaternion(input.moon_orientation_global);
    body_override.rotation_epoch_unix_seconds =
        settings_.terrain.simulation_epoch_unix_seconds +
        static_cast<double>(input.clock.ticks) /
            static_cast<double>(world::world_ticks_per_second);

    PlanetaryTerrainWorldFrameInput terrain_input{};
    terrain_input.clock = input.clock;
    terrain_input.body_override = body_override;
    terrain_input.camera_global = input.observer_global;
    terrain_input.viewport_height_pixels = input.viewport_height_pixels;
    terrain_input.vertical_fov_radians = input.vertical_fov_radians;
    terrain_input.frame_index = input.frame_index;

    result.terrain = terrain_world_->update(terrain_input);
    if (!terrain_world_->submit(scene, result.terrain, material, &result.diagnostics)) {
        terrain_world_->clear_scene(scene);
        scene.set_far_field_moon_visible(true);
        return result;
    }

    scene.set_far_field_moon_visible(false);
    result.valid = true;
    result.terrain_active = true;
    return result;
}

void RuntimeLunarTerrainController::clear_scene(RuntimeSceneRenderer& scene) noexcept {
    if (terrain_world_ != nullptr) terrain_world_->clear_scene(scene);
    scene.set_far_field_moon_visible(true);
}

} // namespace vice::runtime
