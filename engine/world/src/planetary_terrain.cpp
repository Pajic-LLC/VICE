#include <vice/world/planetary_terrain.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

namespace vice::world {
namespace {

constexpr double pi = std::numbers::pi_v<double>;
constexpr double degrees_to_radians = pi / 180.0;
constexpr double radians_to_degrees = 180.0 / pi;

[[nodiscard]] double dot(const GlobalVector a, const GlobalVector b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] GlobalVector subtract(const BodyFixedPosition a, const BodyFixedPosition b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

[[nodiscard]] GlobalVector subtract(const GlobalVector a, const GlobalVector b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

[[nodiscard]] GlobalVector cross(const GlobalVector a, const GlobalVector b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

[[nodiscard]] double length(const GlobalVector value) noexcept {
    return std::hypot(std::hypot(value.x, value.y), value.z);
}

[[nodiscard]] GlobalVector normalize(const GlobalVector value) noexcept {
    const double magnitude = length(value);
    if (!std::isfinite(magnitude) || magnitude <= 1.0e-18) return {};
    return {value.x / magnitude, value.y / magnitude, value.z / magnitude};
}

[[nodiscard]] double wrap_longitude_degrees(const double value) noexcept {
    double wrapped = std::remainder(value, 360.0);
    if (wrapped < -180.0) wrapped += 360.0;
    if (wrapped > 180.0) wrapped -= 360.0;
    return wrapped;
}

[[nodiscard]] bool valid_face(const PlanetaryCubeFace face) noexcept {
    return static_cast<std::uint8_t>(face) <=
        static_cast<std::uint8_t>(PlanetaryCubeFace::negative_z);
}

[[nodiscard]] GlobalVector cube_position(
    const PlanetaryCubeFace face,
    const double u,
    const double v
) noexcept {
    switch (face) {
        case PlanetaryCubeFace::positive_x: return {1.0, v, -u};
        case PlanetaryCubeFace::negative_x: return {-1.0, v, u};
        case PlanetaryCubeFace::positive_y: return {u, 1.0, -v};
        case PlanetaryCubeFace::negative_y: return {u, -1.0, v};
        case PlanetaryCubeFace::positive_z: return {u, v, 1.0};
        case PlanetaryCubeFace::negative_z: return {-u, v, -1.0};
    }
    return {};
}

[[nodiscard]] GlobalVector ellipsoid_normal(
    const PlanetaryBodyDesc& body,
    const BodyFixedPosition position
) noexcept {
    return normalize({
        position.x / (body.equatorial_radius_m * body.equatorial_radius_m),
        position.y / (body.polar_radius_m * body.polar_radius_m),
        position.z / (body.equatorial_radius_m * body.equatorial_radius_m),
    });
}

[[nodiscard]] std::optional<BodyFixedPosition> sample_surface(
    const PlanetaryBodyDesc& body,
    const PlanetaryTerrainBuildSettings& settings,
    const double latitude_degrees,
    const double longitude_degrees,
    double& sampled_height
) {
    const double longitude = wrap_longitude_degrees(longitude_degrees);
    sampled_height = settings.elevation_m(latitude_degrees, longitude);
    if (!std::isfinite(sampled_height) ||
        sampled_height <= -body.polar_radius_m + 0.001 ||
        std::abs(sampled_height) > 1.0e9) {
        return std::nullopt;
    }
    return geodetic_to_body_fixed(
        body, {latitude_degrees, longitude, sampled_height}
    );
}

[[nodiscard]] GlobalVector terrain_normal(
    const PlanetaryBodyDesc& body,
    const PlanetaryTerrainBuildSettings& settings,
    const double latitude_degrees,
    const double longitude_degrees,
    const BodyFixedPosition centre,
    const GlobalVector direction
) {
    constexpr double angular_step_degrees = 1.0e-4;
    const double low_latitude = std::max(-90.0, latitude_degrees - angular_step_degrees);
    const double high_latitude = std::min(90.0, latitude_degrees + angular_step_degrees);
    const double low_longitude = wrap_longitude_degrees(longitude_degrees - angular_step_degrees);
    const double high_longitude = wrap_longitude_degrees(longitude_degrees + angular_step_degrees);
    double ignored_height = 0.0;
    const auto low_lat = sample_surface(
        body, settings, low_latitude, longitude_degrees, ignored_height
    );
    const auto high_lat = sample_surface(
        body, settings, high_latitude, longitude_degrees, ignored_height
    );
    const auto low_lon = sample_surface(
        body, settings, latitude_degrees, low_longitude, ignored_height
    );
    const auto high_lon = sample_surface(
        body, settings, latitude_degrees, high_longitude, ignored_height
    );
    if (!low_lat || !high_lat || !low_lon || !high_lon) {
        return ellipsoid_normal(body, centre);
    }
    const GlobalVector d_lat = subtract(*high_lat, *low_lat);
    const GlobalVector d_lon = subtract(*high_lon, *low_lon);
    GlobalVector normal = normalize(cross(d_lon, d_lat));
    if (length(normal) <= 1.0e-12) normal = ellipsoid_normal(body, centre);
    if (dot(normal, direction) < 0.0) {
        normal = {-normal.x, -normal.y, -normal.z};
    }
    return normal;
}

[[nodiscard]] bool finite(const BodyFixedPosition value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

void append_oriented_triangle(
    PlanetaryTerrainMesh& mesh,
    const std::uint32_t a,
    const std::uint32_t b,
    const std::uint32_t c,
    const GlobalVector expected_normal
) {
    const auto& pa = mesh.vertices[a].position;
    const auto& pb = mesh.vertices[b].position;
    const auto& pc = mesh.vertices[c].position;
    const GlobalVector geometric = cross(subtract(pb, pa), subtract(pc, pa));
    if (dot(geometric, expected_normal) >= 0.0) {
        mesh.indices.insert(mesh.indices.end(), {a, b, c});
    } else {
        mesh.indices.insert(mesh.indices.end(), {a, c, b});
    }
}

[[nodiscard]] std::uint32_t grid_index(
    const std::uint32_t resolution,
    const std::uint32_t x,
    const std::uint32_t y
) noexcept {
    return y * resolution + x;
}

struct TileGeometry {
    GlobalVector centre_direction{};
    double angular_radius = 0.0;
    double projected_error_pixels = 0.0;
    double camera_distance = 0.0;
};

[[nodiscard]] std::optional<TileGeometry> evaluate_tile_geometry(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    const GlobalPosition camera,
    const PlanetaryTerrainTileId& tile,
    const PlanetaryTerrainLodSettings& settings
) {
    const double divisions = static_cast<double>(std::uint64_t{1U} << tile.level);
    const double u = -1.0 + 2.0 * (static_cast<double>(tile.x) + 0.5) / divisions;
    const double v = -1.0 + 2.0 * (static_cast<double>(tile.y) + 0.5) / divisions;
    const auto direction_value = planetary_cube_sphere_direction(tile.face, u, v);
    if (!direction_value) return std::nullopt;

    const double latitude = std::asin(std::clamp(direction_value->y, -1.0, 1.0)) *
        radians_to_degrees;
    const double longitude = std::atan2(-direction_value->z, direction_value->x) *
        radians_to_degrees;
    const auto centre_body = geodetic_to_body_fixed(body, {latitude, longitude, 0.0});
    if (!centre_body) return std::nullopt;
    const auto centre_global = body_fixed_to_global(body, pose, *centre_body);
    if (!centre_global) return std::nullopt;

    const double distance = std::hypot(
        std::hypot(camera.x - centre_global->x, camera.y - centre_global->y),
        camera.z - centre_global->z
    );
    const double half_extent = 1.0 / divisions;
    const double angular_radius = std::atan2(
        std::sqrt(2.0) * half_extent,
        std::sqrt(1.0 + u * u + v * v)
    );
    const double surface_radius = body.equatorial_radius_m;
    const double nearest_distance = std::max(
        1.0, distance - surface_radius * angular_radius
    );
    const double geometric_error = settings.level_zero_geometric_error_m /
        std::pow(4.0, static_cast<double>(tile.level));
    const double pixel_scale = static_cast<double>(settings.viewport_height_pixels) /
        (2.0 * std::tan(settings.vertical_fov_radians * 0.5));
    const double projected_error = geometric_error * pixel_scale / nearest_distance;

    return TileGeometry{
        .centre_direction = normalize({
            centre_global->x - body.center.x,
            centre_global->y - body.center.y,
            centre_global->z - body.center.z,
        }),
        .angular_radius = angular_radius,
        .projected_error_pixels = projected_error,
        .camera_distance = distance,
    };
}

[[nodiscard]] bool visible_from_camera(
    const PlanetaryBodyDesc& body,
    const GlobalPosition camera,
    const TileGeometry& geometry
) noexcept {
    const GlobalVector camera_offset{
        camera.x - body.center.x,
        camera.y - body.center.y,
        camera.z - body.center.z,
    };
    const double camera_radius = length(camera_offset);
    if (camera_radius <= body.polar_radius_m) return true;
    const GlobalVector camera_direction = normalize(camera_offset);
    const double radius_ratio = std::clamp(
        body.polar_radius_m / camera_radius, 0.0, 1.0
    );
    const double sin_horizon = std::sqrt(std::max(0.0, 1.0 - radius_ratio * radius_ratio));
    const double centre_cosine = dot(camera_direction, geometry.centre_direction);
    const double tile_radius = std::clamp(geometry.angular_radius, 0.0, pi * 0.5);
    // A spherical tile is visible when its nearest angular edge reaches the
    // horizon: cos(theta - tileRadius) >= R / cameraRadius.
    const double minimum_visible_cosine =
        radius_ratio * std::cos(tile_radius) - sin_horizon * std::sin(tile_radius);
    return centre_cosine >= minimum_visible_cosine;
}

[[nodiscard]] PlanetaryTerrainTileId child_tile(
    const PlanetaryTerrainTileId parent,
    const std::uint32_t child_x,
    const std::uint32_t child_y
) noexcept {
    return PlanetaryTerrainTileId{
        .body = parent.body,
        .face = parent.face,
        .level = static_cast<std::uint8_t>(parent.level + 1U),
        .x = parent.x * 2U + child_x,
        .y = parent.y * 2U + child_y,
    };
}

} // namespace

bool planetary_terrain_tile_id_valid(const PlanetaryTerrainTileId& tile) noexcept {
    if (tile.body.is_nil() || !valid_face(tile.face) || tile.level > 30U) return false;
    const std::uint32_t edge = std::uint32_t{1U} << tile.level;
    return tile.x < edge && tile.y < edge;
}

std::optional<GlobalVector> planetary_cube_sphere_direction(
    const PlanetaryCubeFace face,
    const double u,
    const double v
) noexcept {
    if (!valid_face(face) || !std::isfinite(u) || !std::isfinite(v) ||
        u < -1.0 || u > 1.0 || v < -1.0 || v > 1.0) {
        return std::nullopt;
    }
    const GlobalVector direction = normalize(cube_position(face, u, v));
    if (length(direction) <= 1.0e-12) return std::nullopt;
    return direction;
}

PlanetaryTerrainBuildResult build_planetary_terrain_tile(
    const PlanetaryBodyDesc& body,
    const PlanetaryTerrainTileId& tile,
    const PlanetaryTerrainBuildSettings& settings
) {
    PlanetaryTerrainBuildResult result;
    if (!planetary_body_desc_valid(body) || !planetary_terrain_tile_id_valid(tile) ||
        tile.body != body.id) {
        result.diagnostics = "Invalid planetary body or tile identity.";
        return result;
    }
    if (settings.resolution < 3U || settings.resolution > 257U ||
        !std::isfinite(settings.skirt_depth_m) || settings.skirt_depth_m < 0.0 ||
        settings.skirt_depth_m > body.equatorial_radius_m * 0.25 ||
        settings.maximum_vertices == 0U || !settings.elevation_m) {
        result.diagnostics = "Invalid planetary terrain build settings.";
        return result;
    }

    const std::uint32_t resolution = settings.resolution;
    const std::uint64_t surface_vertex_count =
        static_cast<std::uint64_t>(resolution) * resolution;
    const std::uint64_t skirt_vertex_count = 8ULL * resolution;
    if (surface_vertex_count + skirt_vertex_count > settings.maximum_vertices ||
        surface_vertex_count + skirt_vertex_count >
            static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max())) {
        result.diagnostics = "Terrain tile exceeds its vertex budget.";
        return result;
    }

    result.mesh.tile = tile;
    result.mesh.vertices.reserve(static_cast<std::size_t>(
        surface_vertex_count + skirt_vertex_count
    ));
    const std::uint32_t cells = resolution - 1U;
    const double divisions = static_cast<double>(std::uint64_t{1U} << tile.level);
    const double tile_span = 2.0 / divisions;
    double maximum_height = -std::numeric_limits<double>::infinity();

    for (std::uint32_t y = 0U; y < resolution; ++y) {
        for (std::uint32_t x = 0U; x < resolution; ++x) {
            const double u = -1.0 + (static_cast<double>(tile.x) +
                static_cast<double>(x) / static_cast<double>(cells)) * tile_span;
            const double v = -1.0 + (static_cast<double>(tile.y) +
                static_cast<double>(y) / static_cast<double>(cells)) * tile_span;
            const auto direction = planetary_cube_sphere_direction(tile.face, u, v);
            if (!direction) {
                result.diagnostics = "Cube-sphere mapping produced an invalid direction.";
                return result;
            }
            const double latitude = std::asin(std::clamp(direction->y, -1.0, 1.0)) *
                radians_to_degrees;
            const double longitude = std::atan2(-direction->z, direction->x) *
                radians_to_degrees;
            double height = 0.0;
            const auto position = sample_surface(
                body, settings, latitude, longitude, height
            );
            if (!position) {
                result.diagnostics = "Elevation sampler returned an invalid height.";
                return result;
            }
            maximum_height = std::max(maximum_height, height);
            const GlobalVector normal = terrain_normal(
                body, settings, latitude, longitude, *position, *direction
            );
            if (!finite(*position) || !std::isfinite(normal.x) ||
                !std::isfinite(normal.y) || !std::isfinite(normal.z)) {
                result.diagnostics = "Terrain vertex contains non-finite data.";
                return result;
            }
            result.mesh.vertices.push_back(PlanetaryTerrainVertex{
                .position = *position,
                .normal = normal,
                .u = static_cast<float>(static_cast<double>(x) / cells),
                .v = static_cast<float>(static_cast<double>(y) / cells),
                .skirt = false,
            });
        }
    }

    result.mesh.maximum_source_height_m = maximum_height;
    result.mesh.surface_vertex_count = static_cast<std::uint32_t>(result.mesh.vertices.size());
    result.mesh.indices.reserve(static_cast<std::size_t>(cells) * cells * 6U +
                                static_cast<std::size_t>(8U * cells) * 6U);

    for (std::uint32_t y = 0U; y < cells; ++y) {
        for (std::uint32_t x = 0U; x < cells; ++x) {
            const std::uint32_t a = grid_index(resolution, x, y);
            const std::uint32_t b = grid_index(resolution, x + 1U, y);
            const std::uint32_t c = grid_index(resolution, x, y + 1U);
            const std::uint32_t d = grid_index(resolution, x + 1U, y + 1U);
            const GlobalVector expected = normalize({
                result.mesh.vertices[a].position.x + result.mesh.vertices[b].position.x +
                    result.mesh.vertices[c].position.x + result.mesh.vertices[d].position.x,
                result.mesh.vertices[a].position.y + result.mesh.vertices[b].position.y +
                    result.mesh.vertices[c].position.y + result.mesh.vertices[d].position.y,
                result.mesh.vertices[a].position.z + result.mesh.vertices[b].position.z +
                    result.mesh.vertices[c].position.z + result.mesh.vertices[d].position.z,
            });
            append_oriented_triangle(result.mesh, a, b, d, expected);
            append_oriented_triangle(result.mesh, a, d, c, expected);
        }
    }

    result.mesh.surface_index_count = static_cast<std::uint32_t>(result.mesh.indices.size());

    if (settings.skirt_depth_m > 0.0) {
        const double centre_u = -1.0 + (static_cast<double>(tile.x) + 0.5) * tile_span;
        const double centre_v = -1.0 + (static_cast<double>(tile.y) + 0.5) * tile_span;
        const auto centre_direction = planetary_cube_sphere_direction(
            tile.face, centre_u, centre_v
        ).value_or(GlobalVector{1.0, 0.0, 0.0});
        std::array<std::vector<std::uint32_t>, 4U> edges;
        edges[0].reserve(resolution);
        edges[1].reserve(resolution);
        edges[2].reserve(resolution);
        edges[3].reserve(resolution);
        for (std::uint32_t i = 0U; i < resolution; ++i) {
            edges[0].push_back(grid_index(resolution, 0U, i));
            edges[1].push_back(grid_index(resolution, resolution - 1U, i));
            edges[2].push_back(grid_index(resolution, i, 0U));
            edges[3].push_back(grid_index(resolution, i, resolution - 1U));
        }

        for (const auto& edge : edges) {
            const std::uint32_t skirt_start =
                static_cast<std::uint32_t>(result.mesh.vertices.size());
            for (const std::uint32_t top_index : edge) {
                const auto& top = result.mesh.vertices[top_index];
                const GlobalVector radial = normalize({
                    top.position.x, top.position.y, top.position.z
                });
                result.mesh.vertices.push_back(PlanetaryTerrainVertex{
                    .position = {
                        top.position.x - radial.x * settings.skirt_depth_m,
                        top.position.y - radial.y * settings.skirt_depth_m,
                        top.position.z - radial.z * settings.skirt_depth_m,
                    },
                    .normal = top.normal,
                    .u = top.u,
                    .v = top.v,
                    .skirt = true,
                });
            }
            for (std::uint32_t i = 0U; i + 1U < resolution; ++i) {
                const std::uint32_t top_a = edge[i];
                const std::uint32_t top_b = edge[i + 1U];
                const std::uint32_t skirt_a = skirt_start + i;
                const std::uint32_t skirt_b = skirt_start + i + 1U;
                const auto& pa = result.mesh.vertices[top_a].position;
                const auto& pb = result.mesh.vertices[top_b].position;
                const GlobalVector edge_direction = normalize({
                    (pa.x + pb.x) * 0.5,
                    (pa.y + pb.y) * 0.5,
                    (pa.z + pb.z) * 0.5,
                });
                GlobalVector side_outward = subtract(edge_direction, centre_direction);
                side_outward = normalize(side_outward);
                append_oriented_triangle(
                    result.mesh, top_a, skirt_a, skirt_b, side_outward
                );
                append_oriented_triangle(
                    result.mesh, top_a, skirt_b, top_b, side_outward
                );
            }
        }
    }

    result.mesh.cpu_bytes =
        static_cast<std::uint64_t>(result.mesh.vertices.size()) *
            static_cast<std::uint64_t>(sizeof(PlanetaryTerrainVertex)) +
        static_cast<std::uint64_t>(result.mesh.indices.size()) *
            static_cast<std::uint64_t>(sizeof(std::uint32_t));
    return result;
}

PlanetaryTerrainLodResult select_planetary_terrain_lod(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    const GlobalPosition camera_global,
    const PlanetaryTerrainLodSettings& settings,
    const std::span<const PlanetaryTerrainTileId> previous_split_tiles
) {
    PlanetaryTerrainLodResult result;
    if (!planetary_body_desc_valid(body) ||
        !vice::world::finite(camera_global) ||
        pose.body_id != body.id ||
        pose.center != body.center ||
        !planetary_quaternion_valid(pose.body_to_global) ||
        !planetary_quaternion_valid(pose.global_to_body) ||
        settings.viewport_height_pixels == 0U ||
        !std::isfinite(settings.vertical_fov_radians) ||
        settings.vertical_fov_radians <= 0.01 ||
        settings.vertical_fov_radians >= pi - 0.01 ||
        !std::isfinite(settings.target_error_pixels) ||
        settings.target_error_pixels <= 0.0 ||
        !std::isfinite(settings.split_hysteresis) ||
        settings.split_hysteresis < 0.0 || settings.split_hysteresis >= 0.5 ||
        !std::isfinite(settings.level_zero_geometric_error_m) ||
        settings.level_zero_geometric_error_m <= 0.0 ||
        settings.maximum_level > 24U ||
        settings.maximum_selected_tiles < 6U ||
        settings.maximum_selected_tiles > 1'000'000U) {
        result.diagnostics = "Invalid planetary terrain LOD settings, body, pose or camera.";
        return result;
    }

    const GlobalVector camera_offset{
        camera_global.x - body.center.x,
        camera_global.y - body.center.y,
        camera_global.z - body.center.z,
    };
    if (length(camera_offset) < 1.0e-6) {
        result.diagnostics = "Terrain LOD requires a camera away from the body centre.";
        return result;
    }

    const auto was_split = [&](const PlanetaryTerrainTileId& tile) {
        return std::find(previous_split_tiles.begin(), previous_split_tiles.end(), tile) !=
            previous_split_tiles.end();
    };

    std::vector<PlanetaryTerrainTileId> selected;
    selected.reserve(settings.maximum_selected_tiles);
    const auto visit = [&](const auto& self, const PlanetaryTerrainTileId& tile,
                           const std::size_t root_start, const std::size_t face_budget) -> void {
        const auto geometry = evaluate_tile_geometry(
            body, pose, camera_global, tile, settings
        );
        if (!geometry || !visible_from_camera(body, camera_global, *geometry)) return;

        const double hysteresis_factor = was_split(tile)
            ? (1.0 - settings.split_hysteresis)
            : (1.0 + settings.split_hysteresis);
        const bool wants_split = tile.level < settings.maximum_level &&
            geometry->projected_error_pixels >
                settings.target_error_pixels * hysteresis_factor;
        const std::size_t start = selected.size();
        if (wants_split && selected.size() - root_start + 4U <= face_budget) {
            for (std::uint32_t child_y = 0U; child_y < 2U; ++child_y) {
                for (std::uint32_t child_x = 0U; child_x < 2U; ++child_x) {
                    self(self, child_tile(tile, child_x, child_y), root_start, face_budget);
                }
            }
            if (selected.size() - root_start > face_budget) {
                selected.resize(start);
                selected.push_back(tile);
            }
        } else {
            selected.push_back(tile);
        }
    };

    const std::size_t base_face_budget = settings.maximum_selected_tiles / 6U;
    const std::size_t extra_face_budget = settings.maximum_selected_tiles % 6U;
    for (std::uint8_t face_index = 0U; face_index < 6U; ++face_index) {
        const std::size_t root_start = selected.size();
        const std::size_t face_budget = base_face_budget +
            (face_index < extra_face_budget ? 1U : 0U);
        const PlanetaryTerrainTileId root{
            .body = body.id,
            .face = static_cast<PlanetaryCubeFace>(face_index),
            .level = 0U,
            .x = 0U,
            .y = 0U,
        };
        visit(visit, root, root_start, face_budget);
    }

    std::sort(selected.begin(), selected.end(), [](const auto& left, const auto& right) {
        if (left.face != right.face) return left.face < right.face;
        if (left.level != right.level) return left.level < right.level;
        if (left.y != right.y) return left.y < right.y;
        return left.x < right.x;
    });

    result.tiles.reserve(selected.size());
    for (const auto& tile : selected) {
        const auto geometry = evaluate_tile_geometry(body, pose, camera_global, tile, settings);
        if (!geometry) continue;
        result.tiles.push_back(PlanetaryTerrainLodTile{
            .tile = tile,
            .projected_error_pixels = geometry->projected_error_pixels,
            .distance_to_camera_m = geometry->camera_distance,
        });
    }
    return result;
}

} // namespace vice::world
