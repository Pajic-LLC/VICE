#pragma once

#include <vice/math/math.hpp>
#include <vice/render/rhi.hpp>
#include <vice/runtime/vegetation_response.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vice::runtime {

struct RuntimeFoliageVertex {
    // Plant-local geometry; the root is at local (0, 0, 0), and local +Y is up.
    math::Vec3 position{};
    math::Vec3 normal{0.0F, 1.0F, 0.0F};
    float uv[2]{};
    // Linear optical thickness in [0, 1]; 0 is thin/transmissive, 1 is opaque.
    float optical_thickness = 0.5F;
};

struct RuntimeFoliagePlantInstance {
    math::Vec3 root_world{};
    float heading_radians = 0.0F;
    float scale = 1.0F;
    float plant_height_m = 1.0F;

    // Previous transform is used by temporal reprojection. When history is
    // invalid the renderer deliberately substitutes the current transform.
    math::Vec3 previous_root_world{};
    float previous_heading_radians = 0.0F;
    float previous_scale = 1.0F;

    RuntimeVegetationSpeciesSettings species{};
};

struct RuntimeFoliagePlacementCandidate {
    std::uint64_t stable_id = 0U;
    math::Vec3 root_world{};
    float terrain_slope_radians = 0.0F;
    float fertility = 1.0F;
};

struct RuntimeFoliagePopulationSettings {
    std::uint64_t seed = 1U;
    float candidate_cell_area_m2 = 1.0F;
    float density_per_m2 = 0.35F;
    float maximum_slope_radians = 0.82F;
    float minimum_fertility = 0.12F;
    float minimum_scale = 0.8F;
    float maximum_scale = 1.25F;
    float minimum_height_m = 1.5F;
    float maximum_height_m = 8.0F;
    float maximum_heading_radians = 6.28318530718F;
    std::uint32_t maximum_plants = 250000U;
    RuntimeVegetationSpeciesSettings species{};
};

struct RuntimeFoliagePopulationResult {
    std::vector<RuntimeFoliagePlantInstance> plants;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

[[nodiscard]] bool runtime_foliage_population_settings_valid(
    const RuntimeFoliagePopulationSettings& settings
) noexcept;
[[nodiscard]] RuntimeFoliagePopulationResult generate_runtime_foliage_population(
    std::span<const RuntimeFoliagePlacementCandidate> candidates,
    const RuntimeFoliagePopulationSettings& settings
);

enum class RuntimeFoliageLod : std::uint8_t {
    high_detail,
    medium_detail,
    low_detail,
    culled,
};

struct RuntimeFoliageLodSettings {
    float high_detail_distance_m = 24.0F;
    float medium_detail_distance_m = 80.0F;
    float low_detail_distance_m = 220.0F;
};

[[nodiscard]] bool runtime_foliage_lod_settings_valid(
    const RuntimeFoliageLodSettings& settings
) noexcept;
[[nodiscard]] RuntimeFoliageLod select_runtime_foliage_lod(
    float camera_distance_m,
    const RuntimeFoliageLodSettings& settings
) noexcept;

struct RuntimeFoliageMaterial {
    math::Vec3 base_color{0.13F, 0.36F, 0.075F};
    math::Vec3 sun_direction_world{0.0F, 1.0F, 0.0F};
    math::Vec3 sun_color{1.0F, 0.96F, 0.88F};
    math::Vec3 sky_irradiance{0.22F, 0.25F, 0.28F};
    float sun_intensity = 1.0F;
    float roughness = 0.72F;
};

struct RuntimeFoliageRenderDesc {
    // High-detail mesh is required. Medium/low meshes are optional; an omitted
    // level reuses the nearest supplied higher-detail geometry. Camera basis/FOV
    // drive conservative GPU frustum culling and distance-based LOD selection.
    std::span<const RuntimeFoliageVertex> vertices;
    std::span<const std::uint32_t> indices;
    std::span<const RuntimeFoliageVertex> medium_detail_vertices;
    std::span<const std::uint32_t> medium_detail_indices;
    std::span<const RuntimeFoliageVertex> low_detail_vertices;
    std::span<const std::uint32_t> low_detail_indices;
    std::span<const RuntimeFoliagePlantInstance> plants;
    RuntimeFoliageLodSettings lod_settings{};
    math::Mat4 clip_from_world = math::identity();
    math::Mat4 previous_clip_from_world = math::identity();
    math::Vec3 camera_position_world{};
    math::Vec3 camera_forward_world{0.0F, 0.0F, -1.0F};
    math::Vec3 camera_up_world{0.0F, 1.0F, 0.0F};
    float camera_vertical_fov_radians = 1.0471975512F;
    float camera_aspect_ratio = 1.0F;
    float camera_near_plane_m = 0.05F;
    float camera_far_plane_m = 10000.0F;
    RuntimeFoliageMaterial material{};
};

struct RuntimeFoliageRendererSettings {
    std::uint32_t maximum_vertices = 131072U;
    std::uint32_t maximum_indices = 393216U;
    std::uint32_t maximum_instances = 65536U;
};

struct RuntimeFoliageRayTracingGeometry {
    // Camera-relative, already-deformed position stream for the TLAS BLAS.
    std::vector<math::Vec3> positions;
    std::vector<std::uint32_t> indices;
    std::uint64_t source_fingerprint = 0U;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

[[nodiscard]] RuntimeFoliageRayTracingGeometry build_runtime_foliage_ray_tracing_geometry(
    const RuntimeRealityMatrixFrame& reality,
    const RuntimeFoliageRenderDesc& desc,
    RuntimeFoliageRendererSettings settings = {}
);

struct RuntimeFoliageRenderResult {
    // Number of CPU-supplied plant instances processed (before GPU visibility culling).
    std::uint32_t plants = 0U;
    // Geometry uploaded for the pass; for the GPU-driven HDR path these are
    // source mesh totals, not a GPU readback of visible instance totals.
    std::uint32_t vertices = 0U;
    std::uint32_t triangles = 0U;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty();
    }
};

[[nodiscard]] render::VertexBufferLayoutDesc runtime_foliage_vertex_layout() noexcept;
[[nodiscard]] render::VertexBufferLayoutDesc runtime_foliage_instance_layout() noexcept;
[[nodiscard]] render::VertexBufferLayoutDesc runtime_foliage_motion_vertex_layout() noexcept;
inline constexpr std::uint32_t runtime_foliage_shadow_view_count = 17U;
inline constexpr std::uint32_t runtime_foliage_camera_depth_view_index = 16U;

// Indexed opaque, two-sided geometric foliage. The HDR path uploads shared
// high/medium/low meshes and per-plant transform/weather data, then GPU compute
// culls against the camera frustum, compacts three LOD partitions and generates
// indexed-indirect arguments. Vertex shaders apply Reality Matrix deformation.
// Motion vectors retain CPU reference expansion for temporal consistency.
class RuntimeFoliageRenderer final {
public:
    explicit RuntimeFoliageRenderer(RuntimeFoliageRendererSettings settings = {});
    ~RuntimeFoliageRenderer();

