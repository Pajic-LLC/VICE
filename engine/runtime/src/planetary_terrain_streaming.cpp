#include <vice/runtime/planetary_terrain_streaming.hpp>

#include <algorithm>
#include <array>
#include <exception>
#include <limits>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace vice::runtime {
namespace {

struct TileIdHash {
    [[nodiscard]] std::size_t operator()(
        const world::PlanetaryTerrainTileId& tile
    ) const noexcept {
        std::size_t value = world::PersistentIdHash{}(tile.body);
        const auto mix = [&value](const std::uint64_t part) {
            value ^= static_cast<std::size_t>(part) +
                static_cast<std::size_t>(0x9e3779b97f4a7c15ULL) +
                (value << 6U) + (value >> 2U);
        };
        mix(static_cast<std::uint8_t>(tile.face));
        mix(tile.level);
        mix(tile.x);
        mix(tile.y);
        return value;
    }
};

[[nodiscard]] bool is_ancestor(
    const world::PlanetaryTerrainTileId& ancestor,
    const world::PlanetaryTerrainTileId& descendant
) noexcept {
    if (ancestor.body != descendant.body || ancestor.face != descendant.face ||
        ancestor.level > descendant.level) return false;
    const auto shift = static_cast<std::uint8_t>(descendant.level - ancestor.level);
    return (descendant.x >> shift) == ancestor.x &&
        (descendant.y >> shift) == ancestor.y;
}

[[nodiscard]] world::PlanetaryTerrainTileId ancestor_at_level(
    const world::PlanetaryTerrainTileId& tile,
    const std::uint8_t level
) noexcept {
    const auto shift = static_cast<std::uint8_t>(tile.level - level);
    return {.body=tile.body,.face=tile.face,.level=level,
            .x=tile.x >> shift,.y=tile.y >> shift};
}

[[nodiscard]] std::uint64_t mesh_bytes(const world::PlanetaryTerrainMesh& mesh) noexcept {
    if (mesh.cpu_bytes != 0U) return mesh.cpu_bytes;
    return static_cast<std::uint64_t>(mesh.vertices.size()) *
            static_cast<std::uint64_t>(sizeof(world::PlanetaryTerrainVertex)) +
        static_cast<std::uint64_t>(mesh.indices.size()) *
            static_cast<std::uint64_t>(sizeof(std::uint32_t));
}

[[nodiscard]] bool mesh_valid(
    const world::PlanetaryTerrainTileId& requested,
    const world::PlanetaryTerrainMesh& mesh
) noexcept {
    return mesh.tile == requested && !mesh.vertices.empty() &&
        !mesh.indices.empty() && mesh.indices.size() % 3U == 0U &&
        mesh.surface_vertex_count > 0U &&
        mesh.surface_vertex_count <= mesh.vertices.size() &&
        mesh.surface_index_count > 0U &&
        mesh.surface_index_count % 3U == 0U &&
        mesh.surface_index_count <= mesh.indices.size() &&
        std::all_of(mesh.indices.begin(), mesh.indices.end(),
            [&mesh](const std::uint32_t index) { return index < mesh.vertices.size(); });
}

} // namespace

struct PlanetaryTerrainStreamer::Impl {
    struct BuildOutput {
        std::mutex mutex;
        std::optional<world::PlanetaryTerrainBuildResult> result;
    };
    struct Entry {
        PlanetaryTerrainStreamState state = PlanetaryTerrainStreamState::building;
        jobs::TaskHandle task;
        std::shared_ptr<BuildOutput> output;
        std::shared_ptr<world::PlanetaryTerrainMesh> pending_mesh;
        std::shared_ptr<const world::PlanetaryTerrainMesh> resident;
        std::uint64_t last_touched_frame = 0U;
        std::uint64_t resident_bytes = 0U;
        std::uint64_t pending_bytes = 0U;
        std::string diagnostics;
    };

    Impl(
        jobs::Scheduler& scheduler_value,
        PlanetaryTerrainTileBuilder builder_value,
        PlanetaryTerrainStreamBudgets budgets_value
    ) : scheduler{scheduler_value}, builder{std::move(builder_value)}, budgets{budgets_value} {}

