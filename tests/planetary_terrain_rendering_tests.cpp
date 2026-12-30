#include <vice/runtime/planetary_terrain_rendering.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>

namespace {

vice::world::PlanetaryBodyDesc make_body() {
    using namespace vice::world;
    PlanetaryBodyDesc body;
    PersistentId::Bytes bytes{};
    bytes[15] = 77U;
    body.id = PersistentId{bytes};
    body.center = {1.0e9, 2.0e6, -2.0e9};
    return body;
}

double length(const vice::render::MeshVertex& vertex) {
    return std::hypot(
        std::hypot(vertex.normal[0], vertex.normal[1]),
        vertex.normal[2]
    );
}

} // namespace

int main() {
    using namespace vice;
    const auto body = make_body();
    const auto pose = world::evaluate_planetary_body_pose(body, 946'728'000.0);
    assert(pose.has_value());

    world::PlanetaryTerrainBuildSettings source;
    source.resolution = 17U;
    source.skirt_depth_m = 30.0;
    source.elevation_m = [](const double latitude, const double longitude) {
        return 350.0 * std::sin(latitude * std::numbers::pi / 180.0) +
            90.0 * std::cos(longitude * std::numbers::pi / 45.0);
    };
    const world::PlanetaryTerrainTileId tile_id{
        .body = body.id,
        .face = world::PlanetaryCubeFace::positive_x,
        .level = 4U,
        .x = 8U,
        .y = 7U,
    };
    const auto tile = world::build_planetary_terrain_tile(body, tile_id, source);
    assert(tile);
    assert(tile.mesh.surface_vertex_count == 17U * 17U);
    assert(tile.mesh.surface_index_count == 16U * 16U * 6U);

    const auto converted = runtime::build_runtime_planetary_terrain_mesh(
        body, *pose, tile.mesh
    );
    assert(converted);
    assert(converted.record.runtime_generated);
    assert(converted.record.path.empty());
    assert(converted.record.resource_id.valid());
    assert(converted.record.asset.version == render::mesh_asset_format_version_v3);
    assert(converted.record.asset.stable_id == converted.record.resource_id.value.bytes());
    assert(converted.record.asset.vertices.size() == tile.mesh.vertices.size());
    assert(converted.record.asset.indices == tile.mesh.indices);
    assert(converted.record.asset.source_fingerprint != 0U);
    assert(converted.instance.mesh == converted.record.resource_id);
    assert(converted.instance.spatial.global_position != body.center);

    // The source body is positioned billions of metres away. GPU vertex
    // positions must stay in a small tile-local frame rather than inherit
    // those planet-scale global coordinates.
    double maximum_local_coordinate = 0.0;
    for (const auto& vertex : converted.record.asset.vertices) {
        for (const float coordinate : vertex.position) {
            assert(std::isfinite(coordinate));
            maximum_local_coordinate = std::max(
                maximum_local_coordinate, std::abs(static_cast<double>(coordinate))
            );
        }
        for (const float normal : vertex.normal) assert(std::isfinite(normal));
        assert(std::abs(length(vertex) - 1.0) < 1.0e-5);
    }
    assert(maximum_local_coordinate < 1.0e6);

    // Resource identity changes when the cooked tile geometry changes, so a
    // renderer can retire stale GPU buffers and upload the replacement safely.
    auto different_source = source;
    different_source.elevation_m = [](double latitude, double longitude) {
        return 700.0 + 2.0 * std::sin(latitude * std::numbers::pi / 90.0) +
            std::cos(longitude * std::numbers::pi / 30.0);
    };
    const auto changed_tile = world::build_planetary_terrain_tile(body, tile_id, different_source);
    assert(changed_tile);
    const auto changed = runtime::build_runtime_planetary_terrain_mesh(body,*pose,changed_tile.mesh);
    assert(changed);
    assert(changed.record.asset.source_fingerprint != converted.record.asset.source_fingerprint);
    assert(changed.record.resource_id != converted.record.resource_id);
    assert(changed.instance.entity == converted.instance.entity);

    // Meshes of the same tile and same geometry must have deterministic IDs.
    const auto repeated = runtime::build_runtime_planetary_terrain_mesh(body,*pose,tile.mesh);
    assert(repeated);
    assert(repeated.record.resource_id == converted.record.resource_id);
    assert(repeated.instance.entity == converted.instance.entity);
    assert(repeated.record.asset.source_fingerprint == converted.record.asset.source_fingerprint);

    CookedMeshCatalog catalog;
    std::string catalog_diagnostics;
    assert(catalog.upsert_runtime_record(converted.record, &catalog_diagnostics));
    assert(catalog_diagnostics.empty());
    assert(catalog.find(converted.record.resource_id) != nullptr);
    auto malformed_record = converted.record;
    malformed_record.asset.indices.front() = std::numeric_limits<std::uint32_t>::max();
    assert(!catalog.upsert_runtime_record(std::move(malformed_record), &catalog_diagnostics));
    assert(catalog.find(converted.record.resource_id) != nullptr);
    assert(catalog.erase_runtime_record(converted.record.resource_id));
    assert(catalog.find(converted.record.resource_id) == nullptr);

    // A missing or corrupt source surface is rejected before publication.
    auto invalid = tile.mesh;
    invalid.indices.back() = std::numeric_limits<std::uint32_t>::max();
    assert(!runtime::build_runtime_planetary_terrain_mesh(body,*pose,invalid));

    auto mismatched_body = body;
    world::PersistentId::Bytes other_bytes{};
    other_bytes[15] = 78U;
    mismatched_body.id = world::PersistentId{other_bytes};
    assert(!runtime::build_runtime_planetary_terrain_mesh(mismatched_body,*pose,tile.mesh));

    std::cout << "planetary tile conversion, local-space precision and deterministic resource identity passed\n";
    return 0;
}
