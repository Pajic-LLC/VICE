#include <vice/runtime/planetary_terrain_gpu.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <utility>

namespace vice::runtime {
namespace {

[[nodiscard]] bool finite(const world::BodyFixedPosition value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] double length(const world::BodyFixedPosition value) noexcept {
    return std::hypot(std::hypot(value.x, value.y), value.z);
}

[[nodiscard]] std::uint64_t hash_word(
    std::uint64_t hash,
    const std::uint64_t value,
    const unsigned byte_count
) noexcept {
    constexpr std::uint64_t prime = 1099511628211ULL;
    for (unsigned byte = 0U; byte < byte_count; ++byte) {
        hash ^= (value >> (byte * 8U)) & 0xffULL;
        hash *= prime;
    }
    return hash;
}

[[nodiscard]] std::uint64_t mesh_fingerprint(
    const world::PlanetaryTerrainMesh& mesh
) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    hash = hash_word(hash, mesh.vertices.size(), 8U);
    hash = hash_word(hash, mesh.indices.size(), 8U);
    hash = hash_word(hash, mesh.surface_vertex_count, 4U);
    hash = hash_word(hash, mesh.surface_index_count, 4U);
    for (const auto& vertex : mesh.vertices) {
        hash = hash_word(hash, std::bit_cast<std::uint64_t>(vertex.position.x), 8U);
        hash = hash_word(hash, std::bit_cast<std::uint64_t>(vertex.position.y), 8U);
        hash = hash_word(hash, std::bit_cast<std::uint64_t>(vertex.position.z), 8U);
        hash = hash_word(hash, std::bit_cast<std::uint64_t>(vertex.normal.x), 8U);
        hash = hash_word(hash, std::bit_cast<std::uint64_t>(vertex.normal.y), 8U);
        hash = hash_word(hash, std::bit_cast<std::uint64_t>(vertex.normal.z), 8U);
        hash = hash_word(hash, std::bit_cast<std::uint32_t>(vertex.u), 4U);
        hash = hash_word(hash, std::bit_cast<std::uint32_t>(vertex.v), 4U);
        hash = hash_word(hash, vertex.skirt ? 1U : 0U, 1U);
    }
    for (const std::uint32_t index : mesh.indices) {
        hash = hash_word(hash, index, 4U);
    }
    return hash == 0U ? 1U : hash;
}

void set_diagnostic(std::string* diagnostics, const char* message) {
    if (diagnostics != nullptr) *diagnostics = message;
}

[[nodiscard]] bool is_ancestor(
    const world::PlanetaryTerrainTileId& ancestor,
    const world::PlanetaryTerrainTileId& descendant
) noexcept {
    if (ancestor.body != descendant.body || ancestor.face != descendant.face ||
        ancestor.level > descendant.level) {
        return false;
    }
    const auto shift = static_cast<std::uint8_t>(descendant.level - ancestor.level);
    return (descendant.x >> shift) == ancestor.x &&
        (descendant.y >> shift) == ancestor.y;
}

[[nodiscard]] world::PlanetaryTerrainTileId ancestor_at_level(
    const world::PlanetaryTerrainTileId& tile,
    const std::uint8_t level
) noexcept {
    const auto shift = static_cast<std::uint8_t>(tile.level - level);
    return {
        .body = tile.body,
        .face = tile.face,
        .level = level,
        .x = tile.x >> shift,
        .y = tile.y >> shift,
    };
}

[[nodiscard]] std::uint64_t tile_area_at_maximum_level(
    const world::PlanetaryTerrainTileId& tile
) noexcept {
    constexpr std::uint8_t maximum_level = 30U;
    const auto remaining_levels = static_cast<unsigned>(maximum_level - tile.level);
    return std::uint64_t{1U} << (remaining_levels * 2U);
}

[[nodiscard]] bool selection_covers_subtree(
    const world::PlanetaryTerrainTileId& subtree,
    const std::vector<world::PlanetaryTerrainTileId>& selected
) noexcept {
    const std::uint64_t target_area = tile_area_at_maximum_level(subtree);
    std::uint64_t covered_area = 0U;
    for (const auto& tile : selected) {
        if (!is_ancestor(subtree, tile)) continue;
        const std::uint64_t area = tile_area_at_maximum_level(tile);
        if (area > target_area - std::min(covered_area, target_area)) return false;
        covered_area += area;
    }
    return covered_area == target_area;
}

// A GPU cover shows a selected tile when the cover contains the tile itself or
// one of its ancestors, or when resident descendants in the cover tile the
// selected area completely. Used to keep the previously published cover while
// a coarser replacement (LOD merge) is still uploading.
[[nodiscard]] bool cover_shows_tile(
    const world::PlanetaryTerrainTileId& selected,
    const std::vector<world::PlanetaryTerrainTileId>& cover
) noexcept {
    const std::uint64_t target_area = tile_area_at_maximum_level(selected);
    std::uint64_t covered_area = 0U;
    for (const auto& tile : cover) {
        if (is_ancestor(tile, selected)) return true;
        if (!is_ancestor(selected, tile)) continue;
        covered_area += tile_area_at_maximum_level(tile);
    }
    return covered_area >= target_area;
}

[[nodiscard]] bool cover_shows_selection(
    const std::vector<world::PlanetaryTerrainTileId>& selected,
    const std::vector<world::PlanetaryTerrainTileId>& cover
) noexcept {
    if (selected.empty()) return true;
    return std::all_of(selected.begin(), selected.end(), [&](const auto& tile) {
        return cover_shows_tile(tile, cover);
    });
}

} // namespace

