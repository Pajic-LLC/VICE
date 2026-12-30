#include <vice/rigid_body/planetary_terrain_physics.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace vice::rigid_body {
namespace {

[[nodiscard]] bool finite(const world::BodyFixedPosition value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] bool finite(const math::Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] bool finite(const math::Quat value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) &&
        std::isfinite(value.z) && std::isfinite(value.w);
}

[[nodiscard]] double length(const world::BodyFixedPosition value) noexcept {
    return std::hypot(std::hypot(value.x, value.y), value.z);
}

[[nodiscard]] std::uint64_t hash_word(std::uint64_t hash, const std::uint64_t value) noexcept {
    constexpr std::uint64_t prime = 1099511628211ULL;
    for (unsigned byte = 0U; byte < 8U; ++byte) {
        hash ^= (value >> (byte * 8U)) & 0xffULL;
        hash *= prime;
    }
    return hash;
}

[[nodiscard]] std::uint64_t geometry_fingerprint(
    const world::PlanetaryTerrainMesh& mesh
) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    hash = hash_word(hash, mesh.surface_vertex_count);
    hash = hash_word(hash, mesh.surface_index_count);
    for (std::uint32_t index = 0U; index < mesh.surface_vertex_count; ++index) {
        const auto& position = mesh.vertices[index].position;
        hash = hash_word(hash, std::bit_cast<std::uint64_t>(position.x));
        hash = hash_word(hash, std::bit_cast<std::uint64_t>(position.y));
        hash = hash_word(hash, std::bit_cast<std::uint64_t>(position.z));
    }
    for (std::uint32_t index = 0U; index < mesh.surface_index_count; ++index) {
        hash = hash_word(hash, mesh.indices[index]);
    }
    return hash == 0U ? 1U : hash;
}

[[nodiscard]] bool same_pose(
    const math::Vec3 current_position,
    const math::Quat current_orientation,
    const math::Vec3 position,
    const math::Quat orientation
) noexcept {
    constexpr float tolerance = 1.0e-5F;
    return std::abs(current_position.x - position.x) <= tolerance &&
        std::abs(current_position.y - position.y) <= tolerance &&
        std::abs(current_position.z - position.z) <= tolerance &&
        std::abs(current_orientation.x - orientation.x) <= tolerance &&
        std::abs(current_orientation.y - orientation.y) <= tolerance &&
        std::abs(current_orientation.z - orientation.z) <= tolerance &&
        std::abs(current_orientation.w - orientation.w) <= tolerance;
}

[[nodiscard]] std::optional<math::Quat> physics_orientation(
    const world::PlanetaryBodyPose& pose
) noexcept {
    math::Quat orientation{
        static_cast<float>(pose.body_to_global.x),
        static_cast<float>(pose.body_to_global.y),
        static_cast<float>(pose.body_to_global.z),
        static_cast<float>(pose.body_to_global.w),
    };
    if (!finite(orientation)) return std::nullopt;
    const float length_squared = orientation.x * orientation.x +
        orientation.y * orientation.y + orientation.z * orientation.z +
        orientation.w * orientation.w;
    if (!std::isfinite(length_squared) || length_squared <= 1.0e-8F) {
        return std::nullopt;
    }
    const float inverse_length = 1.0F / std::sqrt(length_squared);
    orientation.x *= inverse_length;
    orientation.y *= inverse_length;
    orientation.z *= inverse_length;
    orientation.w *= inverse_length;
    return orientation;
}

} // namespace

class PlanetaryTerrainPhysics::Impl final {
public:
    struct Record {
        world::PlanetaryTerrainTileId tile{};
        simulation::ParticipantId participant{};
        ShapeId shape{};
        std::uint64_t fingerprint = 0U;
        std::uint64_t triangles = 0U;
        std::uint64_t bytes = 0U;
        math::Vec3 body_position{};
        math::Quat body_orientation{};
    };

    struct PreparedPatch {
        world::PlanetaryTerrainTileId tile{};
        TriangleMeshShapeDesc shape{};
        math::Vec3 body_position{};
        math::Quat body_orientation{};
        std::uint64_t fingerprint = 0U;
        std::uint64_t triangles = 0U;
        std::uint64_t bytes = 0U;
    };

