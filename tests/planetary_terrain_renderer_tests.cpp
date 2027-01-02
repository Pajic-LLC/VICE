#include <vice/runtime/planetary_terrain_renderer.hpp>
#include <vice/runtime/water_surface_renderer.hpp>
#include <vice/runtime/foliage_renderer.hpp>
#include <vice/render/constant_ring.hpp>
#include <vice/render/compute.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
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

class TestTexture final : public vice::render::Texture {
public:
    explicit TestTexture(const vice::render::TextureDesc& desc) : desc_{desc} {}
    vice::render::TextureDimension dimension() const noexcept override { return desc_.dimension; }
    vice::render::TextureFormat format() const noexcept override { return desc_.format; }
    vice::render::TextureUsage usage() const noexcept override { return desc_.usage; }
    std::uint32_t width() const noexcept override { return desc_.width; }
    std::uint32_t height() const noexcept override { return desc_.height; }
    std::uint32_t depth() const noexcept override { return desc_.depth; }
    std::uint32_t mip_levels() const noexcept override { return desc_.mip_levels; }
    bool write_2d(
        const std::span<const std::byte>,
        const std::uint64_t,
        const std::uint32_t
    ) override {
        return desc_.format != vice::render::TextureFormat::depth32_float;
    }
private:
    vice::render::TextureDesc desc_{};
};

class TestShaderModule final : public vice::render::ShaderModule {
public:
    explicit TestShaderModule(const vice::render::ShaderStage value) : value_{value} {}
    vice::render::ShaderStage stage() const noexcept override { return value_; }
private:
    vice::render::ShaderStage value_;
};

class TestGraphicsPipeline final : public vice::render::GraphicsPipeline {
public:
    vice::render::PrimitiveTopology topology() const noexcept override {
        return vice::render::PrimitiveTopology::triangle_list;
    }
};

class TestComputePipeline final : public vice::render::ComputePipeline {};

class TestCommandList final : public vice::render::CommandList {
public:
    bool copy_buffer(vice::render::Buffer&, std::uint64_t,
                     vice::render::Buffer&, std::uint64_t, std::uint64_t) override {
        return true;
    }
    bool begin_render_pass(vice::render::Swapchain&,
                           const vice::render::RenderPassDesc&) override { return true; }
    bool begin_render_pass(vice::render::Texture&,
                           const vice::render::RenderPassDesc&) override { return true; }
    bool begin_depth_render_pass(vice::render::Texture&, float, bool) override { return true; }
    bool set_viewport(const vice::render::Viewport&) override { return true; }
    bool set_scissor_rect(const vice::render::ScissorRect&) override { return true; }
    bool set_graphics_pipeline(vice::render::GraphicsPipeline&) override {
        ++pipeline_binds;
        return true;
    }
    bool set_vertex_buffer(std::uint32_t, vice::render::Buffer& buffer,
                           std::uint64_t) override {
        vertex_buffer = &buffer;
        ++vertex_binds;
        return true;
    }
    bool set_index_buffer(vice::render::Buffer& buffer, vice::render::IndexFormat format,
                          std::uint64_t) override {
        index_buffer = &buffer;
        index_format = format;
        ++index_binds;
        return true;
    }
    bool set_graphics_constant_buffer(const vice::render::ShaderBindingKey&,
                                      vice::render::Buffer& buffer,
                                      const std::uint64_t offset,
                                      const std::uint64_t size) override {
        constant_buffer = &buffer;
        constant_offset = offset;
        constant_size = size;
        constant_buffers.push_back(&buffer);
        constant_sizes.push_back(size);
        ++constant_binds;
        return true;
    }
    bool set_graphics_buffer(const vice::render::ShaderBindingKey&,
                             vice::render::Buffer&,
                             const vice::render::BufferViewDesc&) override { return true; }
    bool set_graphics_storage_buffer(const vice::render::ShaderBindingKey&,
                                     vice::render::Buffer&,
                                     const vice::render::BufferViewDesc&) override { return true; }
    bool set_graphics_texture(const vice::render::ShaderBindingKey&,
                              vice::render::Texture&) override {
        ++texture_binds;
        return true;
    }
    bool set_graphics_storage_texture(const vice::render::ShaderBindingKey&,
                                      vice::render::Texture&) override { return true; }
    bool set_graphics_sampler(const vice::render::ShaderBindingKey&,
                              vice::render::Sampler&) override { return true; }
    bool set_compute_pipeline(vice::render::ComputePipeline&) override {
        ++compute_pipeline_binds;
        return true;
    }
    bool set_compute_constant_buffer(const vice::render::ShaderBindingKey&,
                                     vice::render::Buffer&,
                                     std::uint64_t,
                                     std::uint64_t) override {
        ++compute_constant_binds;
        return true;
    }
    bool set_compute_storage_buffer(const vice::render::ShaderBindingKey&,
                                    vice::render::Buffer&,
                                    const vice::render::BufferViewDesc&) override {
        ++compute_storage_binds;
        return true;
    }
    bool dispatch(const vice::render::ComputeDispatchDesc&) override {
        ++compute_dispatches;
        return true;
    }
    bool draw(std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t) override {
        return true;
    }
    bool draw_indexed(const std::uint32_t count, std::uint32_t, std::uint32_t,
                      std::int32_t, std::uint32_t) override {
        ++indexed_draws;
        last_index_count = count;
        return true;
    }
    bool draw_indexed_indirect(vice::render::Buffer&,
                               const std::uint64_t offset) override {
        ++indexed_draws;
        ++indirect_draws;
        last_indirect_offset = offset;
        return true;
    }
    bool end_render_pass() override { return true; }
    bool present(vice::render::Swapchain&) override { return true; }

