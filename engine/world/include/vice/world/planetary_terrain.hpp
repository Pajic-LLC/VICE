#pragma once

#include <vice/world/planetary_body.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vice::world {

enum class PlanetaryCubeFace : std::uint8_t {
    positive_x,
    negative_x,
    positive_y,
    negative_y,
    positive_z,
    negative_z,
};

struct PlanetaryTerrainTileId {
    PersistentId body{};
    PlanetaryCubeFace face = PlanetaryCubeFace::positive_x;
    std::uint8_t level = 0U;
    std::uint32_t x = 0U;
    std::uint32_t y = 0U;

    friend bool operator==(const PlanetaryTerrainTileId&, const PlanetaryTerrainTileId&) = default;
};

[[nodiscard]] bool planetary_terrain_tile_id_valid(
    const PlanetaryTerrainTileId& tile
) noexcept;

// Face coordinates are in [-1, 1]. The six faces use one shared cube mapping,
// so independently generated adjacent faces produce bit-identical edge rays.
[[nodiscard]] std::optional<GlobalVector> planetary_cube_sphere_direction(
    PlanetaryCubeFace face,
    double u,
    double v
) noexcept;

struct PlanetaryTerrainVertex {
    BodyFixedPosition position{};
    GlobalVector normal{};
    float u = 0.0F;
    float v = 0.0F;
    bool skirt = false;
};

struct PlanetaryTerrainMesh {
    PlanetaryTerrainTileId tile{};
    std::vector<PlanetaryTerrainVertex> vertices;
    std::vector<std::uint32_t> indices;
    // Prefix ranges exclude radial skirts from collision cooking.
    std::uint32_t surface_vertex_count = 0U;
    std::uint32_t surface_index_count = 0U;
    double maximum_source_height_m = 0.0;
    std::uint64_t cpu_bytes = 0U;
};

struct PlanetaryTerrainBuildSettings {
    // Number of vertices on an edge, including both edge endpoints.
    std::uint16_t resolution = 33U;
    double skirt_depth_m = 40.0;
    std::uint32_t maximum_vertices = 100'000U;
    // Called with geodetic latitude and east-positive longitude in degrees.
    // Neighbouring tiles must share the same deterministic sampler.
    std::function<double(double latitude_degrees, double longitude_degrees)> elevation_m;
};

struct PlanetaryTerrainBuildResult {
    PlanetaryTerrainMesh mesh;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

[[nodiscard]] PlanetaryTerrainBuildResult build_planetary_terrain_tile(
    const PlanetaryBodyDesc& body,
    const PlanetaryTerrainTileId& tile,
    const PlanetaryTerrainBuildSettings& settings
);

struct PlanetaryTerrainLodSettings {
    std::uint32_t viewport_height_pixels = 1080U;
    double vertical_fov_radians = 1.0471975511965976;
    double target_error_pixels = 2.0;
    double split_hysteresis = 0.15;
    // Conservative geometric error for a level-zero face, in metres. It is
    // divided by four per level; callers should derive it from source bounds.
    double level_zero_geometric_error_m = 500'000.0;
    std::uint8_t maximum_level = 12U;
    std::uint32_t maximum_selected_tiles = 8'192U;
};

struct PlanetaryTerrainLodTile {
    PlanetaryTerrainTileId tile{};
    double projected_error_pixels = 0.0;
    double distance_to_camera_m = 0.0;
};

struct PlanetaryTerrainLodResult {
    std::vector<PlanetaryTerrainLodTile> tiles;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

// Selects deterministic visible tile leaves. previous_split_tiles are the
// nodes that were split last frame and provide merge hysteresis.
[[nodiscard]] PlanetaryTerrainLodResult select_planetary_terrain_lod(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    GlobalPosition camera_global,
    const PlanetaryTerrainLodSettings& settings,
    std::span<const PlanetaryTerrainTileId> previous_split_tiles = {}
);

} // namespace vice::world
