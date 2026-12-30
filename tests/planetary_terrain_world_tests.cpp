#include <vice/runtime/planetary_terrain_world.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <span>
#include <thread>
#include <vector>

namespace {

class TestBuffer final : public vice::render::Buffer {
public:
    explicit TestBuffer(const vice::render::BufferDesc& desc)
        : bytes(static_cast<std::size_t>(desc.size)),
          usage_value(desc.usage), memory_value(desc.memory) {}

    std::uint64_t size() const noexcept override { return bytes.size(); }
    vice::render::BufferUsage usage() const noexcept override { return usage_value; }
    vice::render::MemoryLocation memory_location() const noexcept override {
        return memory_value;
    }
    bool write(const std::uint64_t offset, const std::span<const std::byte> data) override {
        if (offset > bytes.size() || data.size() > bytes.size() - offset) return false;
        std::copy(data.begin(), data.end(),
                  bytes.begin() + static_cast<std::ptrdiff_t>(offset));
        return true;
    }
    bool read(const std::uint64_t offset, const std::span<std::byte> data) override {
        if (offset > bytes.size() || data.size() > bytes.size() - offset) return false;
        std::copy(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                  bytes.begin() + static_cast<std::ptrdiff_t>(offset + data.size()),
                  data.begin());
        return true;
    }

    std::vector<std::byte> bytes;
    vice::render::BufferUsage usage_value{};
    vice::render::MemoryLocation memory_value{};
};

class TestDevice final : public vice::render::Device {
public:
    vice::render::Backend backend() const noexcept override {
        return vice::render::Backend::metal;
    }
    vice::render::DeviceCapabilities capabilities() const noexcept override { return {}; }
    std::unique_ptr<vice::render::Buffer> create_buffer(
        const vice::render::BufferDesc& desc
    ) override {
        if (!vice::render::is_valid(desc)) return nullptr;
        ++created_buffers;
        return std::make_unique<TestBuffer>(desc);
    }
    std::unique_ptr<vice::render::Texture> create_texture(
        const vice::render::TextureDesc&
    ) override { return nullptr; }
    std::unique_ptr<vice::render::Sampler> create_sampler(
        const vice::render::SamplerDesc&
    ) override { return nullptr; }
    std::unique_ptr<vice::render::ShaderModule> create_shader_module(
        const vice::render::ShaderModuleDesc&
    ) override { return nullptr; }
    std::unique_ptr<vice::render::ShaderModule> create_shader_module(
        const vice::render::ShaderBinaryDesc&
    ) override { return nullptr; }
    std::unique_ptr<vice::render::GraphicsPipeline> create_graphics_pipeline(
        const vice::render::GraphicsPipelineDesc&
    ) override { return nullptr; }
    std::unique_ptr<vice::render::CommandList> create_command_list() override {
        return nullptr;
    }
    vice::render::SubmissionId submit(
        std::unique_ptr<vice::render::CommandList>
    ) override { return vice::render::invalid_submission; }
    vice::render::SubmissionId completed_submission() const noexcept override {
        return completed_id;
    }
    bool wait_for_submission(vice::render::SubmissionId) override { return true; }
    bool wait_idle() override { return true; }
    std::unique_ptr<vice::render::Swapchain> create_swapchain(
        vice::platform::Window&
    ) override { return nullptr; }

    vice::render::SubmissionId completed_id = 0U;
    std::uint32_t created_buffers = 0U;
};

vice::world::PlanetaryBodyDesc make_body() {
    vice::world::PlanetaryBodyDesc body;
    vice::world::PersistentId::Bytes bytes{};
    bytes[15] = 17U;
    body.id = vice::world::PersistentId{bytes};
    body.center = {1.0e9, 8.0e6, -1.0e9};
    body.equatorial_radius_m = 1'000.0;
    body.polar_radius_m = 995.0;
    body.rotation_epoch_unix_seconds = 946'728'000.0;
    body.rotation_period_seconds = 100.0;
    body.gravitational_parameter_m3_s2 = 1.0e8;
    return body;
}

} // namespace

