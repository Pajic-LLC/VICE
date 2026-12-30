#include <vice/runtime/planetary_terrain_world.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>
#include <utility>

namespace vice::runtime {
namespace {

[[nodiscard]] bool is_finite_global_position(const world::GlobalPosition value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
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

[[nodiscard]] bool same_body_geometry(
    const world::PlanetaryBodyDesc& left,
    const world::PlanetaryBodyDesc& right
) noexcept {
    return left.id == right.id &&
        left.equatorial_radius_m == right.equatorial_radius_m &&
        left.polar_radius_m == right.polar_radius_m;
}

[[nodiscard]] bool lod_settings_valid(const world::PlanetaryTerrainLodSettings& value) noexcept {
    return value.viewport_height_pixels > 0U &&
        std::isfinite(value.vertical_fov_radians) &&
        value.vertical_fov_radians > 0.01 &&
        value.vertical_fov_radians < 3.14159265358979323846 - 0.01 &&
        std::isfinite(value.target_error_pixels) &&
        value.target_error_pixels > 0.0 &&
        std::isfinite(value.split_hysteresis) &&
        value.split_hysteresis >= 0.0 && value.split_hysteresis < 0.5 &&
        std::isfinite(value.level_zero_geometric_error_m) &&
        value.level_zero_geometric_error_m > 0.0 &&
        value.maximum_level <= 24U &&
        value.maximum_selected_tiles >= 6U &&
        value.maximum_selected_tiles <= 100'000U;
}

void add_parent(
    const world::PlanetaryTerrainTileId& selected,
    std::vector<world::PlanetaryTerrainTileId>& result
) {
    world::PlanetaryTerrainTileId parent = selected;
    while (parent.level > 0U) {
        --parent.level;
        parent.x /= 2U;
        parent.y /= 2U;
        result.push_back(parent);
    }
}

} // namespace

class PlanetaryTerrainWorld::Impl final {
public:
    Impl(
        jobs::Scheduler& scheduler,
        render::Device& device,
        world::PlanetaryBodyDesc requested_body,
        PlanetaryTerrainWorldSettings requested_settings
    )
        : device_{&device},
          body_{std::move(requested_body)},
          settings_{std::move(requested_settings)} {
        if (!world::planetary_body_desc_valid(body_) ||
            !std::isfinite(settings_.simulation_epoch_unix_seconds) ||
            !lod_settings_valid(settings_.lod) ||
            !settings_.build.elevation_m) {
            return;
        }

        const auto body_for_build = body_;
        const auto build_settings = settings_.build;
        streamer_ = std::make_unique<PlanetaryTerrainStreamer>(
            scheduler,
            [body_for_build, build_settings](
                const world::PlanetaryTerrainTileId& tile
            ) {
                return world::build_planetary_terrain_tile(
                    body_for_build, tile, build_settings
                );
            },
            settings_.streaming
        );
        gpu_cache_ = std::make_unique<PlanetaryTerrainGpuCache>(settings_.gpu);
        config_valid_ = streamer_->valid() && gpu_cache_->valid();
    }

