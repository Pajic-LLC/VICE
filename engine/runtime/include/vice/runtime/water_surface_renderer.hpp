#pragma once

#include <vice/math/math.hpp>
#include <vice/render/mesh_input.hpp>
#include <vice/render/rhi.hpp>
#include <vice/runtime/water_surface.hpp>
#include <vice/world/spatial.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace vice::runtime {

struct RuntimeWaterSurfaceRenderMaterial {
    math::Vec3 deep_color{0.012F, 0.075F, 0.115F};
    math::Vec3 shallow_color{0.035F, 0.24F, 0.29F};
    math::Vec3 foam_color{0.78F, 0.88F, 0.88F};
    math::Vec3 sun_direction_world{0.25F, 0.86F, 0.42F};
    math::Vec3 sun_color{1.0F, 0.94F, 0.82F};
    math::Vec3 sky_irradiance{0.12F, 0.19F, 0.24F};
    float sun_intensity = 1.0F;
    float roughness = 0.08F;
    float opacity = 0.88F;
};

struct RuntimeWaterSurfaceRenderDesc {
    // Camera-relative projection and rotation. The rotation must not contain translation.
    math::Mat4 clip_from_camera = math::identity();
    math::Mat4 world_to_camera_rotation = math::identity();
    world::GlobalPosition camera_position{};
    // Patch origin is the world-space water datum; wave height is added to origin.y.
    world::GlobalPosition patch_origin{};
    float width_m = 1'000.0F;
    float depth_m = 1'000.0F;
    RuntimeWaterSurfaceSettings waves{};
    RuntimeWaterSurfaceRenderMaterial material{};
};

struct RuntimeWaterSurfaceRenderResult {
    bool drawn = false;
    std::uint32_t vertices = 0U;
    std::uint32_t triangles = 0U;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

// Draws a tessellated, wave-deformed water patch into an already-open HDR
// color/depth pass. Vertex displacement and normals use the exact CPU water
// evaluator, so the render surface stays phase-aligned with buoyancy queries.
// The caller owns pass ordering and should draw opaque terrain before water.
class RuntimeWaterSurfaceRenderer final {
public:
    explicit RuntimeWaterSurfaceRenderer(std::uint32_t grid_resolution = 64U);
    ~RuntimeWaterSurfaceRenderer();

    RuntimeWaterSurfaceRenderer(const RuntimeWaterSurfaceRenderer&) = delete;
    RuntimeWaterSurfaceRenderer& operator=(const RuntimeWaterSurfaceRenderer&) = delete;
    RuntimeWaterSurfaceRenderer(RuntimeWaterSurfaceRenderer&&) noexcept;
    RuntimeWaterSurfaceRenderer& operator=(RuntimeWaterSurfaceRenderer&&) noexcept;

    [[nodiscard]] bool initialize(
        render::Device& device,
        render::TextureFormat color_format,
        std::string* diagnostics = nullptr
    );

    [[nodiscard]] bool valid() const noexcept;

    [[nodiscard]] RuntimeWaterSurfaceRenderResult draw(
        render::CommandList& commands,
        const RuntimeRealityMatrixFrame& reality,
        const RuntimeWaterSurfaceRenderDesc& desc
    );

    // Reprojects the displaced grid from current and previous Reality Matrix
    // times/camera frames. Call inside the scene motion-vector pass.
    [[nodiscard]] RuntimeWaterSurfaceRenderResult draw_motion_vectors(
        render::CommandList& commands,
        const RuntimeRealityMatrixFrame& current_reality,
        const RuntimeRealityMatrixFrame& previous_reality,
        const RuntimeWaterSurfaceRenderDesc& current_desc,
        const RuntimeWaterSurfaceRenderDesc& previous_desc,
        bool history_valid
    );

    [[nodiscard]] std::uint32_t grid_resolution() const noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

[[nodiscard]] render::VertexBufferLayoutDesc runtime_water_surface_vertex_layout() noexcept;\n[[nodiscard]] render::VertexBufferLayoutDesc runtime_water_surface_motion_vertex_layout() noexcept;

} // namespace vice::runtime