    [[nodiscard]] std::uint32_t pending_task_count_locked() const noexcept {
        std::uint32_t count = 0U;
        for (const auto& [tile, entry] : entries) {
            static_cast<void>(tile);
            if (entry.state == PlanetaryTerrainStreamState::building) ++count;
        }
        return count;
    }

    [[nodiscard]] bool needed_locked(
        const world::PlanetaryTerrainTileId& tile
    ) const noexcept {
        return std::any_of(selected_tiles.begin(), selected_tiles.end(),
            [&tile](const auto& leaf) { return is_ancestor(tile, leaf); });
    }

    void prune_stale_completed_locked() {
        for (auto it = entries.begin(); it != entries.end();) {
            const bool completed_state =
                it->second.state == PlanetaryTerrainStreamState::waiting_for_budget ||
                it->second.state == PlanetaryTerrainStreamState::failed;
            if (completed_state && !needed_locked(it->first)) {
                if (it->second.state == PlanetaryTerrainStreamState::waiting_for_budget) {
                    completed_pending_bytes -= it->second.pending_bytes;
                }
                it = entries.erase(it);
            } else {
                ++it;
            }
        }
    }

    [[nodiscard]] std::vector<world::PlanetaryTerrainTileId> resolve_draw_locked(
        const std::span<const world::PlanetaryTerrainTileId> selected
    ) const {
        std::vector<world::PlanetaryTerrainTileId> candidates;
        candidates.reserve(selected.size());
        for (const auto& leaf : selected) {
            for (int level = static_cast<int>(leaf.level); level >= 0; --level) {
                const auto candidate = ancestor_at_level(leaf, static_cast<std::uint8_t>(level));
                const auto found = entries.find(candidate);
                if (found != entries.end() &&
                    found->second.state == PlanetaryTerrainStreamState::resident &&
                    found->second.resident) {
                    candidates.push_back(candidate);
                    break;
                }
            }
        }
        std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
            if (a.level != b.level) return a.level < b.level;
            if (a.face != b.face) return a.face < b.face;
            if (a.y != b.y) return a.y < b.y;
            return a.x < b.x;
        });
        candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());

        std::vector<world::PlanetaryTerrainTileId> result;
        result.reserve(candidates.size());
        for (const auto& candidate : candidates) {
            const bool covered = std::any_of(result.begin(), result.end(),
                [&candidate](const auto& accepted) { return is_ancestor(accepted, candidate); });
            if (!covered) result.push_back(candidate);
        }
        return result;
    }

    void schedule_locked(
        const world::PlanetaryTerrainTileId& tile,
        const std::uint64_t frame,
        PlanetaryTerrainStreamRequestResult& result
    ) {
        auto found = entries.find(tile);
        if (found != entries.end()) {
            found->second.last_touched_frame = frame;
            return; // Failed entries require an explicit retry_failed call.
        }
        if (entries.size() >= budgets.maximum_tracked_tiles) {
            const auto pinned = resolve_draw_locked(selected_tiles);
            auto victim = entries.end();
            for (auto candidate = entries.begin(); candidate != entries.end(); ++candidate) {
                if (candidate->second.state != PlanetaryTerrainStreamState::resident ||
                    !candidate->second.resident ||
                    std::find(pinned.begin(), pinned.end(), candidate->first) != pinned.end()) {
                    continue;
                }
                if (victim == entries.end() ||
                    candidate->second.last_touched_frame < victim->second.last_touched_frame) {
                    victim = candidate;
                }
            }
            if (victim != entries.end()) {
                resident_bytes -= victim->second.resident_bytes;
                entries.erase(victim);
            }
        }
        if (entries.size() >= budgets.maximum_tracked_tiles ||
            pending_task_count_locked() >= budgets.maximum_pending_tasks) {
            ++result.deferred_tiles;
            return;
        }

        auto output = std::make_shared<BuildOutput>();
        Entry new_entry;
        new_entry.state = PlanetaryTerrainStreamState::building;
        new_entry.output = output;
        new_entry.last_touched_frame = frame;
        auto [inserted, was_inserted] = entries.emplace(tile, std::move(new_entry));
        if (!was_inserted) return;

        const auto build = builder;
        jobs::TaskDesc task;
        task.name = "planetary terrain tile";
        task.priority = jobs::Priority::normal;
        task.lane = jobs::Lane::worker;
        task.function = [build, tile, output]() mutable {
            world::PlanetaryTerrainBuildResult build_result;
            try {
                build_result = build(tile);
            } catch (...) {
                build_result.diagnostics = "Planetary terrain builder threw an exception.";
            }
            std::scoped_lock output_lock{output->mutex};
            output->result = std::move(build_result);
        };
        inserted->second.task = scheduler.schedule(std::move(task));
        if (!inserted->second.task.valid()) {
            inserted->second.state = PlanetaryTerrainStreamState::failed;
            inserted->second.diagnostics = "The job scheduler rejected the terrain task.";
            inserted->second.output.reset();
            ++result.deferred_tiles;
        } else {
            ++result.scheduled_tiles;
        }
    }

    jobs::Scheduler& scheduler;
    PlanetaryTerrainTileBuilder builder;
    PlanetaryTerrainStreamBudgets budgets;
    mutable std::mutex mutex;
    std::unordered_map<world::PlanetaryTerrainTileId, Entry, TileIdHash> entries;
    std::vector<world::PlanetaryTerrainTileId> selected_tiles;
    std::uint64_t resident_bytes = 0U;
    std::uint64_t completed_pending_bytes = 0U;
    bool config_valid = false;
};