    render::Device* device_ = nullptr;
    world::PlanetaryBodyDesc body_{};
    PlanetaryTerrainWorldSettings settings_{};
    std::unique_ptr<PlanetaryTerrainStreamer> streamer_;
    std::unique_ptr<PlanetaryTerrainGpuCache> gpu_cache_;
    std::vector<world::PlanetaryTerrainTileId> previous_split_tiles_;
    std::uint64_t last_frame_index_ = 0U;
    bool has_frame_ = false;
    bool config_valid_ = false;
};

PlanetaryTerrainWorld::PlanetaryTerrainWorld(
    jobs::Scheduler& scheduler,
    render::Device& device,
    world::PlanetaryBodyDesc body,
    PlanetaryTerrainWorldSettings settings
) : impl_{std::make_unique<Impl>(
        scheduler, device, std::move(body), std::move(settings)
    )} {
}

PlanetaryTerrainWorld::~PlanetaryTerrainWorld() = default;

bool PlanetaryTerrainWorld::valid() const noexcept {
    return impl_ && impl_->config_valid_;
}

PlanetaryTerrainWorldFrameResult PlanetaryTerrainWorld::update(
    const PlanetaryTerrainWorldFrameInput& input
) {
    PlanetaryTerrainWorldFrameResult result;
    if (!valid()) {
        result.diagnostics = "Planetary terrain world controller is not configured.";
        return result;
    }
    if (!world::valid(input.clock) || !is_finite_global_position(input.camera_global) ||
        input.viewport_height_pixels == 0U ||
        !std::isfinite(input.vertical_fov_radians) ||
        input.vertical_fov_radians <= 0.0 ||
        input.vertical_fov_radians >= 3.14159265358979323846 ||
        (impl_->has_frame_ && input.frame_index < impl_->last_frame_index_)) {
        result.diagnostics = "Invalid WorldClock, camera, viewport or frame sequence for planetary terrain update.";
        return result;
    }

    const world::PlanetaryBodyDesc current_body =
        input.body_override.value_or(impl_->body_);
    if (!world::planetary_body_desc_valid(current_body) ||
        !same_body_geometry(impl_->body_, current_body)) {
        result.diagnostics = "Per-frame ephemeris changed planetary identity or ellipsoid radii.";
        return result;
    }

    const double simulation_seconds =
        static_cast<double>(input.clock.ticks) /
        static_cast<double>(world::world_ticks_per_second);
    const double unix_seconds =
        impl_->settings_.simulation_epoch_unix_seconds + simulation_seconds;
    if (!std::isfinite(unix_seconds)) {
        result.diagnostics = "Planetary terrain simulation time exceeded the supported range.";
        return result;
    }

    const auto pose = world::evaluate_planetary_body_pose(current_body, unix_seconds);
    if (!pose) {
        result.diagnostics = "Could not evaluate the planetary body pose from the WorldClock.";
        return result;
    }
    result.frame_index = input.frame_index;
    result.body = current_body;
    result.pose = *pose;

    auto lod_settings = impl_->settings_.lod;
    lod_settings.viewport_height_pixels = input.viewport_height_pixels;
    lod_settings.vertical_fov_radians = input.vertical_fov_radians;
    const auto lod = world::select_planetary_terrain_lod(
        current_body,
        *pose,
        input.camera_global,
        lod_settings,
        impl_->previous_split_tiles_
    );
    if (!lod) {
        result.diagnostics = lod.diagnostics;
        return result;
    }

    result.selected_tiles.reserve(lod.tiles.size());
    std::vector<world::PlanetaryTerrainTileId> next_split_tiles;
    for (const auto& selection : lod.tiles) {
        result.selected_tiles.push_back(selection.tile);
        add_parent(selection.tile, next_split_tiles);
    }
    std::sort(next_split_tiles.begin(), next_split_tiles.end(),
        [](const auto& left, const auto& right) {
            return std::tie(left.face, left.level, left.x, left.y) <
                std::tie(right.face, right.level, right.x, right.y);
        });
    next_split_tiles.erase(
        std::unique(next_split_tiles.begin(), next_split_tiles.end()),
        next_split_tiles.end()
    );

    const auto requested = impl_->streamer_->request(
        result.selected_tiles, input.frame_index
    );
    if (!requested) {
        result.diagnostics = requested.diagnostics;
        return result;
    }
    result.scheduled_tiles = requested.scheduled_tiles;
    result.deferred_tiles = requested.deferred_tiles;

    const auto pumped = impl_->streamer_->pump(input.frame_index);
    if (!pumped) {
        result.diagnostics = pumped.diagnostics;
        return result;
    }
    result.published_tiles = pumped.published_tiles;
    result.failed_tiles = pumped.failed_tiles;

    result.cpu_draw_tiles = impl_->streamer_->draw_tiles(result.selected_tiles);
    result.resident_meshes.reserve(result.cpu_draw_tiles.size());
    for (const auto& tile : result.cpu_draw_tiles) {
        auto mesh = impl_->streamer_->resident_mesh(tile);
        if (mesh) result.resident_meshes.push_back(std::move(mesh));
    }

    std::vector<world::PlanetaryCollisionPatchCandidate> collision_candidates;
    collision_candidates.reserve(result.resident_meshes.size());
    for (const auto& mesh : result.resident_meshes) {
        if (!mesh) continue;
        const auto candidate = world::make_planetary_collision_patch_candidate(
            current_body, *pose, *mesh
        );
        if (candidate) collision_candidates.push_back(*candidate);
    }
    const auto collision_focus =
        input.collision_focus_global.value_or(input.camera_global);
    result.collision_plan = world::plan_planetary_collision_patches(
        collision_candidates,
        collision_focus,
        impl_->settings_.collision
    );
    if (!result.collision_plan) {
        result.diagnostics = result.collision_plan.diagnostics;
        return result;
    }
    result.admitted_collision_meshes.reserve(result.collision_plan.admitted_tiles.size());
    for (const auto& admitted_tile : result.collision_plan.admitted_tiles) {
        const auto admitted_mesh = std::find_if(
            result.resident_meshes.begin(), result.resident_meshes.end(),
            [&](const auto& mesh) { return mesh && mesh->tile == admitted_tile; }
        );
        if (admitted_mesh == result.resident_meshes.end()) {
            result.diagnostics = "Collision admission referenced a terrain mesh that is no longer resident.";
            return result;
        }
        result.admitted_collision_meshes.push_back(*admitted_mesh);
    }

    const auto gpu = impl_->gpu_cache_->sync(
        *impl_->device_,
        result.resident_meshes,
        input.frame_index
    );
    if (!gpu.diagnostics.empty()) {
        result.diagnostics = gpu.diagnostics;
        return result;
    }
    result.gpu_resident_tiles = static_cast<std::uint32_t>(gpu.resident_tiles);
    result.gpu_resident_bytes = gpu.resident_bytes;
    result.draw_tiles = impl_->gpu_cache_->resolve_draw_tiles(result.cpu_draw_tiles);
    std::size_t missing_gpu_tiles = 0U;
    for (const auto& cpu_tile : result.cpu_draw_tiles) {
        const bool covered = std::any_of(
            result.draw_tiles.begin(), result.draw_tiles.end(),
            [&](const auto& gpu_tile) {
                return is_ancestor(gpu_tile, cpu_tile);
            }
        );
        if (!covered) ++missing_gpu_tiles;
    }
    result.missing_gpu_tiles = static_cast<std::uint32_t>(missing_gpu_tiles);

    const auto cpu = impl_->streamer_->stats();
    result.cpu_resident_bytes = cpu.resident_bytes;
    result.cpu_resident_tiles = cpu.resident_tiles;

    impl_->body_ = current_body;
    impl_->previous_split_tiles_ = std::move(next_split_tiles);
    impl_->last_frame_index_ = input.frame_index;
    impl_->has_frame_ = true;
    return result;
}

bool PlanetaryTerrainWorld::submit(
    RuntimeSceneRenderer& scene,
    const PlanetaryTerrainWorldFrameResult& frame,
    const PlanetaryTerrainMaterial material,
    std::string* const diagnostics
) {
    if (!valid() || !frame || frame.frame_index != impl_->last_frame_index_ ||
        frame.body.id != impl_->body_.id ||
        !world::planetary_body_desc_valid(frame.body) ||
        frame.pose.body_id != frame.body.id ||
        frame.pose.center != frame.body.center) {
        if (diagnostics != nullptr) {
            *diagnostics = "Cannot submit an invalid or foreign planetary terrain frame.";
        }
        return false;
    }
    return scene.set_planetary_terrain(
        *impl_->gpu_cache_,
        frame.body,
        frame.pose,
        frame.draw_tiles,
        material,
        diagnostics
    );
}

void PlanetaryTerrainWorld::clear_scene(RuntimeSceneRenderer& scene) noexcept {
    scene.clear_planetary_terrain();
}

PlanetaryTerrainGpuCache& PlanetaryTerrainWorld::gpu_cache() noexcept {
    return *impl_->gpu_cache_;
}

const world::PlanetaryBodyDesc& PlanetaryTerrainWorld::body() const noexcept {
    return impl_->body_;
}

const PlanetaryTerrainWorldSettings& PlanetaryTerrainWorld::settings() const noexcept {
    return impl_->settings_;
}

bool PlanetaryTerrainWorld::retry_failed(
    const world::PlanetaryTerrainTileId& tile,
    const std::uint64_t frame_index
) {
    return valid() && tile.body == impl_->body_.id &&
        impl_->streamer_->retry_failed(tile, frame_index);
}

} // namespace vice::runtime
