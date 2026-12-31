#include <vice/runtime/planetary_terrain_benchmark.hpp>

#include <vice/jobs/jobs.hpp>
#include <vice/math/math.hpp>
#include <vice/runtime/planetary_terrain_world.hpp>
#include <vice/runtime/weather.hpp>

#include <cmath>
#include <cstdlib>
#include <string_view>
#include <utility>

namespace vice::runtime {
namespace {

constexpr double pi = 3.14159265358979323846;
constexpr double earth_equatorial_radius_m = 6'378'137.0;
constexpr double earth_polar_radius_m = 6'356'752.314245;
constexpr double rotation_epoch_unix_seconds = 946'728'000.0;

[[nodiscard]] world::PersistentId benchmark_body_id() noexcept {
    world::PersistentId::Bytes bytes{};
    bytes[0] = 0x61U;
    bytes[1] = 0x60U;
    bytes[6] = 0x40U;
    bytes[8] = 0x80U;
    bytes[15] = 0x01U;
    return world::PersistentId{bytes};
}

[[nodiscard]] RuntimeWeatherPreset selected_weather_preset() noexcept {
    const char* const value = std::getenv("VICE_PLANETARY_TERRAIN_WEATHER");
    if (value != nullptr) {
        const std::string_view preset{value};
        if (preset == "clear") return RuntimeWeatherPreset::clear;
        if (preset == "partly_cloudy") return RuntimeWeatherPreset::partly_cloudy;
        if (preset == "storm") return RuntimeWeatherPreset::storm;
    }
    return RuntimeWeatherPreset::overcast;
}

} // namespace

bool is_planetary_terrain_benchmark_project(const project::Manifest& manifest) noexcept {
    return manifest.game_target == "planetary-terrain-benchmark";
}

class PlanetaryTerrainBenchmarkScene::Impl final {
public:
    std::unique_ptr<jobs::Scheduler> scheduler;
    std::unique_ptr<PlanetaryTerrainWorld> terrain;
    RuntimeSceneRenderer* renderer = nullptr;
    std::uint64_t frame_index = 0U;
};

PlanetaryTerrainBenchmarkScene::PlanetaryTerrainBenchmarkScene() = default;

PlanetaryTerrainBenchmarkScene::~PlanetaryTerrainBenchmarkScene() {
    shutdown();
}

bool PlanetaryTerrainBenchmarkScene::initialize(
    render::Device& device,
    RuntimeSceneRenderer& renderer,
    std::string* const diagnostics
) {
    shutdown();
    impl_ = std::make_unique<Impl>();
    impl_->renderer = &renderer;
    impl_->scheduler = std::make_unique<jobs::Scheduler>(
        jobs::SchedulerConfig{.worker_count = 2U}
    );

    world::PlanetaryBodyDesc body;
    body.id = benchmark_body_id();
    body.center = {0.0, 0.0, 0.0};
    body.equatorial_radius_m = earth_equatorial_radius_m;
    body.polar_radius_m = earth_polar_radius_m;
    body.rotation_epoch_unix_seconds = rotation_epoch_unix_seconds;
    body.rotation_period_seconds = 86'164.0905;
    body.gravitational_parameter_m3_s2 = 3.986004418e14;

    PlanetaryTerrainWorldSettings settings;
    settings.simulation_epoch_unix_seconds = rotation_epoch_unix_seconds;
    settings.build.resolution = 33U;
    settings.build.skirt_depth_m = 180.0;
    settings.build.elevation_m = [](const double latitude, const double longitude) {
        const double lat = latitude * (pi / 180.0);
        const double lon = longitude * (pi / 180.0);
        const double rolling = std::sin(lat * 7.0 + 0.28 * std::sin(lon * 3.0)) *
            std::cos(lon * 2.0);
        const double ridges = std::sin(lat * 19.0 + lon * 5.0) *
            std::cos(lon * 3.0 - lat * 2.0);
        return 2.0 * rolling + 1.0 * ridges;
    };
    settings.lod.target_error_pixels = 2.0;
    settings.lod.split_hysteresis = 0.15;
    settings.lod.level_zero_geometric_error_m = 720'000.0;
    settings.lod.maximum_level = 12U;
    settings.lod.maximum_selected_tiles = 2'048U;
    settings.streaming.maximum_pending_tasks = 32U;
    settings.streaming.maximum_publish_per_pump = 8U;
    settings.streaming.maximum_tracked_tiles = 8'192U;
    settings.streaming.maximum_resident_bytes = 384ULL * 1024ULL * 1024ULL;
    settings.streaming.maximum_tile_bytes = 8ULL * 1024ULL * 1024ULL;
    settings.streaming.maximum_completed_pending_bytes = 96ULL * 1024ULL * 1024ULL;
    settings.gpu.maximum_cached_tiles = 4'096U;
    settings.gpu.maximum_uploads_per_sync = 8U;
    settings.gpu.maximum_resident_bytes = 384ULL * 1024ULL * 1024ULL;
    settings.gpu.maximum_single_tile_bytes = 8ULL * 1024ULL * 1024ULL;

    impl_->terrain = std::make_unique<PlanetaryTerrainWorld>(
        *impl_->scheduler, device, body, std::move(settings)
    );
    if (!impl_->terrain->valid()) {
        if (diagnostics != nullptr) {
            *diagnostics = "Planetary terrain benchmark could not create its deterministic streamer.";
        }
        shutdown();
        return false;
    }

    const auto preset = selected_weather_preset();
    const bool clear = preset == RuntimeWeatherPreset::clear;
    const RuntimeCloudWeatherSettings analytic{
        .coverage = clear ? 0.0F : 0.98F,
        .density = clear ? 0.0F : 0.90F,
        .altitude_m = 1'650.0F,
        .feature_size_m = 2'700.0F,
        .wind_speed_m_s = 16.0F,
        .wind_direction_x = 0.82F,
        .wind_direction_z = 0.57F,
    };
    if (!renderer.set_cloud_weather(analytic, diagnostics) ||
        !renderer.set_weather_state(runtime_weather_preset(preset), diagnostics)) {
        shutdown();
        return false;
    }
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool PlanetaryTerrainBenchmarkScene::update(
    const world::World& world,
    const std::uint32_t viewport_height_pixels,
    std::string* const diagnostics
) {
    if (!active() || viewport_height_pixels == 0U) {
        if (diagnostics != nullptr) *diagnostics = "Planetary terrain benchmark scene is not active.";
        return false;
    }

    const auto camera = world.primary_camera();
    if (!camera.has_value()) {
        if (diagnostics != nullptr) *diagnostics = "Planetary terrain benchmark World has no primary camera.";
        return false;
    }
    const auto pose = world.spatial_state(*camera);
    const auto lens = world.camera(*camera);
    if (!pose.has_value() || !lens.has_value()) {
        if (diagnostics != nullptr) *diagnostics = "Planetary terrain benchmark camera has no pose or lens.";
        return false;
    }

    PlanetaryTerrainWorldFrameInput input;
    input.clock = world.world_clock();
    input.camera_global = pose->global_position;
    input.viewport_height_pixels = viewport_height_pixels;
    input.vertical_fov_radians = lens->vertical_fov_radians;
    input.frame_index = ++impl_->frame_index;
    const auto frame = impl_->terrain->update(input);
    if (!frame) {
        if (diagnostics != nullptr) *diagnostics = frame.diagnostics;
        return false;
    }

    const math::Vec3 sun_world = math::normalize(math::Vec3{0.32F, 0.88F, 0.34F});
    math::Vec3 sun_camera = sun_world;
    if (const auto transform = world.authored_transform(*camera); transform.has_value()) {
        const math::Mat4 camera_to_world = math::rotation(math::Quat{
            transform->rotation.x,
            transform->rotation.y,
            transform->rotation.z,
            transform->rotation.w,
        });
        // Transform world sun vector by transpose(camera_to_world) into camera space.
        sun_camera = math::normalize(math::Vec3{
            camera_to_world(0, 0) * sun_world.x + camera_to_world(1, 0) * sun_world.y + camera_to_world(2, 0) * sun_world.z,
            camera_to_world(0, 1) * sun_world.x + camera_to_world(1, 1) * sun_world.y + camera_to_world(2, 1) * sun_world.z,
            camera_to_world(0, 2) * sun_world.x + camera_to_world(1, 2) * sun_world.y + camera_to_world(2, 2) * sun_world.z,
        });
    }

    PlanetaryTerrainMaterial material;
    material.base_color = {0.31F, 0.34F, 0.29F};
    material.roughness = 0.88F;
    material.sun_direction_camera = sun_camera;
    material.sun_intensity = 3.5F;
    material.sun_color = {1.0F, 0.96F, 0.88F};
    material.ambient_intensity = 0.14F;
    if (!impl_->terrain->submit(*impl_->renderer, frame, material, diagnostics)) {
        return false;
    }
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

void PlanetaryTerrainBenchmarkScene::shutdown() noexcept {
    if (!impl_) return;
    if (impl_->terrain && impl_->renderer != nullptr) {
        impl_->terrain->clear_scene(*impl_->renderer);
    }
    impl_->terrain.reset();
    if (impl_->scheduler) impl_->scheduler->shutdown();
    impl_.reset();
}

bool PlanetaryTerrainBenchmarkScene::active() const noexcept {
    return impl_ && impl_->renderer != nullptr && impl_->terrain && impl_->terrain->valid();
}

} // namespace vice::runtime