    std::uint32_t pipeline_binds = 0U;
    std::uint32_t constant_binds = 0U;
    std::uint32_t texture_binds = 0U;
    std::uint32_t vertex_binds = 0U;
    std::uint32_t index_binds = 0U;
    std::uint32_t indexed_draws = 0U;
    std::uint32_t indirect_draws = 0U;
    std::uint32_t compute_pipeline_binds = 0U;
    std::uint32_t compute_constant_binds = 0U;
    std::uint32_t compute_storage_binds = 0U;
    std::uint32_t compute_dispatches = 0U;
    std::uint32_t last_index_count = 0U;
    std::uint64_t last_indirect_offset = 0U;
    std::uint64_t constant_offset = 0U;
    std::uint64_t constant_size = 0U;
    vice::render::Buffer* constant_buffer = nullptr;
    std::vector<vice::render::Buffer*> constant_buffers;
    std::vector<std::uint64_t> constant_sizes;
    vice::render::Buffer* vertex_buffer = nullptr;
    vice::render::Buffer* index_buffer = nullptr;
    vice::render::IndexFormat index_format = vice::render::IndexFormat::uint16;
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
        const vice::render::TextureDesc& desc
    ) override {
        if (!vice::render::is_valid(desc)) return nullptr;
        ++created_textures;
        return std::make_unique<TestTexture>(desc);
    }
    std::unique_ptr<vice::render::Sampler> create_sampler(
        const vice::render::SamplerDesc&
    ) override { return nullptr; }
    std::unique_ptr<vice::render::ShaderModule> create_shader_module(
        const vice::render::ShaderModuleDesc& desc
    ) override {
        if (!vice::render::is_valid(desc)) return nullptr;
        ++created_shaders;
        return std::make_unique<TestShaderModule>(desc.stage);
    }
    std::unique_ptr<vice::render::ShaderModule> create_shader_module(
        const vice::render::ShaderBinaryDesc&
    ) override { return nullptr; }
    std::unique_ptr<vice::render::GraphicsPipeline> create_graphics_pipeline(
        const vice::render::GraphicsPipelineDesc& desc
    ) override {
        if (!vice::render::is_valid(desc)) return nullptr;
        ++created_pipelines;
        return std::make_unique<TestGraphicsPipeline>();
    }
    std::unique_ptr<vice::render::ComputePipeline> create_compute_pipeline(
        const vice::render::ComputePipelineDesc& desc
    ) override {
        if (!vice::render::is_valid(desc)) return nullptr;
        ++created_compute_pipelines;
        return std::make_unique<TestComputePipeline>();
    }
    std::unique_ptr<vice::render::CommandList> create_command_list() override {
        return std::make_unique<TestCommandList>();
    }
    vice::render::SubmissionId submit(
        std::unique_ptr<vice::render::CommandList>
    ) override { return 1U; }
    vice::render::SubmissionId completed_submission() const noexcept override { return 1U; }
    bool wait_for_submission(vice::render::SubmissionId) override { return true; }
    bool wait_idle() override { return true; }
    std::unique_ptr<vice::render::Swapchain> create_swapchain(
        vice::platform::Window&
    ) override { return nullptr; }

    std::uint32_t created_buffers = 0U;
    std::uint32_t created_textures = 0U;
    std::uint32_t created_shaders = 0U;
    std::uint32_t created_pipelines = 0U;
    std::uint32_t created_compute_pipelines = 0U;
};

} // namespace

