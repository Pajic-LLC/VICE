#include <vice/world/planetary_terrain.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numbers>
#include <set>

namespace {

vice::world::PlanetaryBodyDesc make_body() {
    using namespace vice::world;
    PlanetaryBodyDesc body;
    PersistentId::Bytes bytes{};
    bytes[15] = 42U;
    body.id = PersistentId{bytes};
    body.center = {1.0e9, 2.0e6, -2.0e9};
    return body;
}

double length(const vice::world::GlobalVector value) {
    return std::hypot(std::hypot(value.x, value.y), value.z);
}

bool near(const double a, const double b, const double tolerance = 1.0e-8) {
    return std::abs(a - b) <= tolerance;
}

} // namespace

int main() {
    using namespace vice::world;
    const auto body = make_body();
    const auto pose = evaluate_planetary_body_pose(body, 946'728'000.0);
    assert(pose.has_value());

    for (std::uint8_t face = 0U; face < 6U; ++face) {
        const auto centre = planetary_cube_sphere_direction(
            static_cast<PlanetaryCubeFace>(face), 0.0, 0.0
        );
        assert(centre.has_value());
        assert(near(length(*centre), 1.0));
    }

    // +X top edge and +Y right edge share a single cube-space parameter.
    for (int step = 0; step <= 16; ++step) {
        const double u = -1.0 + 2.0 * static_cast<double>(step) / 16.0;
        const auto x_face = planetary_cube_sphere_direction(
            PlanetaryCubeFace::positive_x, u, 1.0
        );
        const auto y_face = planetary_cube_sphere_direction(
            PlanetaryCubeFace::positive_y, 1.0, u
        );
        assert(x_face.has_value() && y_face.has_value());
        assert(near(x_face->x, y_face->x));
        assert(near(x_face->y, y_face->y));
        assert(near(x_face->z, y_face->z));
    }

    PlanetaryTerrainBuildSettings build;
    build.resolution = 17U;
    build.skirt_depth_m = 25.0;
    build.elevation_m = [](const double latitude, const double longitude) {
        return 120.0 * std::sin(latitude * std::numbers::pi / 180.0) +
            35.0 * std::cos(longitude * std::numbers::pi / 90.0);
    };

    std::set<std::uint8_t> seen_faces;
    for (std::uint8_t face = 0U; face < 6U; ++face) {
        const PlanetaryTerrainTileId id{
            .body = body.id,
            .face = static_cast<PlanetaryCubeFace>(face),
            .level = 0U,
            .x = 0U,
            .y = 0U,
        };
        const auto tile = build_planetary_terrain_tile(body, id, build);
        assert(tile);
        assert(tile.mesh.vertices.size() == 17U * 17U + 4U * 17U);
        assert(!tile.mesh.indices.empty());
        assert(tile.mesh.surface_vertex_count==17U*17U);
        assert(tile.mesh.surface_index_count==16U*16U*6U);
        assert(tile.mesh.indices.size() % 3U == 0U);
        assert(tile.mesh.cpu_bytes > 0U);
        assert(std::isfinite(tile.mesh.maximum_source_height_m));
        assert(std::abs(tile.mesh.maximum_source_height_m) <= 155.0);
        seen_faces.insert(face);
        for (const auto& vertex : tile.mesh.vertices) {
            assert(std::isfinite(vertex.position.x));
            assert(std::isfinite(vertex.position.y));
            assert(std::isfinite(vertex.position.z));
            assert(std::abs(length(vertex.normal) - 1.0) < 1.0e-6);
        }
        for (const std::uint32_t index : tile.mesh.indices) {
            assert(index < tile.mesh.vertices.size());
        }
        // Every non-skirt surface triangle must face away from the body centre.
        for (std::size_t i = 0U; i < 16U * 16U * 6U; i += 3U) {
            const auto& a = tile.mesh.vertices[tile.mesh.indices[i]].position;
            const auto& b = tile.mesh.vertices[tile.mesh.indices[i + 1U]].position;
            const auto& c = tile.mesh.vertices[tile.mesh.indices[i + 2U]].position;
            const GlobalVector ab{b.x - a.x, b.y - a.y, b.z - a.z};
            const GlobalVector ac{c.x - a.x, c.y - a.y, c.z - a.z};
            const GlobalVector normal{
                ab.y * ac.z - ab.z * ac.y,
                ab.z * ac.x - ab.x * ac.z,
                ab.x * ac.y - ab.y * ac.x,
            };
            assert(normal.x * (a.x + b.x + c.x) +
                   normal.y * (a.y + b.y + c.y) +
                   normal.z * (a.z + b.z + c.z) > 0.0);
        }
    }
    assert(seen_faces.size() == 6U);

    PlanetaryTerrainTileId invalid{
        .body = body.id,
        .face = PlanetaryCubeFace::positive_x,
        .level = 2U,
        .x = 4U,
        .y = 0U,
    };
    assert(!planetary_terrain_tile_id_valid(invalid));
    invalid.level = 31U;
    assert(!planetary_terrain_tile_id_valid(invalid));

    auto too_small = build;
    too_small.maximum_vertices = 100U;
    const auto over_budget = build_planetary_terrain_tile(body, {
        .body = body.id,
        .face = PlanetaryCubeFace::positive_x,
        .level = 0U,
        .x = 0U,
        .y = 0U,
    }, too_small);
    assert(!over_budget);

    auto bad_height = build;
    bad_height.elevation_m = [](double, double) {
        return std::numeric_limits<double>::quiet_NaN();
    };
    const auto invalid_height = build_planetary_terrain_tile(body, {
        .body = body.id,
        .face = PlanetaryCubeFace::positive_x,
        .level = 0U,
        .x = 0U,
        .y = 0U,
    }, bad_height);
    assert(!invalid_height);

    PlanetaryTerrainLodSettings lod;
    lod.viewport_height_pixels = 1080U;
    lod.vertical_fov_radians = 1.0;
    lod.level_zero_geometric_error_m = 3'000'000.0;
    lod.target_error_pixels = 4.0;
    lod.maximum_level = 7U;
    lod.maximum_selected_tiles = 2'000U;

    const GlobalPosition camera{
        body.center.x + body.equatorial_radius_m + 12'000.0,
        body.center.y + 12'000.0,
        body.center.z - 4'000.0,
    };
    const auto near_selection = select_planetary_terrain_lod(
        body, *pose, camera, lod
    );
    assert(near_selection);
    assert(!near_selection.tiles.empty());
    assert(near_selection.tiles.size() <= lod.maximum_selected_tiles);
    assert(std::all_of(near_selection.tiles.begin(), near_selection.tiles.end(),
        [](const auto& selected) {
            return selected.tile.level <= 7U &&
                std::isfinite(selected.projected_error_pixels) &&
                selected.projected_error_pixels >= 0.0;
        }));

    auto far_lod = lod;
    far_lod.target_error_pixels = 4.0;
    const GlobalPosition far_camera{
        body.center.x + 4.0e8,
        body.center.y,
        body.center.z,
    };
    const auto far_selection = select_planetary_terrain_lod(
        body, *pose, far_camera, far_lod
    );
    assert(far_selection);
    assert(!far_selection.tiles.empty());
    assert(far_selection.tiles.size() <= near_selection.tiles.size());
    assert(std::none_of(far_selection.tiles.begin(), far_selection.tiles.end(),
        [](const auto& selected) {
            return selected.tile.face == PlanetaryCubeFace::negative_x;
        }));

    std::vector<PlanetaryTerrainTileId> previous_splits;
    for (const auto& selected : near_selection.tiles) {
        if (selected.tile.level < lod.maximum_level) {
            previous_splits.push_back(selected.tile);
        }
    }
    const auto hysteresis_selection = select_planetary_terrain_lod(
        body, *pose, camera, lod, previous_splits
    );
    assert(hysteresis_selection);

    lod.maximum_selected_tiles = 6U;
    const auto capped = select_planetary_terrain_lod(body, *pose, camera, lod);
    assert(capped);
    assert(capped.tiles.size() <= 6U);

    std::cout << "cube-sphere tile mesh, skirts, edge mapping, budgets and SSE LOD passed\n";
    return 0;
}