    RuntimeFoliageRenderer(const RuntimeFoliageRenderer&) = delete;
    RuntimeFoliageRenderer& operator=(const RuntimeFoliageRenderer&) = delete;
    RuntimeFoliageRenderer(RuntimeFoliageRenderer&&) noexcept;
    RuntimeFoliageRenderer& operator=(RuntimeFoliageRenderer&&) noexcept;

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] bool initialize(
        render::Device& device,
        render::TextureFormat color_format,
        std::string* diagnostics = nullptr
    );

    // Encode GPU distance/LOD classification and indirect arguments while no
    // render pass is active. Call immediately before the opaque HDR pass.
    [[nodiscard]] RuntimeFoliageRenderResult prepare_draw(
        render::CommandList& commands,
        const RuntimeRealityMatrixFrame& reality,
        const RuntimeFoliageRenderDesc& desc
    );

    // Call inside the scene HDR pass after prepare_draw(). Mesh indices must
    // describe triangles.
    [[nodiscard]] RuntimeFoliageRenderResult draw(
        render::CommandList& commands,
        const RuntimeRealityMatrixFrame& reality,
        const RuntimeFoliageRenderDesc& desc
    );

    // Call while an rgba16_float surface-guide pass is active. Writes
    // front-facing octahedral world normals with the same deformation and LOD.
    [[nodiscard]] RuntimeFoliageRenderResult draw_surface_guide(
        render::CommandList& commands,
        const RuntimeRealityMatrixFrame& reality,
        const RuntimeFoliageRenderDesc& desc,
        math::Mat4 clip_from_world
    );

    // Call inside a depth-only directional-shadow pass. Each simultaneous view
    // owns a distinct frame constant buffer: indices 0-3 are directional
    // cascades, 4-15 are the two point-light cube maps, and 16 is camera depth.
    [[nodiscard]] RuntimeFoliageRenderResult draw_shadow(
        render::CommandList& commands,
        const RuntimeRealityMatrixFrame& reality,
        const RuntimeFoliageRenderDesc& desc,
        math::Mat4 clip_from_world,
        std::uint32_t shadow_view_index
    );

    // Call inside the motion-vector pass with the same geometry and instance
    // ordering used for draw(). Previous transforms and previous weather are
    // evaluated independently; invalid history emits zero motion.
    [[nodiscard]] RuntimeFoliageRenderResult draw_motion_vectors(
        render::CommandList& commands,
        const RuntimeRealityMatrixFrame& current_reality,
        const RuntimeRealityMatrixFrame& previous_reality,
        const RuntimeFoliageRenderDesc& desc,
        bool history_valid
    );

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vice::runtime
