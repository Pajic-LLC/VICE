#pragma once

#include <vice/render/rhi.hpp>
#include <vice/world/planetary_terrain.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vice::runtime {

struct PlanetaryTerrainGpuVertex {
    float position[3]{};
    float normal[3]{};
    float uv[2]{};
};

static_assert(sizeof(PlanetaryTerrainGpuVertex) == 8U * sizeof(float));

struct PlanetaryTerrainGpuUploadData {
    world::PlanetaryTerrainTileId tile{};
    world::BodyFixedPosition body_fixed_anchor{};
    std::vector<PlanetaryTerrainGpuVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::uint64_t fingerprint = 0U;
    std::uint64_t gpu_bytes = 0U;
};

[[nodiscard]] std::optional<PlanetaryTerrainGpuUploadData> pack_planetary_terrain_gpu_mesh(
    const world::PlanetaryTerrainMesh& mesh,
    double maximum_vertex_offset_m,
    std::string* diagnostics = nullptr
);

// Shader locations: POSITION=0, NORMAL=1, TEXCOORD=2. The returned layout
// has static backing storage and can be passed directly to GraphicsPipelineDesc.
[[nodiscard]] render::VertexBufferLayoutDesc planetary_terrain_vertex_layout() noexcept;

class PlanetaryTerrainGpuTile final {
public:
    PlanetaryTerrainGpuTile() = default;
    ~PlanetaryTerrainGpuTile() = default;

    PlanetaryTerrainGpuTile(const PlanetaryTerrainGpuTile&) = delete;
    PlanetaryTerrainGpuTile& operator=(const PlanetaryTerrainGpuTile&) = delete;
    PlanetaryTerrainGpuTile(PlanetaryTerrainGpuTile&&) noexcept = default;
    PlanetaryTerrainGpuTile& operator=(PlanetaryTerrainGpuTile&&) noexcept = default;

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] const world::PlanetaryTerrainTileId& tile() const noexcept { return tile_; }
    [[nodiscard]] world::BodyFixedPosition body_fixed_anchor() const noexcept { return anchor_; }
    [[nodiscard]] std::uint32_t index_count() const noexcept { return index_count_; }
    [[nodiscard]] std::uint64_t gpu_bytes() const noexcept { return gpu_bytes_; }
    [[nodiscard]] std::uint64_t fingerprint() const noexcept { return fingerprint_; }

    // A graphics pipeline using planetary_terrain_vertex_layout() must already
    // be bound. The caller supplies body/camera transforms through its constants.
    [[nodiscard]] bool draw(render::CommandList& commands, std::uint32_t vertex_slot = 0U) const;

private:
    friend class PlanetaryTerrainGpuCache;
    [[nodiscard]] bool upload(
        render::Device& device,
        const PlanetaryTerrainGpuUploadData& data,
        std::string& diagnostics
    );

    world::PlanetaryTerrainTileId tile_{};
    world::BodyFixedPosition anchor_{};
    std::unique_ptr<render::Buffer> vertex_buffer_;
    std::unique_ptr<render::Buffer> index_buffer_;
    std::uint32_t index_count_ = 0U;
    std::uint64_t gpu_bytes_ = 0U;
    std::uint64_t fingerprint_ = 0U;
};

struct PlanetaryTerrainGpuCacheBudgets {
    std::uint32_t maximum_cached_tiles = 8'192U;
    std::uint32_t maximum_uploads_per_sync = 8U;
    std::uint64_t maximum_resident_bytes = 256ULL * 1024ULL * 1024ULL;
    std::uint64_t maximum_single_tile_bytes = 64ULL * 1024ULL * 1024ULL;
    double maximum_vertex_offset_m = 200'000.0;
};

struct PlanetaryTerrainGpuCacheResult {
    std::size_t uploaded_tiles = 0U;
    std::size_t evicted_tiles = 0U;
    std::size_t deferred_tiles = 0U;
    std::size_t failed_tiles = 0U;
    std::size_t resident_tiles = 0U;
    std::uint64_t resident_bytes = 0U;
    std::string diagnostics;
};

// Bounded GPU residency for planetary terrain. Parent tiles remain pinned
// while GPU uploads complete a replacement child set. Draw resolution chooses
// the nearest resident ancestor for each selected tile. The Device must outlive
// this cache.
// Submitted buffers are not retired until their SubmissionId has completed;
// clear/destruction wait for Device::wait_idle() before releasing resident buffers.
class PlanetaryTerrainGpuCache final {
public:
    explicit PlanetaryTerrainGpuCache(PlanetaryTerrainGpuCacheBudgets budgets = {});
    ~PlanetaryTerrainGpuCache();

    PlanetaryTerrainGpuCache(const PlanetaryTerrainGpuCache&) = delete;
    PlanetaryTerrainGpuCache& operator=(const PlanetaryTerrainGpuCache&) = delete;
    PlanetaryTerrainGpuCache(PlanetaryTerrainGpuCache&&) = delete;
    PlanetaryTerrainGpuCache& operator=(PlanetaryTerrainGpuCache&&) = delete;

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] bool uses_device(const render::Device& device) const noexcept;

    [[nodiscard]] PlanetaryTerrainGpuCacheResult sync(
        render::Device& device,
        std::span<const std::shared_ptr<const world::PlanetaryTerrainMesh>> selected_meshes,
        std::uint64_t frame_index
    );

    [[nodiscard]] std::vector<world::PlanetaryTerrainTileId> resolve_draw_tiles(
        std::span<const world::PlanetaryTerrainTileId> selected_tiles
    ) const;

    [[nodiscard]] std::vector<const PlanetaryTerrainGpuTile*> resolve(
        std::span<const world::PlanetaryTerrainTileId> draw_tiles
    ) const;

    // Call after Device::submit for every frame that encoded these tile buffers.
    // Replacements and eviction remain blocked until the submission completes.
    void mark_submitted(
        std::span<const world::PlanetaryTerrainTileId> draw_tiles,
        render::SubmissionId submission
    ) noexcept;

    [[nodiscard]] bool erase(const world::PlanetaryTerrainTileId& tile) noexcept;
    void clear() noexcept;

    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] std::uint64_t resident_bytes() const noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vice::runtime
