#pragma once

#include <vice/jobs/jobs.hpp>
#include <vice/render/rhi.hpp>
#include <vice/runtime/planetary_terrain_gpu.hpp>
#include <vice/runtime/planetary_terrain_streaming.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/world/clock.hpp>
#include <vice/world/planetary_collision.hpp>
#include <vice/world/planetary_terrain.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vice::runtime {

struct PlanetaryTerrainWorldSettings {
    world::PlanetaryTerrainBuildSettings build{};
    world::PlanetaryTerrainLodSettings lod{};
    PlanetaryTerrainStreamBudgets streaming{};
    PlanetaryTerrainGpuCacheBudgets gpu{};
    world::PlanetaryCollisionAdmissionSettings collision{};
    // WorldClock ticks are elapsed simulation time from this Unix epoch.
    double simulation_epoch_unix_seconds = 1'735'732'800.0;
};

struct PlanetaryTerrainWorldFrameInput {
    world::WorldClock clock{};
    // Optional per-frame ephemeris result. Persistent ID and ellipsoid radii
    // must remain unchanged; centre, inertial orientation and spin epoch data
    // may be updated as the body moves through the solar system.
    std::optional<world::PlanetaryBodyDesc> body_override;
    world::GlobalPosition camera_global{};
    std::optional<world::GlobalPosition> collision_focus_global;
    std::uint32_t viewport_height_pixels = 1080U;
    double vertical_fov_radians = 1.0471975511965976;
    std::uint64_t frame_index = 0U;
};

struct PlanetaryTerrainWorldFrameResult {
    std::uint64_t frame_index = 0U;
    world::PlanetaryBodyDesc body{};
    world::PlanetaryBodyPose pose{};
    std::vector<world::PlanetaryTerrainTileId> selected_tiles;
    // CPU coverage chosen by the streamer, used for collision admission and GPU uploads.
    std::vector<world::PlanetaryTerrainTileId> cpu_draw_tiles;
    // Exact GPU-resident cover chosen from the CPU draw set, including parent fallbacks.
    std::vector<world::PlanetaryTerrainTileId> draw_tiles;
    std::vector<std::shared_ptr<const world::PlanetaryTerrainMesh>> resident_meshes;
    world::PlanetaryCollisionAdmissionPlan collision_plan{};
    // Pass these resident CPU meshes directly to PlanetaryTerrainPhysics::sync.
    std::vector<std::shared_ptr<const world::PlanetaryTerrainMesh>> admitted_collision_meshes;
    std::uint32_t scheduled_tiles = 0U;
    std::uint32_t deferred_tiles = 0U;
    std::uint32_t published_tiles = 0U;
    std::uint32_t failed_tiles = 0U;
    std::uint32_t missing_gpu_tiles = 0U;
    std::uint64_t cpu_resident_bytes = 0U;
    std::uint64_t gpu_resident_bytes = 0U;
    std::uint32_t cpu_resident_tiles = 0U;
    std::uint32_t gpu_resident_tiles = 0U;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

// Coordinates the normal near-body planetary visual pipeline:
// WorldClock -> body pose -> screen-space LOD -> asynchronous CPU tile streaming
// -> bounded GPU residency -> RuntimeSceneRenderer HDR submission.
//
// The Scheduler and Device must outlive this controller. Body identity and
// ellipsoid radii are fixed at construction; per-frame body centre/orientation
// and spin epoch data may be supplied through body_override from an ephemeris.
// Terrain elevation callbacks run on scheduler worker threads and must be
// deterministic and thread-safe.
class PlanetaryTerrainWorld final {
public:
    PlanetaryTerrainWorld(
        jobs::Scheduler& scheduler,
        render::Device& device,
        world::PlanetaryBodyDesc body,
        PlanetaryTerrainWorldSettings settings
    );
    ~PlanetaryTerrainWorld();

    PlanetaryTerrainWorld(const PlanetaryTerrainWorld&) = delete;
    PlanetaryTerrainWorld& operator=(const PlanetaryTerrainWorld&) = delete;
    PlanetaryTerrainWorld(PlanetaryTerrainWorld&&) = delete;
    PlanetaryTerrainWorld& operator=(PlanetaryTerrainWorld&&) = delete;

    [[nodiscard]] bool valid() const noexcept;

    // Call once per simulation/render frame before RuntimeSceneRenderer::render.
    // The WorldClock is the source of body spin; wall-clock time is never read.
    [[nodiscard]] PlanetaryTerrainWorldFrameResult update(
        const PlanetaryTerrainWorldFrameInput& input
    );

    [[nodiscard]] bool submit(
        RuntimeSceneRenderer& scene,
        const PlanetaryTerrainWorldFrameResult& frame,
        PlanetaryTerrainMaterial material = {},
        std::string* diagnostics = nullptr
    );

    void clear_scene(RuntimeSceneRenderer& scene) noexcept;

    [[nodiscard]] PlanetaryTerrainGpuCache& gpu_cache() noexcept;
    [[nodiscard]] const world::PlanetaryBodyDesc& body() const noexcept;
    [[nodiscard]] const PlanetaryTerrainWorldSettings& settings() const noexcept;

    [[nodiscard]] bool retry_failed(
        const world::PlanetaryTerrainTileId& tile,
        std::uint64_t frame_index
    );

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vice::runtime
