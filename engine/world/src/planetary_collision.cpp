#include <vice/world/planetary_collision.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <tuple>

namespace vice::world {
namespace {

[[nodiscard]] double distance(
    const GlobalPosition left,
    const GlobalPosition right
) noexcept {
    return std::hypot(
        std::hypot(left.x - right.x, left.y - right.y),
        left.z - right.z
    );
}

[[nodiscard]] bool tile_less(
    const PlanetaryTerrainTileId& left,
    const PlanetaryTerrainTileId& right
) noexcept {
    if (left.body != right.body) return left.body.to_string() < right.body.to_string();
    if (left.face != right.face) return left.face < right.face;
    if (left.level != right.level) return left.level < right.level;
    if (left.y != right.y) return left.y < right.y;
    return left.x < right.x;
}

} // namespace

std::optional<PlanetaryCollisionPatchCandidate>
make_planetary_collision_patch_candidate(
    const PlanetaryBodyDesc& body,
    const PlanetaryBodyPose& pose,
    const PlanetaryTerrainMesh& mesh
) {
    if (!planetary_body_desc_valid(body) ||
        pose.body_id != body.id ||
        pose.center != body.center ||
        !planetary_quaternion_valid(pose.body_to_global) ||
        !planetary_quaternion_valid(pose.global_to_body) ||
        !planetary_terrain_tile_id_valid(mesh.tile) ||
        mesh.tile.body != body.id ||
        mesh.surface_vertex_count < 3U ||
        mesh.surface_vertex_count > mesh.vertices.size() ||
        mesh.surface_index_count == 0U ||
        mesh.surface_index_count % 3U != 0U ||
        mesh.surface_index_count > mesh.indices.size()) {
        return std::nullopt;
    }

    GlobalPosition centre{};
    for (std::uint32_t index = 0U; index < mesh.surface_vertex_count; ++index) {
        const auto& vertex = mesh.vertices[index];
        const auto global = body_fixed_to_global(body, pose, vertex.position);
        if (!global || !vice::world::finite(*global)) return std::nullopt;
        centre.x += global->x / static_cast<double>(mesh.surface_vertex_count);
        centre.y += global->y / static_cast<double>(mesh.surface_vertex_count);
        centre.z += global->z / static_cast<double>(mesh.surface_vertex_count);
    }
    if (!vice::world::finite(centre)) return std::nullopt;

    double radius = 0.0;
    for (std::uint32_t index = 0U; index < mesh.surface_vertex_count; ++index) {
        const auto global = body_fixed_to_global(body, pose, mesh.vertices[index].position);
        if (!global) return std::nullopt;
        radius = std::max(radius, distance(centre, *global));
    }

    const std::uint64_t collision_vertex_bytes =
        static_cast<std::uint64_t>(mesh.surface_vertex_count) * 3ULL * sizeof(double);
    const std::uint64_t collision_index_bytes =
        static_cast<std::uint64_t>(mesh.surface_index_count) * sizeof(std::uint32_t);
    if (collision_index_bytes > std::numeric_limits<std::uint64_t>::max() -
            collision_vertex_bytes) {
        return std::nullopt;
    }

    return PlanetaryCollisionPatchCandidate{
        .tile = mesh.tile,
        .bounds_center = centre,
        .bounds_radius_m = radius,
        .triangle_count = mesh.surface_index_count / 3U,
        .resident_bytes = collision_vertex_bytes + collision_index_bytes,
    };
}

PlanetaryCollisionAdmissionPlan plan_planetary_collision_patches(
    const std::span<const PlanetaryCollisionPatchCandidate> candidates,
    const GlobalPosition simulation_focus,
    const PlanetaryCollisionAdmissionSettings& settings
) {
    PlanetaryCollisionAdmissionPlan result;
    if (!vice::world::finite(simulation_focus) ||
        !std::isfinite(settings.maximum_surface_distance_m) ||
        settings.maximum_surface_distance_m < 0.0 ||
        settings.maximum_patch_count == 0U ||
        settings.maximum_triangle_count == 0U ||
        settings.maximum_resident_bytes == 0U) {
        result.diagnostics = "Invalid planetary collision admission settings or focus.";
        return result;
    }

    struct RankedCandidate {
        const PlanetaryCollisionPatchCandidate* candidate = nullptr;
        double distance_to_bounds_m = 0.0;
    };
    std::vector<RankedCandidate> eligible;
    eligible.reserve(candidates.size());
    std::set<std::tuple<std::string, std::uint8_t, std::uint8_t,
                        std::uint32_t, std::uint32_t>> seen;

    for (const auto& candidate : candidates) {
        ++result.considered_candidates;
        const auto key = std::tuple{
            candidate.tile.body.to_string(),
            static_cast<std::uint8_t>(candidate.tile.face),
            candidate.tile.level,
            candidate.tile.x,
            candidate.tile.y,
        };
        if (!planetary_terrain_tile_id_valid(candidate.tile) ||
            !vice::world::finite(candidate.bounds_center) ||
            !std::isfinite(candidate.bounds_radius_m) ||
            candidate.bounds_radius_m < 0.0 ||
            candidate.triangle_count == 0U ||
            candidate.resident_bytes == 0U ||
            !seen.insert(key).second) {
            result.diagnostics = "Collision candidate list contains invalid or duplicate tiles.";
            return result;
        }

        const double centre_distance = distance(candidate.bounds_center, simulation_focus);
        if (!std::isfinite(centre_distance)) {
            result.diagnostics = "Collision candidate has an invalid focus distance.";
            return result;
        }
        const double nearest_surface_distance = std::max(
            0.0, centre_distance - candidate.bounds_radius_m
        );
        if (nearest_surface_distance > settings.maximum_surface_distance_m) {
            ++result.rejected_by_distance;
            continue;
        }
        eligible.push_back({&candidate, nearest_surface_distance});
    }

    std::sort(eligible.begin(), eligible.end(), [](const auto& left, const auto& right) {
        if (left.distance_to_bounds_m != right.distance_to_bounds_m) {
            return left.distance_to_bounds_m < right.distance_to_bounds_m;
        }
        return tile_less(left.candidate->tile, right.candidate->tile);
    });

    for (const auto& ranked : eligible) {
        const auto& candidate = *ranked.candidate;
        const bool patch_limit = result.admitted_tiles.size() >= settings.maximum_patch_count;
        const bool triangle_limit = candidate.triangle_count >
            settings.maximum_triangle_count - result.admitted_triangles;
        const bool byte_limit = candidate.resident_bytes >
            settings.maximum_resident_bytes - result.admitted_bytes;
        if (patch_limit || triangle_limit || byte_limit) {
            ++result.rejected_by_budget;
            continue;
        }
        result.admitted_tiles.push_back(candidate.tile);
        result.admitted_triangles += candidate.triangle_count;
        result.admitted_bytes += candidate.resident_bytes;
    }
    return result;
}

} // namespace vice::world
