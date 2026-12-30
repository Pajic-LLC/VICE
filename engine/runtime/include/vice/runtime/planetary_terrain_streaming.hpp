#pragma once

#include <vice/jobs/jobs.hpp>
#include <vice/world/planetary_terrain.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vice::runtime {

enum class PlanetaryTerrainStreamState : std::uint8_t {
    building, waiting_for_budget, resident, failed,
};

struct PlanetaryTerrainStreamBudgets {
    std::uint32_t maximum_pending_tasks = 16U;
    std::uint32_t maximum_publish_per_pump = 8U;
    std::uint32_t maximum_tracked_tiles = 16'384U;
    std::uint64_t maximum_resident_bytes = 512ULL * 1024ULL * 1024ULL;
    std::uint64_t maximum_tile_bytes = 64ULL * 1024ULL * 1024ULL;
    std::uint64_t maximum_completed_pending_bytes = 256ULL * 1024ULL * 1024ULL;
};

struct PlanetaryTerrainStreamRequestResult {
    std::uint32_t scheduled_tiles = 0U;
    std::uint32_t deferred_tiles = 0U;
    std::string diagnostics;
    [[nodiscard]] explicit operator bool() const noexcept { return diagnostics.empty(); }
};

struct PlanetaryTerrainStreamPumpResult {
    std::uint32_t completed_tiles = 0U;
    std::uint32_t published_tiles = 0U;
    std::uint32_t failed_tiles = 0U;
    std::uint32_t evicted_tiles = 0U;
    std::uint64_t resident_bytes = 0U;
    std::uint64_t completed_pending_bytes = 0U;
    std::uint32_t waiting_for_budget = 0U;
    std::string diagnostics;
    [[nodiscard]] explicit operator bool() const noexcept { return diagnostics.empty(); }
};

struct PlanetaryTerrainStreamStats {
    std::uint32_t building_tiles = 0U;
    std::uint32_t waiting_tiles = 0U;
    std::uint32_t resident_tiles = 0U;
    std::uint32_t failed_tiles = 0U;
    std::uint64_t resident_bytes = 0U;
    std::uint64_t completed_pending_bytes = 0U;
    std::uint32_t tracked_tiles = 0U;
};

using PlanetaryTerrainTileBuilder = std::function<
    world::PlanetaryTerrainBuildResult(const world::PlanetaryTerrainTileId&)
>;

// CPU-side asynchronous tile cache. The scheduler must outlive this object.
// The builder runs on worker threads and must be thread-safe. Call request()
// with the current LOD selection, pump() on the owning thread, then draw_tiles()
// to obtain resident leaves or non-overlapping resident parents.
class PlanetaryTerrainStreamer {
public:
    PlanetaryTerrainStreamer(
        jobs::Scheduler& scheduler,
        PlanetaryTerrainTileBuilder builder,
        PlanetaryTerrainStreamBudgets budgets = {}
    );
    ~PlanetaryTerrainStreamer();

    PlanetaryTerrainStreamer(const PlanetaryTerrainStreamer&) = delete;
    PlanetaryTerrainStreamer& operator=(const PlanetaryTerrainStreamer&) = delete;

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] PlanetaryTerrainStreamRequestResult request(
        std::span<const world::PlanetaryTerrainTileId> selected_tiles,
        std::uint64_t frame_index
    );
    [[nodiscard]] PlanetaryTerrainStreamPumpResult pump(std::uint64_t frame_index);
    [[nodiscard]] std::vector<world::PlanetaryTerrainTileId> draw_tiles(
        std::span<const world::PlanetaryTerrainTileId> selected_tiles
    ) const;
    [[nodiscard]] std::shared_ptr<const world::PlanetaryTerrainMesh> resident_mesh(
        const world::PlanetaryTerrainTileId& tile
    ) const;
    [[nodiscard]] PlanetaryTerrainStreamStats stats() const;
    [[nodiscard]] bool retry_failed(
        const world::PlanetaryTerrainTileId& tile,
        std::uint64_t frame_index
    );

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vice::runtime
