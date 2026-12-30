#include <vice/runtime/planetary_terrain_gpu.hpp>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <span>
#include <vector>

#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>


namespace {
class TestBuffer final : public vice::render::Buffer {
public:
    explicit TestBuffer(const vice::render::BufferDesc& d)
        : bytes(static_cast<std::size_t>(d.size)), u(d.usage), m(d.memory) {}
    std::uint64_t size() const noexcept override { return bytes.size(); }
    vice::render::BufferUsage usage() const noexcept override { return u; }
    vice::render::MemoryLocation memory_location() const noexcept override { return m; }
    bool write(std::uint64_t o, std::span<const std::byte> d) override {
        if (o > bytes.size() || d.size() > bytes.size() - o) return false;
        std::copy(d.begin(), d.end(), bytes.begin() + static_cast<std::ptrdiff_t>(o));
        return true;
    }
    bool read(std::uint64_t o, std::span<std::byte> d) override {
        if (o > bytes.size() || d.size() > bytes.size() - o) return false;
        std::copy(bytes.begin() + static_cast<std::ptrdiff_t>(o),
                  bytes.begin() + static_cast<std::ptrdiff_t>(o + d.size()), d.begin());
        return true;
    }
    std::vector<std::byte> bytes;
    vice::render::BufferUsage u;
    vice::render::MemoryLocation m;
};
class TestCommands final : public vice::render::CommandList {
public:
    bool copy_buffer(vice::render::Buffer&,std::uint64_t,vice::render::Buffer&,std::uint64_t,std::uint64_t) override { return true; }
    bool begin_render_pass(vice::render::Swapchain&,const vice::render::RenderPassDesc&) override { return true; }
    bool begin_render_pass(vice::render::Texture&,const vice::render::RenderPassDesc&) override { return true; }
    bool begin_depth_render_pass(vice::render::Texture&,float,bool) override { return true; }
    bool set_viewport(const vice::render::Viewport&) override { return true; }
    bool set_scissor_rect(const vice::render::ScissorRect&) override { return true; }
    bool set_graphics_pipeline(vice::render::GraphicsPipeline&) override { return true; }
    bool set_vertex_buffer(std::uint32_t,vice::render::Buffer& b,std::uint64_t) override { vb=&b; return true; }
    bool set_index_buffer(vice::render::Buffer& b,vice::render::IndexFormat f,std::uint64_t) override { ib=&b; fmt=f; return true; }
    bool set_graphics_constant_buffer(const vice::render::ShaderBindingKey&,vice::render::Buffer&,std::uint64_t,std::uint64_t) override { return true; }
    bool set_graphics_buffer(const vice::render::ShaderBindingKey&,vice::render::Buffer&,const vice::render::BufferViewDesc&) override { return true; }
    bool set_graphics_storage_buffer(const vice::render::ShaderBindingKey&,vice::render::Buffer&,const vice::render::BufferViewDesc&) override { return true; }
    bool set_graphics_texture(const vice::render::ShaderBindingKey&,vice::render::Texture&) override { return true; }
    bool set_graphics_storage_texture(const vice::render::ShaderBindingKey&,vice::render::Texture&) override { return true; }
    bool set_graphics_sampler(const vice::render::ShaderBindingKey&,vice::render::Sampler&) override { return true; }
    bool draw(std::uint32_t,std::uint32_t,std::uint32_t,std::uint32_t) override { return true; }
    bool draw_indexed(std::uint32_t n,std::uint32_t,std::uint32_t,std::int32_t,std::uint32_t) override { count=n; return true; }
    bool end_render_pass() override { return true; }
    bool present(vice::render::Swapchain&) override { return true; }
    vice::render::Buffer *vb=nullptr,*ib=nullptr;
    vice::render::IndexFormat fmt=vice::render::IndexFormat::uint16;
    std::uint32_t count=0;
};
class TestDevice final : public vice::render::Device {
public:
    vice::render::Backend backend() const noexcept override { return vice::render::Backend::metal; }
    vice::render::DeviceCapabilities capabilities() const noexcept override { return {}; }
    std::unique_ptr<vice::render::Buffer> create_buffer(const vice::render::BufferDesc& d) override {
        if (fail_next) { fail_next=false; return nullptr; }
        if (!vice::render::is_valid(d)) return nullptr;
        ++created;
        return std::make_unique<TestBuffer>(d);
    }
    std::unique_ptr<vice::render::Texture> create_texture(const vice::render::TextureDesc&) override { return nullptr; }
    std::unique_ptr<vice::render::Sampler> create_sampler(const vice::render::SamplerDesc&) override { return nullptr; }
    std::unique_ptr<vice::render::ShaderModule> create_shader_module(const vice::render::ShaderModuleDesc&) override { return nullptr; }
    std::unique_ptr<vice::render::ShaderModule> create_shader_module(const vice::render::ShaderBinaryDesc&) override { return nullptr; }
    std::unique_ptr<vice::render::GraphicsPipeline> create_graphics_pipeline(const vice::render::GraphicsPipelineDesc&) override { return nullptr; }
    std::unique_ptr<vice::render::CommandList> create_command_list() override { return std::make_unique<TestCommands>(); }
    vice::render::SubmissionId submit(std::unique_ptr<vice::render::CommandList>) override { return 1; }
    vice::render::SubmissionId completed_submission() const noexcept override { return completed_id; }
    bool wait_for_submission(vice::render::SubmissionId) override { return true; }
    bool wait_idle() override { return true; }
    std::unique_ptr<vice::render::Swapchain> create_swapchain(vice::platform::Window&) override { return nullptr; }
    bool fail_next=false;
    std::uint32_t created=0;
    vice::render::SubmissionId completed_id=0U;
};
}