int main() {
    using namespace vice;

    jobs::Scheduler scheduler{jobs::SchedulerConfig{.worker_count=2U}};
    TestDevice device;
    auto body = make_body();

    runtime::PlanetaryTerrainWorldSettings settings;
    settings.simulation_epoch_unix_seconds = body.rotation_epoch_unix_seconds;
    settings.build.resolution = 9U;
    settings.build.skirt_depth_m = 2.0;
    settings.build.elevation_m = [](double latitude, double longitude) {
        return 2.0 * std::sin(latitude * 0.017453292519943295) *
            std::cos(longitude * 0.017453292519943295);
    };
    settings.lod.maximum_level = 0U;
    settings.lod.maximum_selected_tiles = 6U;
    settings.lod.level_zero_geometric_error_m = 100.0;
    settings.streaming.maximum_pending_tasks = 16U;
    settings.streaming.maximum_publish_per_pump = 8U;
    settings.streaming.maximum_tracked_tiles = 64U;
    settings.streaming.maximum_resident_bytes = 8U * 1024U * 1024U;
    settings.streaming.maximum_tile_bytes = 1U * 1024U * 1024U;
    settings.streaming.maximum_completed_pending_bytes = 2U * 1024U * 1024U;
    settings.gpu.maximum_cached_tiles = 32U;
    settings.gpu.maximum_uploads_per_sync = 8U;
    settings.gpu.maximum_resident_bytes = 8U * 1024U * 1024U;
    settings.gpu.maximum_single_tile_bytes = 1U * 1024U * 1024U;

    runtime::PlanetaryTerrainWorld world{scheduler, device, body, settings};
    assert(world.valid());

    runtime::PlanetaryTerrainWorldFrameInput input;
    input.clock = world::WorldClock{};
    input.camera_global = {
        body.center.x + body.equatorial_radius_m + 20.0,
        body.center.y,
        body.center.z,
    };
    input.viewport_height_pixels = 1080U;
    input.vertical_fov_radians = 1.0471975511965976;
    input.frame_index = 1U;

    runtime::PlanetaryTerrainWorldFrameResult frame;
    bool gpu_resident = false;
    for (unsigned attempt = 0U; attempt < 150U && !gpu_resident; ++attempt) {
        input.frame_index = static_cast<std::uint64_t>(attempt) + 1U;
        frame = world.update(input);
        assert(frame);
        assert(!frame.selected_tiles.empty());
        gpu_resident = !frame.draw_tiles.empty() &&
            frame.missing_gpu_tiles == 0U && frame.gpu_resident_tiles > 0U;
        if (!gpu_resident) std::this_thread::sleep_for(std::chrono::milliseconds{2});
    }

    assert(gpu_resident);
    assert(!frame.resident_meshes.empty());
    assert(frame.cpu_draw_tiles.size() == frame.resident_meshes.size());
    assert(!frame.draw_tiles.empty());
    assert(frame.cpu_resident_tiles > 0U);
    assert(frame.cpu_resident_bytes > 0U);
    assert(frame.gpu_resident_bytes > 0U);
    assert(frame.collision_plan);
    assert(frame.collision_plan.considered_candidates >= 1U);
    assert(!frame.admitted_collision_meshes.empty());
    assert(frame.admitted_collision_meshes.size() ==
        frame.collision_plan.admitted_tiles.size());
    assert(device.created_buffers >= 2U);
    assert(world.gpu_cache().uses_device(device));
    assert(frame.pose.body_id == body.id);
    for (const auto& cpu_tile : frame.cpu_draw_tiles) {
        const bool gpu_covered = std::any_of(
            frame.draw_tiles.begin(), frame.draw_tiles.end(),
            [&](const auto& gpu_tile) {
                if (gpu_tile.body != cpu_tile.body || gpu_tile.face != cpu_tile.face ||
                    gpu_tile.level > cpu_tile.level) return false;
                const auto shift = static_cast<std::uint8_t>(cpu_tile.level - gpu_tile.level);
                return (cpu_tile.x >> shift) == gpu_tile.x &&
                    (cpu_tile.y >> shift) == gpu_tile.y;
            }
        );
        assert(gpu_covered);
    }

    // Body rotation comes from deterministic simulation ticks, not wall time.
    input.clock.ticks = 25U * world::world_ticks_per_second;
    input.frame_index += 1U;
    const auto quarter_turn = world.update(input);
    assert(quarter_turn);
    assert(std::abs(quarter_turn.pose.body_to_global.y) > 0.6);
    assert(std::abs(quarter_turn.pose.body_to_global.w) > 0.6);
    assert(quarter_turn.pose.body_id == body.id);

    // A moving-body ephemeris can update the global centre without rebuilding
    // body-fixed terrain geometry or changing the persistent body identity.
    auto orbiting_body = body;
    orbiting_body.center.x += 250'000.0;
    input.body_override = orbiting_body;
    input.camera_global.x += 250'000.0;
    input.frame_index += 1U;
    const auto orbital_frame = world.update(input);
    assert(orbital_frame);
    assert(orbital_frame.body.center == orbiting_body.center);
    assert(orbital_frame.pose.center == orbiting_body.center);
    assert(orbital_frame.pose.body_id == body.id);

    // A body with different physical radii cannot reuse the existing terrain
    // tile identity and vertex geometry.
    auto incompatible_body = orbiting_body;
    incompatible_body.equatorial_radius_m += 1.0;
    auto incompatible_input = input;
    incompatible_input.body_override = incompatible_body;
    incompatible_input.frame_index += 1U;
    const auto incompatible = world.update(incompatible_input);
    assert(!incompatible);

    // Frame counters cannot move backwards; an invalid frame does not replace
    // the last good LOD/streaming state.
    auto stale_input = input;
    stale_input.frame_index = 1U;
    const auto stale = world.update(stale_input);
    assert(!stale);

    auto invalid_clock = input;
    invalid_clock.clock.rate_milli = 0U;
    invalid_clock.frame_index += 1U;
    const auto invalid = world.update(invalid_clock);
    assert(!invalid);

    // A settings object without an elevation sampler is rejected early.
    runtime::PlanetaryTerrainWorldSettings invalid_settings = settings;
    invalid_settings.build.elevation_m = {};
    runtime::PlanetaryTerrainWorld invalid_world{
        scheduler, device, body, invalid_settings
    };
    assert(!invalid_world.valid());

    runtime::RuntimeSceneRenderer uninitialized_scene;
    std::string diagnostics;
    assert(!world.submit(uninitialized_scene, quarter_turn, {}, &diagnostics));
    assert(!diagnostics.empty());
    diagnostics.clear();
    assert(!world.submit(uninitialized_scene, orbital_frame, {}, &diagnostics));
    assert(!diagnostics.empty());
    world.clear_scene(uninitialized_scene);

    auto foreign_tile = frame.draw_tiles.front();
    foreign_tile.body = world::PersistentId{};
    assert(!world.retry_failed(foreign_tile, input.frame_index));

    std::cout << "WorldClock-driven planetary LOD, async streaming, GPU residency and scene handoff passed\n";
    return 0;
}