std::optional<PlanetaryTerrainGpuUploadData> pack_planetary_terrain_gpu_mesh(
    const world::PlanetaryTerrainMesh& mesh,
    const double maximum_vertex_offset_m,
    std::string* diagnostics
) {
    if (diagnostics != nullptr) diagnostics->clear();
    if (!world::planetary_terrain_tile_id_valid(mesh.tile) ||
        mesh.vertices.empty() || mesh.indices.empty() ||
        mesh.vertices.size() > std::numeric_limits<std::uint32_t>::max() ||
        mesh.indices.size() > std::numeric_limits<std::uint32_t>::max() ||
        mesh.indices.size() % 3U != 0U ||
        mesh.surface_vertex_count < 3U ||
        mesh.surface_vertex_count > mesh.vertices.size() ||
        mesh.surface_index_count < 3U ||
        mesh.surface_index_count % 3U != 0U ||
        mesh.surface_index_count > mesh.indices.size() ||
        !std::isfinite(maximum_vertex_offset_m) || maximum_vertex_offset_m <= 0.0) {
        set_diagnostic(diagnostics, "Invalid planetary terrain mesh or GPU packing budget.");
        return std::nullopt;
    }

    world::BodyFixedPosition anchor{};
    const double inverse_vertex_count = 1.0 /
        static_cast<double>(mesh.surface_vertex_count);
    for (std::size_t index = 0U; index < mesh.vertices.size(); ++index) {
        const auto& vertex = mesh.vertices[index];
        if (!finite(vertex.position) ||
            !std::isfinite(vertex.normal.x) || !std::isfinite(vertex.normal.y) ||
            !std::isfinite(vertex.normal.z) ||
            !std::isfinite(vertex.u) || !std::isfinite(vertex.v)) {
            set_diagnostic(diagnostics, "Terrain GPU mesh contains non-finite vertex attributes.");
            return std::nullopt;
        }
        if (index < mesh.surface_vertex_count) {
            anchor.x += vertex.position.x * inverse_vertex_count;
            anchor.y += vertex.position.y * inverse_vertex_count;
            anchor.z += vertex.position.z * inverse_vertex_count;
        }
    }
    if (!finite(anchor)) {
        set_diagnostic(diagnostics, "Terrain GPU mesh anchor is non-finite.");
        return std::nullopt;
    }

    PlanetaryTerrainGpuUploadData packed;
    packed.tile = mesh.tile;
    packed.body_fixed_anchor = anchor;
    packed.fingerprint = mesh_fingerprint(mesh);
    packed.vertices.reserve(mesh.vertices.size());
    packed.indices = mesh.indices;

    for (const auto& source : mesh.vertices) {
        const world::BodyFixedPosition relative{
            source.position.x - anchor.x,
            source.position.y - anchor.y,
            source.position.z - anchor.z,
        };
        const double offset = length(relative);
        if (!std::isfinite(offset) || offset > maximum_vertex_offset_m) {
            set_diagnostic(diagnostics, "Terrain GPU tile exceeds the local vertex precision budget.");
            return std::nullopt;
        }

        const float px = static_cast<float>(relative.x);
        const float py = static_cast<float>(relative.y);
        const float pz = static_cast<float>(relative.z);
        const float nx = static_cast<float>(source.normal.x);
        const float ny = static_cast<float>(source.normal.y);
        const float nz = static_cast<float>(source.normal.z);
        if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz) ||
            !std::isfinite(nx) || !std::isfinite(ny) || !std::isfinite(nz)) {
            set_diagnostic(diagnostics, "Terrain GPU vertex cannot be represented as float32.");
            return std::nullopt;
        }
        const double normal_length = std::hypot(std::hypot(source.normal.x, source.normal.y),
                                                source.normal.z);
        if (!std::isfinite(normal_length) || normal_length <= 1.0e-12) {
            set_diagnostic(diagnostics, "Terrain GPU mesh contains a zero-length normal.");
            return std::nullopt;
        }
        packed.vertices.push_back(PlanetaryTerrainGpuVertex{
            .position = {px, py, pz},
            .normal = {nx, ny, nz},
            .uv = {source.u, source.v},
        });
    }

    for (std::size_t index = 0U; index < packed.indices.size(); ++index) {
        const std::uint32_t vertex_index = packed.indices[index];
        if (vertex_index >= packed.vertices.size() ||
            (index < mesh.surface_index_count &&
                vertex_index >= mesh.surface_vertex_count)) {
            set_diagnostic(diagnostics, "Terrain GPU mesh index references a missing or skirt vertex.");
            return std::nullopt;
        }
    }

    const std::uint64_t vertex_bytes =
        static_cast<std::uint64_t>(packed.vertices.size()) * sizeof(PlanetaryTerrainGpuVertex);
    const std::uint64_t index_bytes =
        static_cast<std::uint64_t>(packed.indices.size()) * sizeof(std::uint32_t);
    if (index_bytes > std::numeric_limits<std::uint64_t>::max() - vertex_bytes) {
        set_diagnostic(diagnostics, "Terrain GPU buffer byte count overflowed.");
        return std::nullopt;
    }
    packed.gpu_bytes = vertex_bytes + index_bytes;
    return packed;
}