PlanetaryTerrainStreamer::PlanetaryTerrainStreamer(
    jobs::Scheduler& scheduler,
    PlanetaryTerrainTileBuilder builder,
    const PlanetaryTerrainStreamBudgets budgets
) : impl_{std::make_unique<Impl>(scheduler, std::move(builder), budgets)} {
    impl_->config_valid = static_cast<bool>(impl_->builder) &&
        impl_->budgets.maximum_pending_tasks > 0U &&
        impl_->budgets.maximum_publish_per_pump > 0U &&
        impl_->budgets.maximum_tracked_tiles > 0U &&
        impl_->budgets.maximum_resident_bytes > 0U &&
        impl_->budgets.maximum_tile_bytes > 0U &&
        impl_->budgets.maximum_tile_bytes <= impl_->budgets.maximum_resident_bytes &&
        impl_->budgets.maximum_completed_pending_bytes > 0U;
}

PlanetaryTerrainStreamer::~PlanetaryTerrainStreamer() = default;

bool PlanetaryTerrainStreamer::valid() const noexcept {
    return impl_ && impl_->config_valid;
}

PlanetaryTerrainStreamRequestResult PlanetaryTerrainStreamer::request(
    const std::span<const world::PlanetaryTerrainTileId> selected_tiles,
    const std::uint64_t frame_index
) {
    PlanetaryTerrainStreamRequestResult result;
    if (!valid()) {
        result.diagnostics = "Planetary terrain streamer has invalid builder or budgets.";
        return result;
    }
    for (const auto& tile : selected_tiles) {
        if (!world::planetary_terrain_tile_id_valid(tile)) {
            result.diagnostics = "LOD selection contains an invalid planetary tile ID.";
            return result;
        }
    }

    std::scoped_lock lock{impl_->mutex};
    impl_->selected_tiles.assign(selected_tiles.begin(), selected_tiles.end());
    std::sort(impl_->selected_tiles.begin(), impl_->selected_tiles.end(),
        [](const auto& a, const auto& b) {
            if (a.face != b.face) return a.face < b.face;
            if (a.level != b.level) return a.level < b.level;
            if (a.y != b.y) return a.y < b.y;
            return a.x < b.x;
        });
    impl_->selected_tiles.erase(
        std::unique(impl_->selected_tiles.begin(), impl_->selected_tiles.end()),
        impl_->selected_tiles.end()
    );
    impl_->prune_stale_completed_locked();

    for (const auto& tile : impl_->selected_tiles) {
        for (std::uint8_t level = 0U; level <= tile.level; ++level) {
            impl_->schedule_locked(ancestor_at_level(tile, level), frame_index, result);
            if (level == tile.level) break; // Avoid uint8 wrap at the loop boundary.
        }
    }
    return result;
}