    explicit Impl(const PlanetaryTerrainPhysicsSettings requested) : settings{requested} {
        config_valid = settings.maximum_patch_count > 0U &&
            settings.maximum_vertices_per_patch >= 3U &&
            settings.maximum_triangles_per_patch > 0U &&
            settings.maximum_active_triangles > 0U &&
            settings.maximum_active_bytes > 0U &&
            std::isfinite(settings.maximum_vertex_offset_m) &&
            settings.maximum_vertex_offset_m > 0.0 &&
            std::isfinite(settings.maximum_region_local_position_m) &&
            settings.maximum_region_local_position_m > 0.0;
    }

    [[nodiscard]] std::optional<simulation::ParticipantId> allocate_participant(
        const Domain& domain
    ) noexcept {
        for (std::uint32_t attempt = 0U; attempt < 4096U; ++attempt) {
            if (next_participant_id == 0U) {
                next_participant_id = std::numeric_limits<std::uint64_t>::max();
            }
            const simulation::ParticipantId candidate{next_participant_id--};
            if (candidate && !domain.body_state(candidate).has_value()) return candidate;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<ShapeId> allocate_shape(const Domain& domain) noexcept {
        for (std::uint32_t attempt = 0U; attempt < 4096U; ++attempt) {
            if (next_shape_id == 0U) {
                next_shape_id = std::numeric_limits<std::uint64_t>::max();
            }
            const ShapeId candidate{next_shape_id--};
            if (candidate && !domain.has_shape(candidate)) return candidate;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<PreparedPatch> prepare(
        const world::RegionDesc& region,
        const Domain& domain,
        const world::PlanetaryBodyDesc& body,
        const world::PlanetaryBodyPose& pose,
        const world::PlanetaryTerrainMesh& mesh,
        const math::Quat orientation,
        std::string& diagnostics
    ) const {
        if (!world::planetary_terrain_tile_id_valid(mesh.tile) ||
            mesh.tile.body != body.id ||
            mesh.surface_vertex_count < 3U ||
            mesh.surface_vertex_count > mesh.vertices.size() ||
            mesh.surface_vertex_count > settings.maximum_vertices_per_patch ||
            mesh.surface_index_count < 3U ||
            mesh.surface_index_count % 3U != 0U ||
            mesh.surface_index_count > mesh.indices.size()) {
            diagnostics = "Terrain mesh has invalid identity or surface ranges.";
            return std::nullopt;
        }

        const std::uint64_t triangle_count = mesh.surface_index_count / 3U;
        if (triangle_count > settings.maximum_triangles_per_patch) {
            diagnostics = "Terrain mesh exceeds the per-patch triangle budget.";
            return std::nullopt;
        }

        world::BodyFixedPosition anchor{};
        const double inverse_vertex_count = 1.0 /
            static_cast<double>(mesh.surface_vertex_count);
        for (std::uint32_t index = 0U; index < mesh.surface_vertex_count; ++index) {
            const auto& position = mesh.vertices[index].position;
            if (!finite(position)) {
                diagnostics = "Terrain mesh contains a non-finite surface vertex.";
                return std::nullopt;
            }
            anchor.x += position.x * inverse_vertex_count;
            anchor.y += position.y * inverse_vertex_count;
            anchor.z += position.z * inverse_vertex_count;
        }
        if (!finite(anchor)) {
            diagnostics = "Terrain patch anchor is non-finite.";
            return std::nullopt;
        }

        const auto anchor_global = world::body_fixed_to_global(body, pose, anchor);
        const auto anchor_local = anchor_global
            ? world::to_local_position(*anchor_global, region.origin)
            : std::nullopt;
        if (!anchor_global || !anchor_local ||
            std::abs(static_cast<double>(anchor_local->x)) >
                settings.maximum_region_local_position_m ||
            std::abs(static_cast<double>(anchor_local->y)) >
                settings.maximum_region_local_position_m ||
            std::abs(static_cast<double>(anchor_local->z)) >
                settings.maximum_region_local_position_m) {
            diagnostics = "Terrain patch anchor is outside the region-local precision budget.";
            return std::nullopt;
        }

        PreparedPatch prepared;
        prepared.tile = mesh.tile;
        prepared.shape.vertices.reserve(mesh.surface_vertex_count);
        prepared.shape.indices.reserve(mesh.surface_index_count);
        prepared.body_position = math::Vec3{
            anchor_local->x, anchor_local->y, anchor_local->z
        };
        prepared.body_orientation = orientation;
        prepared.fingerprint = geometry_fingerprint(mesh);
        prepared.triangles = triangle_count;

        for (std::uint32_t index = 0U; index < mesh.surface_vertex_count; ++index) {
            const auto& source = mesh.vertices[index].position;
            const world::BodyFixedPosition relative{
                source.x - anchor.x,
                source.y - anchor.y,
                source.z - anchor.z,
            };
            const double offset_length = length(relative);
            if (!std::isfinite(offset_length) ||
                offset_length > settings.maximum_vertex_offset_m) {
                diagnostics = "Terrain patch is too large for a precise local Jolt mesh.";
                return std::nullopt;
            }

            const auto global = world::body_fixed_to_global(body, pose, source);
            const auto local = global
                ? world::to_local_position(*global, region.origin)
                : std::nullopt;
            if (!global || !local ||
                std::abs(static_cast<double>(local->x)) >
                    settings.maximum_region_local_position_m ||
                std::abs(static_cast<double>(local->y)) >
                    settings.maximum_region_local_position_m ||
                std::abs(static_cast<double>(local->z)) >
                    settings.maximum_region_local_position_m) {
                diagnostics = "Terrain surface vertex is outside the region-local precision budget.";
                return std::nullopt;
            }
            if (region.bounds.has_value() &&
                !world::contains(*region.bounds, *local)) {
                diagnostics = "Terrain patch crosses its assigned World region bounds; refine or split the tile.";
                return std::nullopt;
            }

            const math::Vec3 vertex{
                static_cast<float>(relative.x),
                static_cast<float>(relative.y),
                static_cast<float>(relative.z),
            };
            if (!finite(vertex)) {
                diagnostics = "Terrain patch cannot be represented in the Jolt local vertex format.";
                return std::nullopt;
            }
            prepared.shape.vertices.push_back(vertex);
        }

        for (std::uint32_t index = 0U; index < mesh.surface_index_count; ++index) {
            const std::uint32_t vertex_index = mesh.indices[index];
            if (vertex_index >= mesh.surface_vertex_count) {
                diagnostics = "Terrain collision indices reference a visual skirt or an out-of-range vertex.";
                return std::nullopt;
            }
            prepared.shape.indices.push_back(vertex_index);
        }

        const std::uint64_t vertex_bytes =
            static_cast<std::uint64_t>(prepared.shape.vertices.size()) * sizeof(math::Vec3);
        const std::uint64_t index_bytes =
            static_cast<std::uint64_t>(prepared.shape.indices.size()) * sizeof(std::uint32_t);
        if (index_bytes > std::numeric_limits<std::uint64_t>::max() - vertex_bytes) {
            diagnostics = "Terrain collision patch byte count overflowed.";
            return std::nullopt;
        }
        prepared.bytes = vertex_bytes + index_bytes;
        static_cast<void>(domain);
        return prepared;
    }

    [[nodiscard]] std::optional<Record> create_record(
        Domain& domain,
        const PreparedPatch& prepared,
        std::string& diagnostics
    ) {
        const auto shape_id = allocate_shape(domain);
        const auto participant = allocate_participant(domain);
        if (!shape_id || !participant) {
            diagnostics = "Could not allocate an unused identity for the terrain collision patch.";
            return std::nullopt;
        }

        const ShapeDesc shape_desc{prepared.shape};
        if (!domain.register_shape(*shape_id, shape_desc)) {
            diagnostics = "Jolt rejected the planetary terrain triangle-mesh shape.";
            return std::nullopt;
        }

        BodyDesc body;
        body.participant = *participant;
        body.shape = *shape_id;
        body.motion = MotionType::static_body;
        body.position = prepared.body_position;
        body.orientation = prepared.body_orientation;
        if (!domain.create_body(body)) {
            (void)domain.unregister_shape(*shape_id);
            diagnostics = "Jolt could not create the static planetary terrain body.";
            return std::nullopt;
        }

        return Record{
            .tile = prepared.tile,
            .participant = *participant,
            .shape = *shape_id,
            .fingerprint = prepared.fingerprint,
            .triangles = prepared.triangles,
            .bytes = prepared.bytes,
            .body_position = prepared.body_position,
            .body_orientation = prepared.body_orientation,
        };
    }

    [[nodiscard]] bool destroy_record(Domain& domain, const Record& record) noexcept {
        // Recover cleanly if a caller tears down the native body before the
        // adapter. Shape retirement is still required to avoid a leaked Jolt
        // shape keeping the Domain namespace occupied.
        if (domain.body_state(record.participant).has_value() &&
            !domain.destroy_body(record.participant)) {
            return false;
        }
        if (domain.has_shape(record.shape) && !domain.unregister_shape(record.shape)) {
            return false;
        }
        return !domain.body_state(record.participant).has_value() &&
            !domain.has_shape(record.shape);
    }

    [[nodiscard]] PlanetaryTerrainPhysicsResult result_snapshot() const {
        PlanetaryTerrainPhysicsResult result;
        result.active_patches = records.size();
        for (const auto& record : records) {
            result.active_triangles += record.triangles;
            result.active_bytes += record.bytes;
        }
        return result;
    }

    PlanetaryTerrainPhysicsSettings settings{};
    bool config_valid = false;
    Domain* domain = nullptr;
    std::uint64_t next_participant_id = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t next_shape_id = std::numeric_limits<std::uint64_t>::max() - 1U;
    std::vector<Record> records;
};

PlanetaryTerrainPhysics::PlanetaryTerrainPhysics(
    const PlanetaryTerrainPhysicsSettings settings
) : impl_{std::make_unique<Impl>(settings)} {}

PlanetaryTerrainPhysics::~PlanetaryTerrainPhysics() {
    if (impl_ && impl_->domain != nullptr) {
        (void)clear(*impl_->domain);
    }
}

bool PlanetaryTerrainPhysics::valid() const noexcept {
    return impl_ && impl_->config_valid;
}

PlanetaryTerrainPhysicsResult PlanetaryTerrainPhysics::sync(
    const world::RegionDesc& region,
    Domain& domain,
    const world::PlanetaryBodyDesc& body,
    const world::PlanetaryBodyPose& pose,
    const std::span<const std::shared_ptr<const world::PlanetaryTerrainMesh>> meshes
) {
    PlanetaryTerrainPhysicsResult result;
    if (!valid() || !region.id.valid() || !region.simulation_island.valid() ||
        !world::finite(region.origin) || !world::planetary_body_desc_valid(body) ||
        pose.body_id != body.id || pose.center != body.center ||
        !world::planetary_quaternion_valid(pose.body_to_global) ||
        !world::planetary_quaternion_valid(pose.global_to_body)) {
        result.diagnostics = "Invalid planetary terrain physics settings, World region, body or pose.";
        return result;
    }
    if (impl_->domain != nullptr && impl_->domain != &domain) {
        result.diagnostics = "A planetary terrain physics adapter cannot change Domains while patches are resident.";
        return result;
    }
    impl_->domain = &domain;

    if (meshes.size() > impl_->settings.maximum_patch_count) {
        result.diagnostics = "Planetary terrain collision selection exceeds the active patch budget.";
        return result;
    }
    const auto orientation = physics_orientation(pose);
    if (!orientation) {
        result.diagnostics = "Planetary body orientation cannot be represented by Jolt.";
        return result;
    }

    std::vector<Impl::PreparedPatch> prepared;
    prepared.reserve(meshes.size());
    for (const auto& mesh : meshes) {
        if (!mesh) {
            result.diagnostics = "Terrain collision selection contains a null mesh.";
            return result;
        }
        if (std::any_of(prepared.begin(), prepared.end(), [&](const auto& existing) {
                return existing.tile == mesh->tile;
            })) {
            result.diagnostics = "Terrain collision selection contains duplicate tile identities.";
            return result;
        }
        auto patch = impl_->prepare(region, domain, body, pose, *mesh, *orientation,
                                    result.diagnostics);
        if (!patch) return result;
        prepared.push_back(std::move(*patch));
    }

    std::uint64_t requested_triangles = 0U;
    std::uint64_t requested_bytes = 0U;
    for (const auto& patch : prepared) {
        if (patch.triangles > impl_->settings.maximum_active_triangles -
                std::min(requested_triangles, impl_->settings.maximum_active_triangles) ||
            patch.bytes > impl_->settings.maximum_active_bytes -
                std::min(requested_bytes, impl_->settings.maximum_active_bytes)) {
            result.diagnostics = "Planetary terrain collision selection exceeds the aggregate memory or triangle budget.";
            return result;
        }
        requested_triangles += patch.triangles;
        requested_bytes += patch.bytes;
    }

    for (const auto& patch : prepared) {
        auto existing = std::find_if(impl_->records.begin(), impl_->records.end(),
            [&](const Impl::Record& record) { return record.tile == patch.tile; });
        if (existing != impl_->records.end() &&
            existing->fingerprint == patch.fingerprint) {
            const auto state = domain.body_state(existing->participant);
            if (!state) {
                result.diagnostics = "An admitted Jolt terrain body disappeared from its Domain.";
                return result;
            }
            if (!same_pose(existing->body_position, existing->body_orientation,
                          patch.body_position, patch.body_orientation)) {
                if (!domain.set_body_pose(existing->participant, patch.body_position,
                                          patch.body_orientation, false)) {
                    result.diagnostics = "Could not update a planetary terrain body for the current WorldClock pose.";
                    return result;
                }
                existing->body_position = patch.body_position;
                existing->body_orientation = patch.body_orientation;
                ++result.updated_patches;
            }
            continue;
        }

        const auto replacement = impl_->create_record(domain, patch, result.diagnostics);
        if (!replacement) return result;
        if (existing != impl_->records.end()) {
            if (!impl_->destroy_record(domain, *existing)) {
                (void)domain.destroy_body(replacement->participant);
                (void)domain.unregister_shape(replacement->shape);
                result.diagnostics = "Could not retire the replaced planetary terrain body and shape.";
                return result;
            }
            *existing = *replacement;
            ++result.updated_patches;
        } else {
            impl_->records.push_back(*replacement);
            ++result.created_patches;
        }
    }

    for (auto record = impl_->records.begin(); record != impl_->records.end();) {
        const bool still_requested = std::any_of(prepared.begin(), prepared.end(),
            [&](const Impl::PreparedPatch& patch) { return patch.tile == record->tile; });
        if (still_requested) {
            ++record;
            continue;
        }
        if (!impl_->destroy_record(domain, *record)) {
            result.diagnostics = "Could not retire a stale planetary terrain collision body.";
            return result;
        }
        record = impl_->records.erase(record);
        ++result.removed_patches;
    }

    const auto snapshot = impl_->result_snapshot();
    result.active_patches = snapshot.active_patches;
    result.active_triangles = snapshot.active_triangles;
    result.active_bytes = snapshot.active_bytes;
    return result;
}

PlanetaryTerrainPhysicsResult PlanetaryTerrainPhysics::clear(Domain& domain) {
    PlanetaryTerrainPhysicsResult result;
    if (!impl_) return result;
    if (impl_->domain != nullptr && impl_->domain != &domain) {
        result.diagnostics = "Cannot clear planetary terrain patches through a different Domain.";
        return result;
    }
    for (auto record = impl_->records.begin(); record != impl_->records.end();) {
        if (!impl_->destroy_record(domain, *record)) {
            result.diagnostics = "Could not destroy an admitted planetary terrain body and shape.";
            ++record;
            continue;
        }
        record = impl_->records.erase(record);
        ++result.removed_patches;
    }
    if (impl_->records.empty()) impl_->domain = nullptr;
    const auto snapshot = impl_->result_snapshot();
    result.active_patches = snapshot.active_patches;
    result.active_triangles = snapshot.active_triangles;
    result.active_bytes = snapshot.active_bytes;
    return result;
}

std::size_t PlanetaryTerrainPhysics::patch_count() const noexcept {
    return impl_ ? impl_->records.size() : 0U;
}

std::uint64_t PlanetaryTerrainPhysics::resident_triangles() const noexcept {
    if (!impl_) return 0U;
    std::uint64_t value = 0U;
    for (const auto& record : impl_->records) value += record.triangles;
    return value;
}

std::uint64_t PlanetaryTerrainPhysics::resident_bytes() const noexcept {
    if (!impl_) return 0U;
    std::uint64_t value = 0U;
    for (const auto& record : impl_->records) value += record.bytes;
    return value;
}

} // namespace vice::rigid_body