render::VertexBufferLayoutDesc planetary_terrain_vertex_layout() noexcept {
    static constexpr std::array<render::VertexAttributeDesc, 3U> attributes{{
        {"POSITION", 0U, 0U, render::VertexFormat::float32x3,
         static_cast<std::uint32_t>(offsetof(PlanetaryTerrainGpuVertex, position))},
        {"NORMAL", 0U, 1U, render::VertexFormat::float32x3,
         static_cast<std::uint32_t>(offsetof(PlanetaryTerrainGpuVertex, normal))},
        {"TEXCOORD", 0U, 2U, render::VertexFormat::float32x2,
         static_cast<std::uint32_t>(offsetof(PlanetaryTerrainGpuVertex, uv))},
    }};
    return render::VertexBufferLayoutDesc{
        .stride = static_cast<std::uint32_t>(sizeof(PlanetaryTerrainGpuVertex)),
        .step_mode = render::VertexStepMode::per_vertex,
        .step_rate = 1U,
        .attributes = attributes,
    };
}

bool PlanetaryTerrainGpuTile::valid() const noexcept {
    return vertex_buffer_ != nullptr && index_buffer_ != nullptr &&
        index_count_ > 0U && gpu_bytes_ > 0U;
}

bool PlanetaryTerrainGpuTile::upload(
    render::Device& device,
    const PlanetaryTerrainGpuUploadData& data,
    std::string& diagnostics
) {
    diagnostics.clear();
    if (!world::planetary_terrain_tile_id_valid(data.tile) ||
        data.vertices.empty() || data.indices.empty() ||
        data.indices.size() > std::numeric_limits<std::uint32_t>::max() ||
        data.gpu_bytes == 0U ||
        data.gpu_bytes != data.vertices.size() * sizeof(PlanetaryTerrainGpuVertex) +
            data.indices.size() * sizeof(std::uint32_t)) {
        diagnostics = "Invalid packed planetary terrain GPU upload.";
        return false;
    }

    render::BufferDesc vertex_desc{
        .size = static_cast<std::uint64_t>(data.vertices.size()) *
            sizeof(PlanetaryTerrainGpuVertex),
        .usage = render::BufferUsage::vertex,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "Planetary terrain vertices",
    };
    render::BufferDesc index_desc{
        .size = static_cast<std::uint64_t>(data.indices.size()) * sizeof(std::uint32_t),
        .usage = render::BufferUsage::index,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "Planetary terrain indices",
    };
    if (!render::is_valid(vertex_desc) || !render::is_valid(index_desc)) {
        diagnostics = "Planetary terrain GPU buffer descriptors are invalid.";
        return false;
    }

    auto vertices = device.create_buffer(vertex_desc);
    if (vertices == nullptr ||
        !vertices->write(0U, std::as_bytes(std::span<const PlanetaryTerrainGpuVertex>{
            data.vertices
        }))) {
        diagnostics = "Could not allocate or populate the planetary terrain vertex buffer.";
        return false;
    }

    auto indices = device.create_buffer(index_desc);
    if (indices == nullptr ||
        !indices->write(0U, std::as_bytes(std::span<const std::uint32_t>{data.indices}))) {
        diagnostics = "Could not allocate or populate the planetary terrain index buffer.";
        return false;
    }

    tile_ = data.tile;
    anchor_ = data.body_fixed_anchor;
    vertex_buffer_ = std::move(vertices);
    index_buffer_ = std::move(indices);
    index_count_ = static_cast<std::uint32_t>(data.indices.size());
    gpu_bytes_ = data.gpu_bytes;
    fingerprint_ = data.fingerprint;
    return true;
}