PlanetaryTerrainStreamPumpResult PlanetaryTerrainStreamer::pump(
    const std::uint64_t frame_index
) {
    PlanetaryTerrainStreamPumpResult result;
    if (!valid()) {
        result.diagnostics = "Planetary terrain streamer has invalid builder or budgets.";
        return result;
    }

    std::scoped_lock lock{impl_->mutex};
    for (auto& [tile, entry] : impl_->entries) {
        if (entry.state != PlanetaryTerrainStreamState::building) continue;
        const auto task_status = entry.task.status();
        if (task_status != jobs::Status::failed &&
            task_status != jobs::Status::invalid &&
            task_status != jobs::Status::succeeded) {
            continue;
        }
        ++result.completed_tiles;
        if (!impl_->needed_locked(tile)) {
            // The task is allowed to finish, but obsolete outputs are discarded
            // before they can occupy the completed or resident tile budgets.
            entry.state = PlanetaryTerrainStreamState::failed;
            entry.output.reset();
            entry.diagnostics = "Terrain tile is no longer in the active LOD selection.";
            continue;
        }
        if (task_status == jobs::Status::failed || task_status == jobs::Status::invalid) {
            entry.state = PlanetaryTerrainStreamState::failed;
            entry.diagnostics = "Terrain tile worker task failed.";
            entry.output.reset();
            ++result.failed_tiles;
            continue;
        }

        std::optional<world::PlanetaryTerrainBuildResult> build_result;
        if (entry.output) {
            std::scoped_lock output_lock{entry.output->mutex};
            build_result = std::move(entry.output->result);
        }
        entry.output.reset();

        if (!build_result || !static_cast<bool>(*build_result) ||
            !mesh_valid(tile, build_result->mesh)) {
            entry.state = PlanetaryTerrainStreamState::failed;
            entry.diagnostics = build_result && !build_result->diagnostics.empty()
                ? build_result->diagnostics : "Terrain builder returned an invalid mesh.";
            ++result.failed_tiles;
            continue;
        }

        const std::uint64_t bytes = mesh_bytes(build_result->mesh);
        if (bytes == 0U || bytes > impl_->budgets.maximum_tile_bytes) {
            entry.state = PlanetaryTerrainStreamState::failed;
            entry.diagnostics = "Terrain tile exceeds its individual memory budget.";
            ++result.failed_tiles;
            continue;
        }
        if (bytes > impl_->budgets.maximum_completed_pending_bytes -
                std::min(impl_->completed_pending_bytes,
                         impl_->budgets.maximum_completed_pending_bytes)) {
            entry.state = PlanetaryTerrainStreamState::failed;
            entry.diagnostics = "Completed terrain tiles exceed the pending-memory budget.";
            ++result.failed_tiles;
            continue;
        }
        entry.pending_mesh = std::make_shared<world::PlanetaryTerrainMesh>(
            std::move(build_result->mesh)
        );
        entry.pending_bytes = bytes;
        impl_->completed_pending_bytes += bytes;
        entry.state = PlanetaryTerrainStreamState::waiting_for_budget;
        entry.last_touched_frame = frame_index;
    }
    impl_->prune_stale_completed_locked();

    std::vector<world::PlanetaryTerrainTileId> waiting;
    waiting.reserve(impl_->entries.size());
    for (const auto& [tile, entry] : impl_->entries) {
        if (entry.state == PlanetaryTerrainStreamState::waiting_for_budget) {
            waiting.push_back(tile);
        }
    }
    std::sort(waiting.begin(), waiting.end(), [&impl = *impl_](const auto& left, const auto& right) {
        if (left.level != right.level) return left.level < right.level;
        const auto& a = impl.entries.at(left);
        const auto& b = impl.entries.at(right);
        if (a.last_touched_frame != b.last_touched_frame) {
            return a.last_touched_frame > b.last_touched_frame;
        }
        if (left.face != right.face) return left.face < right.face;
        if (left.y != right.y) return left.y < right.y;
        return left.x < right.x;
    });

    for (const auto& tile : waiting) {
        if (result.published_tiles >= impl_->budgets.maximum_publish_per_pump) break;
        auto found = impl_->entries.find(tile);
        if (found == impl_->entries.end() || !found->second.pending_mesh) continue;
        auto& entry = found->second;
        const std::uint64_t bytes = entry.pending_bytes;

        while (impl_->resident_bytes > impl_->budgets.maximum_resident_bytes - bytes) {
            const auto pinned = impl_->resolve_draw_locked(impl_->selected_tiles);
            auto victim = impl_->entries.end();
            for (auto candidate = impl_->entries.begin(); candidate != impl_->entries.end(); ++candidate) {
                if (candidate->second.state != PlanetaryTerrainStreamState::resident ||
                    !candidate->second.resident ||
                    std::find(pinned.begin(), pinned.end(), candidate->first) != pinned.end()) {
                    continue;
                }
                if (victim == impl_->entries.end() ||
                    candidate->second.last_touched_frame < victim->second.last_touched_frame) {
                    victim = candidate;
                }
            }
            if (victim == impl_->entries.end()) break;
            impl_->resident_bytes -= victim->second.resident_bytes;
            impl_->entries.erase(victim);
            ++result.evicted_tiles;
        }

        if (impl_->resident_bytes > impl_->budgets.maximum_resident_bytes - bytes) {
            continue; // Keep the parent resident until the replacement can fit.
        }
        impl_->resident_bytes += bytes;
        impl_->completed_pending_bytes -= bytes;
        entry.resident_bytes = bytes;
        entry.resident = std::move(entry.pending_mesh);
        entry.pending_bytes = 0U;
        entry.state = PlanetaryTerrainStreamState::resident;
        entry.last_touched_frame = frame_index;
        ++result.published_tiles;
    }

    result.resident_bytes = impl_->resident_bytes;
    result.completed_pending_bytes = impl_->completed_pending_bytes;
    for (const auto& [tile, entry] : impl_->entries) {
        static_cast<void>(tile);
        if (entry.state == PlanetaryTerrainStreamState::waiting_for_budget) {
            ++result.waiting_for_budget;
        }
    }
    return result;
}

