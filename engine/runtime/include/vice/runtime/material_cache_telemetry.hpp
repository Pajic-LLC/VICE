#pragma once

#include <cstdint>

namespace vice::runtime {

// Resource-table lifetime counters of successful operations, not RHI memory
// or allocation counts. Reinitializing a table preserves cumulative totals;
// constructing a new table starts them at zero. Current values describe only
// the pool retained by this table. Logical bytes exclude driver allocation
// overhead and descriptor/page-table storage.
struct RuntimeMaterialCacheTelemetry {
    std::uint64_t full_table_initializations = 0U;
    std::uint64_t conventional_prefix_refreshes = 0U;
    std::uint64_t virtual_binding_rebuilds = 0U;
    std::uint64_t virtual_committed_tile_uploads = 0U;
    std::uint64_t virtual_lru_evictions = 0U;
    std::uint64_t virtual_resident_tiles = 0U;
    std::uint64_t virtual_resident_logical_bytes = 0U;
    std::uint64_t virtual_pool_budget_bytes = 0U;
    // Last successful pool transaction, including temporarily staged tiles
    // before evictions. Failed transactions are not reported as committed.
    std::uint64_t virtual_last_staging_peak_logical_bytes = 0U;
    friend bool operator==(const RuntimeMaterialCacheTelemetry&, const RuntimeMaterialCacheTelemetry&) = default;
};

} // namespace vice::runtime