bool PlanetaryTerrainGpuTile::draw(
    render::CommandList& commands,
    const std::uint32_t vertex_slot
) const {
    return valid() &&
        commands.set_vertex_buffer_resolved(vertex_slot, *vertex_buffer_) &&
        commands.set_index_buffer_resolved(*index_buffer_, render::IndexFormat::uint32) &&
        commands.draw_indexed(index_count_);
}

class PlanetaryTerrainGpuCache::Impl final {
public:
    struct Entry {
        std::unique_ptr<PlanetaryTerrainGpuTile> tile;
        std::weak_ptr<const world::PlanetaryTerrainMesh> source_mesh;
        std::uint64_t last_used_frame = 0U;
        render::SubmissionId last_submission = render::invalid_submission;
    };

    explicit Impl(const PlanetaryTerrainGpuCacheBudgets requested) : budgets{requested} {
        config_valid = budgets.maximum_cached_tiles > 0U &&
            budgets.maximum_uploads_per_sync > 0U &&
            budgets.maximum_resident_bytes > 0U &&
            budgets.maximum_single_tile_bytes > 0U &&
            budgets.maximum_single_tile_bytes <= budgets.maximum_resident_bytes &&
            std::isfinite(budgets.maximum_vertex_offset_m) &&
            budgets.maximum_vertex_offset_m > 0.0;
    }

    [[nodiscard]] auto find(const world::PlanetaryTerrainTileId& tile) {
        return std::find_if(entries.begin(), entries.end(), [&](const Entry& entry) {
            return entry.tile->tile() == tile;
        });
    }