std::vector<world::PlanetaryTerrainTileId> PlanetaryTerrainStreamer::draw_tiles(
    const std::span<const world::PlanetaryTerrainTileId> selected_tiles
) const {
    if (!valid()) return {};
    std::scoped_lock lock{impl_->mutex};
    return impl_->resolve_draw_locked(selected_tiles);
}

std::shared_ptr<const world::PlanetaryTerrainMesh> PlanetaryTerrainStreamer::resident_mesh(
    const world::PlanetaryTerrainTileId& tile
) const {
    if (!valid()) return {};
    std::scoped_lock lock{impl_->mutex};
    const auto found = impl_->entries.find(tile);
    return found != impl_->entries.end() &&
        found->second.state == PlanetaryTerrainStreamState::resident
        ? found->second.resident : std::shared_ptr<const world::PlanetaryTerrainMesh>{};
}

PlanetaryTerrainStreamStats PlanetaryTerrainStreamer::stats() const {
    PlanetaryTerrainStreamStats result;
    if (!valid()) return result;
    std::scoped_lock lock{impl_->mutex};
    result.tracked_tiles = static_cast<std::uint32_t>(impl_->entries.size());
    result.resident_bytes = impl_->resident_bytes;
    result.completed_pending_bytes = impl_->completed_pending_bytes;
    for (const auto& [tile, entry] : impl_->entries) {
        static_cast<void>(tile);
        switch (entry.state) {
            case PlanetaryTerrainStreamState::building: ++result.building_tiles; break;
            case PlanetaryTerrainStreamState::waiting_for_budget: ++result.waiting_tiles; break;
            case PlanetaryTerrainStreamState::resident: ++result.resident_tiles; break;
            case PlanetaryTerrainStreamState::failed: ++result.failed_tiles; break;
        }
    }
    return result;
}

bool PlanetaryTerrainStreamer::retry_failed(
    const world::PlanetaryTerrainTileId& tile,
    const std::uint64_t frame_index
) {
    if (!valid() || !world::planetary_terrain_tile_id_valid(tile)) return false;
    {
        std::scoped_lock lock{impl_->mutex};
        bool found_failed = false;
        for (std::uint8_t level = 0U; level <= tile.level; ++level) {
            const auto ancestor = ancestor_at_level(tile, level);
            const auto found = impl_->entries.find(ancestor);
            if (found != impl_->entries.end() &&
                found->second.state == PlanetaryTerrainStreamState::failed) {
                impl_->entries.erase(found);
                found_failed = true;
            }
            if (level == tile.level) break;
        }
        if (!found_failed) return false;
    }
    const std::array<world::PlanetaryTerrainTileId, 1U> selected{tile};
    return static_cast<bool>(request(selected, frame_index));
}

} // namespace vice::runtime