int main() {
    using namespace vice;

    world::PlanetaryBodyDesc body;
    world::PersistentId::Bytes body_bytes{};
    body_bytes[15] = 9U;
    body.id = world::PersistentId{body_bytes};
    body.equatorial_radius_m = 1'000.0;
    body.polar_radius_m = 990.0;
    body.gravitational_parameter_m3_s2 = 1.0e7;

    const world::PlanetaryTerrainTileId tile{
        .body = body.id,
        .face = world::PlanetaryCubeFace::positive_x,
        .level = 0U,
        .x = 0U,
        .y = 0U,
    };
    world::PlanetaryTerrainBuildSettings settings;
    settings.resolution = 9U;
    settings.skirt_depth_m = 3.0;
    settings.elevation_m = [](double latitude, double longitude) {
        return 4.0 * std::sin(latitude * 0.017453292519943295) *
            std::cos(longitude * 0.017453292519943295);
    };
    const auto build = world::build_planetary_terrain_tile(body, tile, settings);
    assert(build);
    assert(build.mesh.vertices.size() > build.mesh.surface_vertex_count);
    assert(build.mesh.indices.size() > build.mesh.surface_index_count);

    std::string diagnostics;
    const auto packed = runtime::pack_planetary_terrain_gpu_mesh(
        build.mesh, 20'000.0, &diagnostics
    );
    assert(packed.has_value());
    assert(diagnostics.empty());
    assert(packed->tile == tile);
    world::BodyFixedPosition surface_anchor{};
    for (std::uint32_t index = 0U; index < build.mesh.surface_vertex_count; ++index) {
        surface_anchor.x += build.mesh.vertices[index].position.x;
        surface_anchor.y += build.mesh.vertices[index].position.y;
        surface_anchor.z += build.mesh.vertices[index].position.z;
    }
    const double inverse_surface_count = 1.0 /
        static_cast<double>(build.mesh.surface_vertex_count);
    surface_anchor.x *= inverse_surface_count;
    surface_anchor.y *= inverse_surface_count;
    surface_anchor.z *= inverse_surface_count;
    assert(std::abs(packed->body_fixed_anchor.x - surface_anchor.x) < 1.0e-8);
    assert(std::abs(packed->body_fixed_anchor.y - surface_anchor.y) < 1.0e-8);
    assert(std::abs(packed->body_fixed_anchor.z - surface_anchor.z) < 1.0e-8);
    assert(packed->vertices.size() == build.mesh.vertices.size());
    assert(packed->indices.size() == build.mesh.indices.size());
    assert(packed->gpu_bytes ==
        packed->vertices.size() * sizeof(runtime::PlanetaryTerrainGpuVertex) +
        packed->indices.size() * sizeof(std::uint32_t));
    assert(packed->fingerprint != 0U);

    for (const auto& vertex : packed->vertices) {
        assert(std::isfinite(vertex.position[0]));
        assert(std::isfinite(vertex.position[1]));
        assert(std::isfinite(vertex.position[2]));
        assert(std::isfinite(vertex.normal[0]));
        assert(std::isfinite(vertex.normal[1]));
        assert(std::isfinite(vertex.normal[2]));
        assert(std::isfinite(vertex.uv[0]));
        assert(std::isfinite(vertex.uv[1]));
    }
    for (std::uint32_t index = 0U; index < build.mesh.surface_index_count; ++index) {
        assert(packed->indices[index] < build.mesh.surface_vertex_count);
    }
    for (const std::uint32_t index : packed->indices) {
        assert(index < packed->vertices.size());
    }

    const auto layout = runtime::planetary_terrain_vertex_layout();
    assert(layout.stride == sizeof(runtime::PlanetaryTerrainGpuVertex));
    assert(layout.attributes.size() == 3U);
    assert(layout.attributes[0].shader_location == 0U);
    assert(layout.attributes[1].shader_location == 1U);
    assert(layout.attributes[2].shader_location == 2U);
    const std::array<render::VertexBufferLayoutDesc, 1U> layouts{layout};
    assert(render::is_valid(std::span<const render::VertexBufferLayoutDesc>{layouts}));

    auto invalid_index = build.mesh;
    invalid_index.indices[0] = invalid_index.surface_vertex_count;
    assert(!runtime::pack_planetary_terrain_gpu_mesh(
        invalid_index, 20'000.0, &diagnostics
    ).has_value());
    assert(!diagnostics.empty());

    assert(!runtime::pack_planetary_terrain_gpu_mesh(
        build.mesh, 0.01, &diagnostics
    ).has_value());

    auto non_finite_vertex = build.mesh;
    non_finite_vertex.vertices[0].normal.x = std::numeric_limits<double>::quiet_NaN();
    assert(!runtime::pack_planetary_terrain_gpu_mesh(
        non_finite_vertex, 20'000.0, &diagnostics
    ).has_value());

    auto invalid_surface_range = build.mesh;
    invalid_surface_range.surface_index_count = 2U;
    assert(!runtime::pack_planetary_terrain_gpu_mesh(
        invalid_surface_range, 20'000.0, &diagnostics
    ).has_value());


    // Exercise the RHI upload/draw path, bounded eviction and replacement rollback.
    TestDevice device;
    runtime::PlanetaryTerrainGpuCacheBudgets gpu_budgets;
    gpu_budgets.maximum_cached_tiles = 1U;
    gpu_budgets.maximum_uploads_per_sync = 1U;
    gpu_budgets.maximum_resident_bytes = 1024U * 1024U;
    gpu_budgets.maximum_single_tile_bytes = gpu_budgets.maximum_resident_bytes;
    runtime::PlanetaryTerrainGpuCache cache{gpu_budgets};
    assert(cache.valid());

    auto source = std::make_shared<const world::PlanetaryTerrainMesh>(build.mesh);
    const std::array<std::shared_ptr<const world::PlanetaryTerrainMesh>,1U> first{source};
    auto uploaded = cache.sync(device, first, 1U);
    assert(uploaded.uploaded_tiles == 1U && uploaded.resident_tiles == 1U);
    assert(device.created == 2U);

    const std::array<world::PlanetaryTerrainTileId,1U> draw_ids{tile};
    auto draw_tiles = cache.resolve(draw_ids);
    assert(draw_tiles.size() == 1U);
    const auto* old_tile = draw_tiles.front();
    const auto old_tile_address = reinterpret_cast<std::uintptr_t>(old_tile);
    cache.mark_submitted(draw_ids, 5U);
    assert(!cache.erase(tile));
    TestCommands commands;
    assert(old_tile->draw(commands));
    assert(commands.vb != nullptr && commands.ib != nullptr);
    assert(commands.fmt == render::IndexFormat::uint32);
    assert(commands.count == build.mesh.indices.size());

    const auto reused = cache.sync(device, first, 2U);
    assert(reused.uploaded_tiles == 0U);

    auto changed = std::make_shared<world::PlanetaryTerrainMesh>(build.mesh);
    changed->vertices[0].position.x += 0.25;
    const std::array<std::shared_ptr<const world::PlanetaryTerrainMesh>,1U> changed_set{changed};

    // Source replacement is held until the previous draw has completed.
    const auto deferred_replace = cache.sync(device, changed_set, 3U);
    assert(deferred_replace.deferred_tiles == 1U);
    assert(deferred_replace.failed_tiles == 0U);
    draw_tiles = cache.resolve(draw_ids);
    assert(draw_tiles.size() == 1U && draw_tiles.front() == old_tile);

    device.completed_id = 5U;
    device.fail_next = true;
    const auto failed_replace = cache.sync(device, changed_set, 4U);
    assert(failed_replace.failed_tiles == 1U);
    draw_tiles = cache.resolve(draw_ids);
    assert(draw_tiles.size() == 1U && draw_tiles.front() == old_tile);

    const auto replaced = cache.sync(device, changed_set, 5U);
    assert(replaced.uploaded_tiles == 1U && replaced.evicted_tiles == 1U);
    draw_tiles = cache.resolve(draw_ids);
    assert(draw_tiles.size() == 1U);
    assert(reinterpret_cast<std::uintptr_t>(draw_tiles.front()) != old_tile_address);

    auto second_tile = tile;
    second_tile.face = world::PlanetaryCubeFace::negative_x;
    const auto second_build = world::build_planetary_terrain_tile(body, second_tile, settings);
    assert(second_build);
    auto second_mesh = std::make_shared<const world::PlanetaryTerrainMesh>(second_build.mesh);
    const std::array<std::shared_ptr<const world::PlanetaryTerrainMesh>,1U> second_set{second_mesh};

    // A one-tile cache defers LRU eviction while the current GPU submission is live.
    cache.mark_submitted(draw_ids, 8U);
    device.completed_id = 7U;
    const auto blocked_eviction = cache.sync(device, second_set, 6U);
    assert(blocked_eviction.uploaded_tiles == 0U);
    assert(blocked_eviction.deferred_tiles == 1U);
    assert(cache.resolve(draw_ids).size() == 1U);

    device.completed_id = 8U;
    const auto evicted = cache.sync(device, second_set, 7U);
    assert(evicted.uploaded_tiles == 1U && evicted.evicted_tiles == 1U);
    const std::array<world::PlanetaryTerrainTileId,1U> second_draw_ids{second_tile};
    assert(cache.resolve(second_draw_ids).size() == 1U);
    assert(cache.resolve(draw_ids).empty());

    TestDevice second_device;
    const auto migration = cache.sync(second_device, second_set, 6U);
    assert(!migration.diagnostics.empty());
    assert(cache.size() == 1U);
    cache.clear();
    assert(cache.size() == 0U && cache.resident_bytes() == 0U);

    // Partial child uploads under a full cache must keep the parent drawable.
    runtime::PlanetaryTerrainGpuCacheBudgets handoff_budgets;
    handoff_budgets.maximum_cached_tiles = 8U;
    handoff_budgets.maximum_uploads_per_sync = 1U;
    handoff_budgets.maximum_vertex_offset_m = 20'000.0;
    std::array<world::PlanetaryTerrainTileId, 4U> child_ids{};
    std::array<std::shared_ptr<const world::PlanetaryTerrainMesh>, 4U> child_meshes{};
    std::uint64_t maximum_tile_bytes = 0U;
    std::uint64_t prefill_resident_bytes = 0U;
    for (std::uint32_t quadrant = 0U; quadrant < 4U; ++quadrant) {
        child_ids[quadrant] = world::PlanetaryTerrainTileId{
            .body = body.id,
            .face = world::PlanetaryCubeFace::positive_x,
            .level = 1U,
            .x = quadrant & 1U,
            .y = quadrant >> 1U,
        };
        const auto child_build = world::build_planetary_terrain_tile(
            body, child_ids[quadrant], settings
        );
        assert(child_build);
        child_meshes[quadrant] =
            std::make_shared<const world::PlanetaryTerrainMesh>(child_build.mesh);
        const auto child_packed = runtime::pack_planetary_terrain_gpu_mesh(
            child_build.mesh, handoff_budgets.maximum_vertex_offset_m, &diagnostics
        );
        assert(child_packed.has_value());
        maximum_tile_bytes = std::max(maximum_tile_bytes, child_packed->gpu_bytes);
    }

    std::array<world::PlanetaryTerrainTileId, 4U> pressure_ids{
        tile,
        tile,
        tile,
        tile,
    };
    pressure_ids[0].face = world::PlanetaryCubeFace::negative_x;
    pressure_ids[1].face = world::PlanetaryCubeFace::positive_y;
    pressure_ids[2].face = world::PlanetaryCubeFace::negative_y;
    pressure_ids[3].face = world::PlanetaryCubeFace::positive_z;
    std::array<std::shared_ptr<const world::PlanetaryTerrainMesh>, 4U> pressure_meshes{};
    for (std::size_t index = 0U; index < pressure_ids.size(); ++index) {
        const auto pressure_build = world::build_planetary_terrain_tile(
            body, pressure_ids[index], settings
        );
        assert(pressure_build);
        pressure_meshes[index] =
            std::make_shared<const world::PlanetaryTerrainMesh>(pressure_build.mesh);
        const auto pressure_packed = runtime::pack_planetary_terrain_gpu_mesh(
            pressure_build.mesh, handoff_budgets.maximum_vertex_offset_m, &diagnostics
        );
        assert(pressure_packed.has_value());
        maximum_tile_bytes = std::max(maximum_tile_bytes, pressure_packed->gpu_bytes);
        prefill_resident_bytes += pressure_packed->gpu_bytes;
    }
    const auto parent_packed = runtime::pack_planetary_terrain_gpu_mesh(
        build.mesh, handoff_budgets.maximum_vertex_offset_m, &diagnostics
    );
    assert(parent_packed.has_value());
    maximum_tile_bytes = std::max(maximum_tile_bytes, parent_packed->gpu_bytes);
    prefill_resident_bytes += parent_packed->gpu_bytes;
    handoff_budgets.maximum_resident_bytes = prefill_resident_bytes;
    handoff_budgets.maximum_single_tile_bytes = maximum_tile_bytes;

    runtime::PlanetaryTerrainGpuCache handoff_cache{handoff_budgets};
    assert(handoff_cache.valid());
    for (std::uint32_t index = 0U; index < 5U; ++index) {
        const std::shared_ptr<const world::PlanetaryTerrainMesh> preload =
            index == 0U
                ? source
                : pressure_meshes[index - 1U];
        const std::array<std::shared_ptr<const world::PlanetaryTerrainMesh>, 1U> one{
            preload
        };
        const auto preloaded = handoff_cache.sync(device, one, index + 1U);
        assert(preloaded.uploaded_tiles == 1U);
    }
    assert(handoff_cache.size() == 5U);

    for (std::uint32_t upload = 0U; upload < 4U; ++upload) {
        const auto partial = handoff_cache.sync(
            device, child_meshes, 10U + upload
        );
        assert(partial.uploaded_tiles == 1U);
        assert(partial.evicted_tiles == 1U);
        const auto gpu_draw_set = handoff_cache.resolve_draw_tiles(child_ids);
        if (upload < 3U) {
            assert(gpu_draw_set.size() == 1U);
            assert(gpu_draw_set.front() == tile);
            const std::array<world::PlanetaryTerrainTileId, 1U> parent_selection{tile};
            assert(handoff_cache.resolve(parent_selection).size() == 1U);
        } else {
            assert(gpu_draw_set.size() == 4U);
            for (const auto& child : child_ids) {
                assert(std::find(gpu_draw_set.begin(), gpu_draw_set.end(), child) !=
                    gpu_draw_set.end());
            }
        }
    }

    // LOD merge: once the children are published the parent may be removed.
    // While the merged parent is still uploading, the resident children must
    // keep covering the parent instead of leaving a hole.
    for (const std::uint32_t capacity : {5U, 6U}) {
        TestDevice merge_device;
        runtime::PlanetaryTerrainGpuCacheBudgets merge_budgets = handoff_budgets;
        merge_budgets.maximum_resident_bytes = maximum_tile_bytes * capacity;
        runtime::PlanetaryTerrainGpuCache merge_cache{merge_budgets};
        assert(merge_cache.valid());
        const std::array<std::shared_ptr<const world::PlanetaryTerrainMesh>, 1U> initial{source};
        assert(merge_cache.sync(merge_device, initial, 1U).uploaded_tiles == 1U);
        for (std::uint32_t index = 0U; index < 4U; ++index) {
            static_cast<void>(merge_cache.sync(merge_device, child_meshes, 2U + index));
        }
        assert(merge_cache.resolve_draw_tiles(child_ids).size() == 4U);
        assert(merge_cache.erase(tile));

        // An unrelated tile is listed first and takes the single upload slot,
        // so the merged parent stays deferred for the first merge sync.
        std::vector<std::shared_ptr<const world::PlanetaryTerrainMesh>> parent_set{
            pressure_meshes[0], source
        };
        if (capacity == 5U) {
            assert(merge_cache.sync(merge_device,
                std::array<std::shared_ptr<const world::PlanetaryTerrainMesh>, 5U>{
                    child_meshes[0], child_meshes[1], child_meshes[2], child_meshes[3],
                    pressure_meshes[1]
                }, 9U).uploaded_tiles == 1U);
        }
        const auto first_merge = merge_cache.sync(merge_device, parent_set, 10U);
        assert(first_merge.uploaded_tiles == 1U);
        const std::array<world::PlanetaryTerrainTileId, 1U> parent_ids{tile};
        const auto fallback = merge_cache.resolve_draw_tiles(parent_ids);
        assert(fallback.size() == 4U);
        for (const auto& child : child_ids) {
            assert(std::find(fallback.begin(), fallback.end(), child) != fallback.end());
        }

        if (capacity == 5U) {
            // No room remains for the parent. The published children stay
            // resident, so the coarser selection still shows a complete cover.
            const auto blocked = merge_cache.sync(merge_device, parent_set, 11U);
            assert(blocked.uploaded_tiles == 0U);
            assert(blocked.evicted_tiles == 0U);
            assert(merge_cache.resolve_draw_tiles(parent_ids) == fallback);
            parent_set.erase(parent_set.begin());
        }

        const auto second_merge = merge_cache.sync(merge_device, parent_set, 12U);
        assert(second_merge.uploaded_tiles == 1U);
        const auto merged = merge_cache.resolve_draw_tiles(parent_ids);
        assert(merged.size() == 1U && merged.front() == tile);
        assert(merge_cache.resident_bytes() <= merge_budgets.maximum_resident_bytes);
    }

    std::cout << "planetary terrain GPU packing, atomic parent-to-child residency and fallback coverage passed\n";
    return 0;
}