    [[nodiscard]] auto find(const world::PlanetaryTerrainTileId& tile) const {
        return std::find_if(entries.begin(), entries.end(), [&](const Entry& entry) {
            return entry.tile->tile() == tile;
        });
    }

    [[nodiscard]] static bool submission_complete(
        const Entry& entry,
        const render::SubmissionId completed
    ) noexcept {
        return entry.last_submission == render::invalid_submission ||
            entry.last_submission <= completed;
    }

    [[nodiscard]] bool requested(
        const world::PlanetaryTerrainTileId& tile,
        const std::vector<world::PlanetaryTerrainTileId>& required
    ) const {
        return std::find(required.begin(), required.end(), tile) != required.end();
    }

    [[nodiscard]] bool replacement_complete(
        const world::PlanetaryTerrainTileId& parent,
        const std::vector<world::PlanetaryTerrainTileId>& required
    ) const {
        if (parent.level >= 30U) return false;
        for (std::uint32_t quadrant = 0U; quadrant < 4U; ++quadrant) {
            const world::PlanetaryTerrainTileId child{
                .body = parent.body,
                .face = parent.face,
                .level = static_cast<std::uint8_t>(parent.level + 1U),
                .x = parent.x * 2U + (quadrant & 1U),
                .y = parent.y * 2U + (quadrant >> 1U),
            };
            if (!selection_covers_subtree(child, required)) return false;
        }
        for (const auto& tile : required) {
            if (is_ancestor(parent, tile) && tile.level > parent.level &&
                find(tile) == entries.end()) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] bool pinned_parent(
        const world::PlanetaryTerrainTileId& tile,
        const std::vector<world::PlanetaryTerrainTileId>& required
    ) const {
        const bool has_replacement = std::any_of(
            required.begin(), required.end(),
            [&](const auto& selected) {
                return selected.level > tile.level && is_ancestor(tile, selected);
            }
        );
        return has_replacement && !replacement_complete(tile, required);
    }

    // Previously published finer tiles stay resident only while a selected
    // coarser tile has no resident self or ancestor. Published tiles that no
    // longer cover any part of the current selection remain evictable.
    [[nodiscard]] bool published(
        const world::PlanetaryTerrainTileId& tile,
        const std::vector<world::PlanetaryTerrainTileId>& required
    ) const {
        if (std::find(
                published_draw_tiles.begin(), published_draw_tiles.end(), tile
            ) == published_draw_tiles.end()) {
            return false;
        }
        for (const auto& selected : required) {
            if (tile.level <= selected.level || !is_ancestor(selected, tile) ||
                !world::planetary_terrain_tile_id_valid(selected)) {
                continue;
            }
            bool covered = false;
            for (int level = static_cast<int>(selected.level); level >= 0; --level) {
                const auto found = find(ancestor_at_level(
                    selected, static_cast<std::uint8_t>(level)
                ));
                if (found != entries.end() && found->tile->valid()) {
                    covered = true;
                    break;
                }
            }
            if (!covered) return true;
        }
        return false;
    }

    [[nodiscard]] bool evict_one(
        const std::vector<world::PlanetaryTerrainTileId>& required,
        const render::SubmissionId completed
    ) {
        auto candidate = entries.end();
        for (auto entry = entries.begin(); entry != entries.end(); ++entry) {
            const auto& tile = entry->tile->tile();
            if (requested(tile, required) || pinned_parent(tile, required) ||
                published(tile, required) ||
                !submission_complete(*entry, completed)) {
                continue;
            }
            if (candidate == entries.end() ||
                entry->last_used_frame < candidate->last_used_frame) {
                candidate = entry;
            }
        }
        if (candidate == entries.end()) return false;
        resident_bytes -= candidate->tile->gpu_bytes();
        entries.erase(candidate);
        return true;
    }

    [[nodiscard]] PlanetaryTerrainGpuCacheResult snapshot() const {
        PlanetaryTerrainGpuCacheResult result;
        result.resident_tiles = entries.size();
        result.resident_bytes = resident_bytes;
        return result;
    }

    PlanetaryTerrainGpuCacheBudgets budgets{};
    bool config_valid = false;
    render::Device* device = nullptr;
    std::vector<Entry> entries;
    std::uint64_t resident_bytes = 0U;
    // Last cover returned by resolve_draw_tiles(). These tiles stay resident
    // until a newly resolved cover shows every selected tile, so a merge whose
    // parent has not uploaded yet keeps drawing the finer resident children.
    mutable std::vector<world::PlanetaryTerrainTileId> published_draw_tiles;
};

PlanetaryTerrainGpuCache::PlanetaryTerrainGpuCache(
    const PlanetaryTerrainGpuCacheBudgets budgets
) : impl_{std::make_unique<Impl>(budgets)} {}

PlanetaryTerrainGpuCache::~PlanetaryTerrainGpuCache() {
    clear();
}

bool PlanetaryTerrainGpuCache::valid() const noexcept {
    return impl_ && impl_->config_valid;
}

bool PlanetaryTerrainGpuCache::uses_device(
    const render::Device& device
) const noexcept {
    return impl_ && impl_->device == &device;
}

PlanetaryTerrainGpuCacheResult PlanetaryTerrainGpuCache::sync(
    render::Device& device,
    const std::span<const std::shared_ptr<const world::PlanetaryTerrainMesh>> selected_meshes,
    const std::uint64_t frame_index
) {
    PlanetaryTerrainGpuCacheResult result;
    if (!valid()) {
        result.diagnostics = "Invalid planetary terrain GPU cache budgets.";
        return result;
    }
    if (impl_->device != nullptr && impl_->device != &device && !impl_->entries.empty()) {
        result.diagnostics = "A planetary terrain GPU cache cannot migrate live buffers between Devices.";
        return result;
    }
    impl_->device = &device;
    const render::SubmissionId completed_submission = device.completed_submission();

    std::vector<world::PlanetaryTerrainTileId> required;
    required.reserve(selected_meshes.size());
    for (const auto& mesh : selected_meshes) {
        if (!mesh) {
            result.diagnostics = "GPU cache selection contains a null terrain mesh.";
            return result;
        }
        if (std::find(required.begin(), required.end(), mesh->tile) != required.end()) {
            result.diagnostics = "GPU cache selection contains duplicate terrain tile identities.";
            return result;
        }
        required.push_back(mesh->tile);
    }

    std::uint32_t uploads_this_sync = 0U;
    for (const auto& mesh : selected_meshes) {
        auto existing = impl_->find(mesh->tile);
        if (existing != impl_->entries.end()) {
            const auto& source = existing->source_mesh;
            const bool same_source = !source.owner_before(mesh) && !mesh.owner_before(source);
            if (same_source) {
                existing->last_used_frame = frame_index;
                continue;
            }
            if (!Impl::submission_complete(*existing, completed_submission)) {
                ++result.deferred_tiles;
                continue;
            }
        }

        if (uploads_this_sync >= impl_->budgets.maximum_uploads_per_sync) {
            ++result.deferred_tiles;
            continue;
        }

        std::string pack_diagnostics;
        auto packed = pack_planetary_terrain_gpu_mesh(
            *mesh, impl_->budgets.maximum_vertex_offset_m, &pack_diagnostics
        );
        if (!packed || packed->gpu_bytes > impl_->budgets.maximum_single_tile_bytes) {
            ++result.failed_tiles;
            if (result.diagnostics.empty()) {
                result.diagnostics = packed
                    ? "Terrain GPU tile exceeds the single-tile byte budget."
                    : pack_diagnostics;
            }
            continue;
        }

        std::optional<Impl::Entry> previous;
        if (existing != impl_->entries.end()) {
            impl_->resident_bytes -= existing->tile->gpu_bytes();
            previous.emplace(std::move(*existing));
            impl_->entries.erase(existing);
        }

        const auto restore_previous = [&]() {
            if (!previous.has_value()) return;
            impl_->resident_bytes += previous->tile->gpu_bytes();
            impl_->entries.push_back(std::move(*previous));
            previous.reset();
        };

        const std::uint64_t tile_bytes = packed->gpu_bytes;
        while (impl_->entries.size() >= impl_->budgets.maximum_cached_tiles ||
               tile_bytes > impl_->budgets.maximum_resident_bytes -
                    std::min(impl_->resident_bytes, impl_->budgets.maximum_resident_bytes)) {
            if (!impl_->evict_one(required, completed_submission)) break;
            ++result.evicted_tiles;
        }
        if (impl_->entries.size() >= impl_->budgets.maximum_cached_tiles ||
            tile_bytes > impl_->budgets.maximum_resident_bytes -
                std::min(impl_->resident_bytes, impl_->budgets.maximum_resident_bytes)) {
            restore_previous();
            ++result.deferred_tiles;
            continue;
        }

        auto gpu_tile = std::make_unique<PlanetaryTerrainGpuTile>();
        std::string upload_diagnostics;
        if (!gpu_tile->upload(device, *packed, upload_diagnostics)) {
            restore_previous();
            ++result.failed_tiles;
            if (result.diagnostics.empty()) result.diagnostics = upload_diagnostics;
            continue;
        }

        if (previous.has_value()) {
            ++result.evicted_tiles;
            previous.reset();
        }
        impl_->resident_bytes += tile_bytes;
        impl_->entries.push_back(Impl::Entry{
            .tile = std::move(gpu_tile),
            .source_mesh = mesh,
            .last_used_frame = frame_index,
            .last_submission = render::invalid_submission,
        });
        ++uploads_this_sync;
        ++result.uploaded_tiles;
    }

    const auto snapshot = impl_->snapshot();
    result.resident_tiles = snapshot.resident_tiles;
    result.resident_bytes = snapshot.resident_bytes;
    return result;
}

std::vector<world::PlanetaryTerrainTileId> PlanetaryTerrainGpuCache::resolve_draw_tiles(
    const std::span<const world::PlanetaryTerrainTileId> selected_tiles
) const {
    std::vector<world::PlanetaryTerrainTileId> result;
    if (!valid()) return result;

    std::vector<world::PlanetaryTerrainTileId> candidates;
    candidates.reserve(selected_tiles.size());
    for (const auto& selected : selected_tiles) {
        if (!world::planetary_terrain_tile_id_valid(selected)) continue;
        for (int level = static_cast<int>(selected.level); level >= 0; --level) {
            const auto candidate = ancestor_at_level(
                selected, static_cast<std::uint8_t>(level)
            );
            const auto found = impl_->find(candidate);
            if (found != impl_->entries.end() && found->tile->valid()) {
                candidates.push_back(candidate);
                break;
            }
        }
    }

    std::sort(candidates.begin(), candidates.end(), [](const auto& left, const auto& right) {
        if (left.level != right.level) return left.level < right.level;
        if (left.face != right.face) return left.face < right.face;
        if (left.y != right.y) return left.y < right.y;
        return left.x < right.x;
    });
    candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());