int main() {
    using namespace vice;

    world::PlanetaryBodyDesc body;
    world::PersistentId::Bytes body_bytes{};
    body_bytes[15] = 13U;
    body.id = world::PersistentId{body_bytes};
    body.center = {1.0e9, 1.0e8, -1.0e9};
    body.equatorial_radius_m = 1'000.0;
    body.polar_radius_m = 990.0;
    body.rotation_period_seconds = 100.0;
    body.gravitational_parameter_m3_s2 = 1.0e7;
    const auto pose = world::evaluate_planetary_body_pose(
        body, body.rotation_epoch_unix_seconds
    );
    assert(pose.has_value());

    const world::PlanetaryTerrainTileId tile_id{
        .body = body.id,
        .face = world::PlanetaryCubeFace::positive_x,
        .level = 0U,
        .x = 0U,
        .y = 0U,
    };
    world::PlanetaryTerrainBuildSettings build_settings;
    build_settings.resolution = 9U;
    build_settings.skirt_depth_m = 2.0;
    build_settings.elevation_m = [](double latitude, double longitude) {
        return 3.0 * std::sin(latitude * 0.017453292519943295) *
            std::cos(longitude * 0.017453292519943295);
    };
    const auto built = world::build_planetary_terrain_tile(body, tile_id, build_settings);
    assert(built);

    TestDevice device;
    runtime::PlanetaryTerrainGpuCache cache;
    assert(cache.valid());
    auto mesh = std::make_shared<const world::PlanetaryTerrainMesh>(built.mesh);
    const std::array<std::shared_ptr<const world::PlanetaryTerrainMesh>, 1U> selected{mesh};
    const auto uploaded = cache.sync(device, selected, 1U);
    assert(uploaded.uploaded_tiles == 1U);
    assert(uploaded.resident_tiles == 1U);
    assert(cache.uses_device(device));

    TestDevice foreign_device;
    assert(!cache.uses_device(foreign_device));

    runtime::PlanetaryTerrainRenderer renderer;
    assert(renderer.valid());
    std::string diagnostics;
    assert(renderer.initialize(device, render::TextureFormat::rgba16_float, &diagnostics));
    assert(diagnostics.empty());
    assert(device.created_shaders == 4U);
    assert(device.created_pipelines == 3U);

    // The camera is placed just above the +X face. Camera-relative translation
    // remains small even though the planet's global centre is at billion-metre
    // coordinates.
    runtime::PlanetaryTerrainCameraFrame camera;
    camera.camera_position = {
        body.center.x + body.equatorial_radius_m + 10.0,
        body.center.y,
        body.center.z,
    };
    camera.clip_from_camera = math::identity();
    camera.world_to_camera_rotation = math::identity();

    runtime::PlanetaryTerrainMaterial material;
    material.base_color = {0.24F, 0.31F, 0.19F};
    material.roughness = 0.88F;
    material.sun_direction_camera = {-1.0F, 0.2F, 0.0F};
    material.sun_intensity = 2.0F;

    render::set_frame_upload_slot(0U);
    TestCommandList commands;
    const std::array<world::PlanetaryTerrainTileId, 1U> draw_tiles{tile_id};
    const auto drawn = renderer.draw(commands, cache, draw_tiles, body, *pose, camera, material);
    assert(drawn);
    assert(drawn.drawn_tiles == 1U);
    assert(drawn.missing_gpu_tiles == 0U);
    assert(drawn.triangles == built.mesh.indices.size() / 3U);
    assert(commands.pipeline_binds == 1U);
    assert(commands.constant_binds == 2U);
    assert(commands.texture_binds == 7U);
    // Terrain no longer allocates its own LUTs; only the 2 fallback textures
    // from initialize() exist on the terrain renderer.
    const std::uint32_t textures_after_first_draw = device.created_textures;
    assert(textures_after_first_draw == 2U);

    // Shared scene-owned LUT cache allocates one pair per active slot, reuses
    // on unchanged profile, and allocates zero LUTs on Low tier.
    runtime::PlanetaryAtmosphereGpuCache atmosphere_cache;
    assert(atmosphere_cache.allocated_texture_count() == 0U);
    assert(atmosphere_cache.update(
        device, static_cast<float>(body.equatorial_radius_m), 0.2F,
        runtime::RenderQualityTier::medium, true, &diagnostics
    ));
    assert(atmosphere_cache.allocated_texture_count() == 2U);
    const std::uint32_t textures_after_lut = device.created_textures;
    assert(textures_after_lut == 4U);

    runtime::PlanetaryTerrainWeather shared_weather{};
    shared_weather.surface_state_parameters = {0.71F, 0.42F, 0.63F, 0.18F};
    shared_weather.atmosphere_tier = runtime::RenderQualityTier::medium;
    shared_weather.atmosphere_transmittance = atmosphere_cache.current().transmittance;
    shared_weather.atmosphere_multiscatter = atmosphere_cache.current().multiscatter;
    TestCommandList cached_commands;
    const auto cached_draw = renderer.draw(
        cached_commands, cache, draw_tiles, body, *pose, camera, material, &shared_weather
    );
    assert(cached_draw);
    const auto weather_size = std::find(
        cached_commands.constant_sizes.begin(), cached_commands.constant_sizes.end(), 704U
    );
    assert(weather_size != cached_commands.constant_sizes.end());
    const auto weather_index = static_cast<std::size_t>(
        std::distance(cached_commands.constant_sizes.begin(), weather_size)
    );
    std::array<float, 4> uploaded_surface_state{};
    assert(cached_commands.constant_buffers[weather_index]->read(
        688U, std::as_writable_bytes(std::span{uploaded_surface_state})
    ));
    assert(std::abs(uploaded_surface_state[0] - 0.71F) < 1.0e-6F);
    assert(std::abs(uploaded_surface_state[1] - 0.42F) < 1.0e-6F);
    assert(std::abs(uploaded_surface_state[2] - 0.63F) < 1.0e-6F);
    assert(std::abs(uploaded_surface_state[3] - 0.18F) < 1.0e-6F);
    assert(device.created_textures == textures_after_lut);

    // Low tier releases the active slot's LUTs and allocates zero new textures.
    assert(atmosphere_cache.update(
        device, static_cast<float>(body.equatorial_radius_m), 0.2F,
        runtime::RenderQualityTier::low, true, &diagnostics
    ));
    assert(atmosphere_cache.allocated_texture_count() == 0U);
    runtime::PlanetaryTerrainWeather low_weather{};
    low_weather.atmosphere_tier = runtime::RenderQualityTier::low;
    TestCommandList low_commands;
    const auto low_draw = renderer.draw(
        low_commands, cache, draw_tiles, body, *pose, camera, material, &low_weather
    );
    assert(low_draw);
    assert(device.created_textures == textures_after_lut);
    assert(commands.vertex_binds == 1U);
    assert(commands.index_binds == 1U);
    assert(commands.indexed_draws == 1U);
    assert(commands.last_index_count == built.mesh.indices.size());
    assert(commands.constant_buffer != nullptr);
    assert(commands.constant_size == 176U);
    assert(commands.constant_offset == 0U);
    assert(commands.index_format == render::IndexFormat::uint32);

    TestCommandList depth_commands;
    const auto depth_draw = renderer.draw_depth(
        depth_commands, cache, draw_tiles, body, *pose, camera
    );
    assert(depth_draw);
    assert(depth_draw.drawn_tiles == 1U);
    assert(depth_draw.missing_gpu_tiles == 0U);
    assert(depth_commands.pipeline_binds == 1U);
    assert(depth_commands.indexed_draws == 1U);
    assert(depth_commands.constant_size == 176U);

    auto previous_camera = camera;
    previous_camera.camera_position.x -= 1.0;
    TestCommandList motion_commands;
    const auto motion_draw = renderer.draw_motion_vectors(
        motion_commands, cache, draw_tiles, body, *pose, camera,
        body, *pose, previous_camera
    );
    assert(motion_draw);
    assert(motion_draw.drawn_tiles == 1U);
    assert(motion_draw.missing_gpu_tiles == 0U);
    assert(motion_commands.pipeline_binds == 1U);
    assert(motion_commands.indexed_draws == 1U);
    assert(motion_commands.constant_size == 128U);

    // A second selected tile without GPU residency is counted, not dereferenced.
    auto missing_tile = tile_id;
    missing_tile.face = world::PlanetaryCubeFace::negative_x;
    const std::array<world::PlanetaryTerrainTileId, 1U> missing_selection{missing_tile};
    TestCommandList missing_commands;
    const auto missing = renderer.draw(
        missing_commands, cache, missing_selection, body, *pose, camera, material
    );
    assert(missing);
    assert(missing.drawn_tiles == 0U);
    assert(missing.missing_gpu_tiles == 1U);
    assert(missing_commands.pipeline_binds == 0U);

    // Reject distant camera-relative anchors before issuing any draws.
    runtime::PlanetaryTerrainCameraFrame distant_camera = camera;
    distant_camera.camera_position.x += 30'000'000.0;
    TestCommandList distant_commands;
    const auto out_of_range = renderer.draw(
        distant_commands, cache, draw_tiles, body, *pose, distant_camera, material
    );
    assert(!out_of_range);
    assert(out_of_range.drawn_tiles == 0U);
    assert(distant_commands.indexed_draws == 0U);

    // Invalid material input is rejected before touching the command list.
    runtime::PlanetaryTerrainMaterial invalid_material = material;
    invalid_material.roughness = 0.0F;
    TestCommandList invalid_commands;
    const auto invalid = renderer.draw(
        invalid_commands, cache, draw_tiles, body, *pose, camera, invalid_material
    );
    assert(!invalid);
    assert(invalid_commands.pipeline_binds == 0U);

    // A cache whose buffers were allocated by another Device must be rejected.
    runtime::PlanetaryTerrainGpuCache foreign_cache;
    const auto foreign_upload = foreign_cache.sync(foreign_device, selected, 1U);
    assert(foreign_upload.uploaded_tiles == 1U);
    TestCommandList foreign_commands;
    const auto foreign_result = renderer.draw(
        foreign_commands, foreign_cache, draw_tiles, body, *pose, camera, material
    );
    assert(!foreign_result);
    assert(foreign_commands.pipeline_binds == 0U);

    // The Reality Matrix water renderer uses the shared wave evaluator and emits an HDR indexed draw.
    runtime::RuntimeWaterSurfaceRenderer water_renderer{16U};
    assert(water_renderer.valid());
    assert(water_renderer.initialize(device, render::TextureFormat::rgba16_float, &diagnostics));
    assert(diagnostics.empty());
    runtime::RuntimeRealityMatrixFrame water_reality{};
    water_reality.valid = true;
    water_reality.unix_seconds = 1234.0;
    water_reality.surface.significant_wave_height_m = 1.8F;
    water_reality.surface.dominant_wave_period_s = 7.2F;
    water_reality.surface.wave_direction_degrees = 42.0F;
    runtime::RuntimeWaterSurfaceRenderDesc water_desc;
    water_desc.camera_position = {0.0, 1.0, 0.0};
    water_desc.patch_origin = {0.0, 0.0, -5.0};
    water_desc.width_m = 24.0F;
    water_desc.depth_m = 24.0F;
    water_desc.clip_from_camera = math::identity();
    water_desc.world_to_camera_rotation = math::identity();
    render::set_frame_upload_slot(0U);
    TestCommandList water_commands;
    const auto water_draw = water_renderer.draw(water_commands, water_reality, water_desc);
    assert(water_draw);
    assert(water_draw.drawn);
    assert(water_draw.vertices == 17U * 17U);
    assert(water_draw.triangles == 16U * 16U * 2U);
    assert(water_commands.pipeline_binds == 1U);
    assert(water_commands.vertex_binds == 1U);
    assert(water_commands.index_binds == 1U);
    assert(water_commands.indexed_draws == 1U);
    assert(water_commands.last_index_count == 16U * 16U * 6U);
    assert(water_commands.constant_binds == 1U);
    assert(water_commands.constant_size == 160U);

    runtime::RuntimeRealityMatrixFrame previous_water_reality = water_reality;
    previous_water_reality.unix_seconds -= 0.25;
    runtime::RuntimeWaterSurfaceRenderDesc previous_water_desc = water_desc;
    previous_water_desc.camera_position.z = -0.25;
    TestCommandList water_motion_commands;
    const auto water_motion = water_renderer.draw_motion_vectors(
        water_motion_commands,
        water_reality,
        previous_water_reality,
        water_desc,
        previous_water_desc,
        true
    );
    assert(water_motion);
    assert(water_motion.drawn);
    assert(water_motion.vertices == 17U * 17U);
    assert(water_motion.triangles == 16U * 16U * 2U);
    assert(water_motion_commands.pipeline_binds == 1U);
    assert(water_motion_commands.vertex_binds == 1U);
    assert(water_motion_commands.index_binds == 1U);
    assert(water_motion_commands.indexed_draws == 1U);
    assert(water_motion_commands.last_index_count == 16U * 16U * 6U);
    assert(water_motion_commands.constant_binds == 1U);
    assert(water_motion_commands.constant_size == 128U);

    // Geometric foliage consumes the shared Reality Matrix response and emits
    // both its opaque HDR geometry and its own current/previous motion stream.
    runtime::RuntimeFoliageRenderer foliage_renderer{
        runtime::RuntimeFoliageRendererSettings{
            .maximum_vertices = 64U,
            .maximum_indices = 96U,
        }
    };
    assert(foliage_renderer.valid());
    assert(foliage_renderer.initialize(device, render::TextureFormat::rgba16_float, &diagnostics));
    assert(diagnostics.empty());
    const std::array foliage_vertices{
        runtime::RuntimeFoliageVertex{
            .position = {-0.25F, 0.0F, 0.0F},
            .normal = {0.0F, 0.0F, 1.0F},
            .uv = {0.0F, 0.0F},
            .optical_thickness = 0.3F,
        },
        runtime::RuntimeFoliageVertex{
            .position = {0.25F, 0.0F, 0.0F},
            .normal = {0.0F, 0.0F, 1.0F},
            .uv = {1.0F, 0.0F},
            .optical_thickness = 0.3F,
        },
        runtime::RuntimeFoliageVertex{
            .position = {0.0F, 1.0F, 0.0F},
            .normal = {0.0F, 0.0F, 1.0F},
            .uv = {0.5F, 1.0F},
            .optical_thickness = 0.3F,
        },
    };
    const std::array<std::uint32_t, 3U> foliage_indices{0U, 1U, 2U};
    runtime::RuntimeFoliagePlantInstance foliage_plant;
    foliage_plant.root_world = {0.0F, 0.0F, -5.0F};
    foliage_plant.previous_root_world = foliage_plant.root_world;
    foliage_plant.plant_height_m = 1.0F;
    const std::array foliage_plants{foliage_plant};
    runtime::RuntimeFoliageRenderDesc foliage_desc;
    foliage_desc.vertices = foliage_vertices;
    foliage_desc.indices = foliage_indices;
    foliage_desc.plants = foliage_plants;
    foliage_desc.clip_from_world = math::identity();
    foliage_desc.previous_clip_from_world = math::identity();
    foliage_desc.camera_position_world = {0.0F, 0.0F, 0.0F};
    TestCommandList foliage_commands;
    const auto foliage_prepare = foliage_renderer.prepare_draw(
        foliage_commands, water_reality, foliage_desc
    );
    assert(foliage_prepare);
    assert(foliage_prepare.plants == 1U);
    assert(foliage_prepare.vertices == 3U);
    assert(foliage_prepare.triangles == 1U);
    assert(foliage_commands.compute_pipeline_binds == 2U);
    assert(foliage_commands.compute_constant_binds == 2U);
    assert(foliage_commands.compute_storage_binds == 5U);
    assert(foliage_commands.compute_dispatches == 2U);
    const auto foliage_draw = foliage_renderer.draw(
        foliage_commands, water_reality, foliage_desc
    );
    assert(foliage_draw);
    assert(foliage_draw.plants == 1U);
    assert(foliage_draw.vertices == 3U);
    assert(foliage_draw.triangles == 1U);
    assert(foliage_commands.pipeline_binds == 1U);
    // HDR instancing binds both the shared mesh stream and compacted instance stream.
    assert(foliage_commands.vertex_binds == 2U);
    assert(foliage_commands.index_binds == 1U);
    // One GPU indirect draw is encoded for each non-empty foliage LOD
    // geometry range. This fixture supplies high, medium and low meshes.
    assert(foliage_commands.indexed_draws == 3U);
    assert(foliage_commands.indirect_draws == 3U);
    assert(foliage_commands.last_indirect_offset ==
        2U * sizeof(vice::render::IndexedIndirectDrawArguments));
    assert(foliage_commands.constant_binds == 1U);
    assert(foliage_commands.constant_size == 144U);

    runtime::RuntimeRealityMatrixFrame previous_foliage_reality = water_reality;
    previous_foliage_reality.unix_seconds -= 0.25;
    TestCommandList foliage_motion_commands;
    const auto foliage_motion = foliage_renderer.draw_motion_vectors(
        foliage_motion_commands,
        water_reality,
        previous_foliage_reality,
        foliage_desc,
        true
    );
    assert(foliage_motion);
    assert(foliage_motion.plants == 1U);
    assert(foliage_motion.vertices == 3U);
    assert(foliage_motion.triangles == 1U);
    assert(foliage_motion_commands.pipeline_binds == 1U);
    assert(foliage_motion_commands.vertex_binds == 1U);
    assert(foliage_motion_commands.index_binds == 1U);
    assert(foliage_motion_commands.indexed_draws == 1U);
    assert(foliage_motion_commands.last_index_count == 3U);
    assert(foliage_motion_commands.constant_binds == 1U);
    assert(foliage_motion_commands.constant_size == 128U);

    std::cout << "planetary terrain, water and foliage HDR/temporal pipelines passed\n";
    return 0;
}
