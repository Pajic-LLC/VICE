#include <vice/runtime/planetary_terrain_rendering.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace vice::runtime {
namespace {

constexpr std::uint64_t fnv_offset = 1469598103934665603ULL;
constexpr std::uint64_t fnv_prime = 1099511628211ULL;

void hash_byte(std::uint64_t& hash, const std::uint8_t value) noexcept {
    hash ^= value;
    hash *= fnv_prime;
}

template <typename T>
void hash_value(std::uint64_t& hash, const T value) noexcept {
    const auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof(T)>>(value);
    for (const auto byte : bytes) hash_byte(hash, byte);
}

[[nodiscard]] std::uint64_t tile_hash(
    const world::PlanetaryTerrainTileId& tile,
    const std::uint64_t domain_salt
) noexcept {
    std::uint64_t hash = fnv_offset ^ domain_salt;
    for (const auto byte : tile.body.bytes()) hash_byte(hash, byte);
    hash_value(hash, static_cast<std::uint8_t>(tile.face));
    hash_value(hash, tile.level);
    hash_value(hash, tile.x);
    hash_value(hash, tile.y);
    return hash;
}

[[nodiscard]] world::PersistentId tile_persistent_id(
    const world::PlanetaryTerrainTileId& tile,
    const std::uint64_t salt
) noexcept {
    const std::uint64_t first = tile_hash(tile, salt);
    const std::uint64_t second = tile_hash(tile, salt ^ 0x9e3779b97f4a7c15ULL);
    world::PersistentId::Bytes bytes{};
    for (std::size_t i = 0U; i < 8U; ++i) {
        bytes[i] = static_cast<std::uint8_t>((first >> (i * 8U)) & 0xffU);
        bytes[i + 8U] = static_cast<std::uint8_t>((second >> (i * 8U)) & 0xffU);
    }
    // RFC-4122 variant and a private version nibble make synthetic runtime
    // IDs easy to distinguish from authored/random persistent identifiers.
    bytes[6] = static_cast<std::uint8_t>((bytes[6] & 0x0fU) | 0x50U);
    bytes[8] = static_cast<std::uint8_t>((bytes[8] & 0x3fU) | 0x80U);
    if (std::all_of(bytes.begin(), bytes.end(), [](const auto byte) { return byte == 0U; })) {
        bytes[15] = 1U;
    }
    return world::PersistentId{bytes};
}

[[nodiscard]] bool finite(const world::GlobalVector value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] world::GlobalVector subtract(
    const world::GlobalPosition left,
    const world::GlobalPosition right
) noexcept {
    return {left.x - right.x, left.y - right.y, left.z - right.z};
}

[[nodiscard]] world::GlobalVector normalize(const world::GlobalVector value) noexcept {
    const double magnitude = std::hypot(std::hypot(value.x, value.y), value.z);
    if (!std::isfinite(magnitude) || magnitude <= 1.0e-15) return {};
    return {value.x / magnitude, value.y / magnitude, value.z / magnitude};
}

void hash_asset(std::uint64_t& hash, const render::MeshAsset& asset) noexcept {
    for (const auto& vertex : asset.vertices) {
        for (const float value : vertex.position) hash_value(hash, std::bit_cast<std::uint32_t>(value));
        for (const float value : vertex.color) hash_value(hash, std::bit_cast<std::uint32_t>(value));
        for (const float value : vertex.normal) hash_value(hash, std::bit_cast<std::uint32_t>(value));
        for (const float value : vertex.uv) hash_value(hash, std::bit_cast<std::uint32_t>(value));
    }
    for (const auto index : asset.indices) hash_value(hash, index);
}

} // namespace