    result.reserve(candidates.size());
    for (const auto& candidate : candidates) {
        const bool covered = std::any_of(
            result.begin(), result.end(),
            [&](const auto& accepted) { return is_ancestor(accepted, candidate); }
        );
        if (!covered) result.push_back(candidate);
    }

    std::vector<world::PlanetaryTerrainTileId> valid_selected;
    valid_selected.reserve(selected_tiles.size());
    for (const auto& selected : selected_tiles) {
        if (world::planetary_terrain_tile_id_valid(selected)) {
            valid_selected.push_back(selected);
        }
    }
    if (cover_shows_selection(valid_selected, result)) {
        impl_->published_draw_tiles = result;
        return result;
    }

    // The ancestor fallback leaves at least one selected tile unshown, for
    // example a merged parent that is still uploading after its children were
    // drawn. Keep the previously published cover when it is still resident and
    // shows the whole selection.
    const auto& previous = impl_->published_draw_tiles;
    const bool previous_resident = !previous.empty() && std::all_of(
        previous.begin(), previous.end(), [&](const auto& tile) {
            const auto found = impl_->find(tile);
            return found != impl_->entries.end() && found->tile->valid();
        }
    );
    if (previous_resident) {
        // Fill only the selected tiles the ancestor fallback cannot show, using
        // the previously published tiles that cover them. Selected tiles are
        // disjoint, so the combined cover stays non-overlapping.
        std::vector<world::PlanetaryTerrainTileId> combined = result;
        for (const auto& selected : valid_selected) {
            if (cover_shows_tile(selected, result) ||
                !cover_shows_tile(selected, previous)) {
                continue;
            }
            for (const auto& tile : previous) {
                if (is_ancestor(tile, selected) || is_ancestor(selected, tile)) {
                    combined.push_back(tile);
                }
            }
        }
        std::sort(combined.begin(), combined.end(), [](const auto& left, const auto& right) {
            if (left.level != right.level) return left.level < right.level;
            if (left.face != right.face) return left.face < right.face;
            if (left.y != right.y) return left.y < right.y;
            return left.x < right.x;
        });
        combined.erase(std::unique(combined.begin(), combined.end()), combined.end());
        if (cover_shows_selection(valid_selected, combined) ||
            combined.size() > result.size()) {
            impl_->published_draw_tiles = combined;
            return combined;
        }
    }
    impl_->published_draw_tiles = result;
    return result;
}