RuntimePlanetaryTerrainMeshBuildResult build_runtime_planetary_terrain_mesh(
    const world::PlanetaryBodyDesc& body,
    const world::PlanetaryBodyPose& pose,
    const world::PlanetaryTerrainMesh& mesh,
    const std::optional<world::ResourceId> material
) {
    RuntimePlanetaryTerrainMeshBuildResult result;
    if (!world::planetary_body_desc_valid(body) ||
        pose.body_id != body.id || pose.center != body.center ||
        !world::planetary_quaternion_valid(pose.body_to_global) ||
        !world::planetary_quaternion_valid(pose.global_to_body) ||
        !world::planetary_terrain_tile_id_valid(mesh.tile) ||
        mesh.tile.body != body.id ||
        mesh.surface_vertex_count == 0U ||
        mesh.surface_vertex_count > mesh.vertices.size() ||
        mesh.surface_index_count == 0U ||
        mesh.surface_index_count > mesh.indices.size() ||
        mesh.surface_index_count % 3U != 0U ||
        mesh.indices.empty() || mesh.indices.size() % 3U != 0U) {
        result.diagnostics = "Planetary terrain render conversion rejected invalid body, pose, tile or surface ranges.";
        return result;
    }
    if (material.has_value() && !material->valid()) {
        result.diagnostics = "Planetary terrain render conversion received an invalid material resource.";
        return result;
    }
    for (const auto index : mesh.indices) {
        if (index >= mesh.vertices.size()) {
            result.diagnostics = "Planetary terrain render conversion found an out-of-range mesh index.";
            return result;
        }
    }

    std::vector<world::GlobalPosition> global_positions;
    global_positions.reserve(mesh.vertices.size());
    world::GlobalPosition origin{};
    for (std::uint32_t i = 0U; i < mesh.surface_vertex_count; ++i) {
        const auto global = world::body_fixed_to_global(body, pose, mesh.vertices[i].position);
        if (!global || !world::finite(*global)) {
            result.diagnostics = "Planetary terrain render conversion failed a body-to-global position transform.";
            return result;
        }
        origin.x += global->x / static_cast<double>(mesh.surface_vertex_count);
        origin.y += global->y / static_cast<double>(mesh.surface_vertex_count);
        origin.z += global->z / static_cast<double>(mesh.surface_vertex_count);
    }
    if (!world::finite(origin)) {
        result.diagnostics = "Planetary terrain render origin is non-finite.";
        return result;
    }

    render::MeshAsset asset;
    asset.version = render::mesh_asset_format_version_v7;
    asset.vertices.reserve(mesh.vertices.size());
    global_positions.reserve(mesh.vertices.size());

    constexpr double maximum_float = static_cast<double>(std::numeric_limits<float>::max());
    for (const auto& source : mesh.vertices) {
        const auto global = world::body_fixed_to_global(body, pose, source.position);
        if (!global || !world::finite(*global)) {
            result.diagnostics = "Planetary terrain render vertex could not be transformed to global coordinates.";
            return result;
        }
        const world::GlobalPosition local{
            global->x - origin.x,
            global->y - origin.y,
            global->z - origin.z,
        };
        if (std::abs(local.x) > maximum_float ||
            std::abs(local.y) > maximum_float ||
            std::abs(local.z) > maximum_float ||
            !finite(source.normal)) {
            result.diagnostics = "Planetary terrain render vertex exceeds the local float range.";
            return result;
        }

        const world::BodyFixedPosition normal_tip{
            source.position.x + source.normal.x,
            source.position.y + source.normal.y,
            source.position.z + source.normal.z,
        };
        const auto global_tip = world::body_fixed_to_global(body, pose, normal_tip);
        if (!global_tip || !world::finite(*global_tip)) {
            result.diagnostics = "Planetary terrain render normal could not be transformed to global coordinates.";
            return result;
        }
        const auto normal = normalize(subtract(*global_tip, *global));
        if (!finite(normal) || std::hypot(std::hypot(normal.x, normal.y), normal.z) < 0.99) {
            result.diagnostics = "Planetary terrain render normal is degenerate.";
            return result;
        }

        asset.vertices.push_back(render::MeshVertex{
            .position = {
                static_cast<float>(local.x),
                static_cast<float>(local.y),
                static_cast<float>(local.z),
            },
            .color = {1.0F, 1.0F, 1.0F},
            .normal = {
                static_cast<float>(normal.x),
                static_cast<float>(normal.y),
                static_cast<float>(normal.z),
            },
            .uv = {source.u, source.v},
        });
        global_positions.push_back(*global);
    }
    asset.indices = mesh.indices;
    if (asset.vertices.empty() || asset.indices.empty()) {
        result.diagnostics = "Planetary terrain render mesh is empty.";
        return result;
    }

    std::uint64_t fingerprint = fnv_offset;
    hash_asset(fingerprint, asset);
    if (fingerprint == 0U) fingerprint = 1U;
    asset.source_fingerprint = fingerprint;
    const world::ResourceId resource{
        tile_persistent_id(mesh.tile, 0x564943455245534fULL ^ fingerprint)
    };
    asset.stable_id = resource.value.bytes();

    const world::PersistentId entity = tile_persistent_id(mesh.tile, 0x56494345454e5459ULL);
    result.record = CookedMeshRecord{
        .resource_id = resource,
        .path = {},
        .asset = std::move(asset),
        .runtime_generated = true,
        .additional_resident_geometry_bytes = 0U,
    };
    result.instance = RenderMeshInstance{
        .entity = entity,
        .mesh = resource,
        .material = material,
        .spatial = world::SpatialState{
            .global_position = origin,
            .region = {},
        },
        .authored = world::AuthoredTransform{},
    };
    return result;
}

} // namespace vice::runtime