std::vector<const PlanetaryTerrainGpuTile*> PlanetaryTerrainGpuCache::resolve(
    const std::span<const world::PlanetaryTerrainTileId> draw_tiles
) const {
    std::vector<const PlanetaryTerrainGpuTile*> result;
    if (!valid()) return result;
    const auto resolved_tiles = resolve_draw_tiles(draw_tiles);
    result.reserve(resolved_tiles.size());
    for (const auto& tile : resolved_tiles) {
        const auto found = impl_->find(tile);
        if (found != impl_->entries.end()) result.push_back(found->tile.get());
    }
    return result;
}

void PlanetaryTerrainGpuCache::mark_submitted(
    const std::span<const world::PlanetaryTerrainTileId> draw_tiles,
    const render::SubmissionId submission
) noexcept {
    if (!impl_ || impl_->device == nullptr ||
        submission == render::invalid_submission) {
        return;
    }
    for (const auto& tile : draw_tiles) {
        const auto found = impl_->find(tile);
        if (found == impl_->entries.end()) continue;
        if (found->last_submission == render::invalid_submission ||
            submission > found->last_submission) {
            found->last_submission = submission;
        }
    }
}

bool PlanetaryTerrainGpuCache::erase(
    const world::PlanetaryTerrainTileId& tile
) noexcept {
    if (!impl_ || impl_->device == nullptr) return false;
    const auto found = impl_->find(tile);
    if (found == impl_->entries.end() ||
        !Impl::submission_complete(*found, impl_->device->completed_submission())) {
        return false;
    }
    impl_->resident_bytes -= found->tile->gpu_bytes();
    impl_->entries.erase(found);
    return true;
}

void PlanetaryTerrainGpuCache::clear() noexcept {
    if (!impl_) return;
    if (!impl_->entries.empty() && impl_->device != nullptr &&
        !impl_->device->wait_idle()) {
        return;
    }
    impl_->entries.clear();
    impl_->resident_bytes = 0U;
    impl_->published_draw_tiles.clear();
    impl_->device = nullptr;
}

std::size_t PlanetaryTerrainGpuCache::size() const noexcept {
    return impl_ ? impl_->entries.size() : 0U;
}

std::uint64_t PlanetaryTerrainGpuCache::resident_bytes() const noexcept {
    return impl_ ? impl_->resident_bytes : 0U;
}

} // namespace vice::runtime
