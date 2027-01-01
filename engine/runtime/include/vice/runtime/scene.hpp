#pragma once

#include <vice/math/math.hpp>
#include <vice/platform/window.hpp>
#include <vice/render/material_asset.hpp>
#include <vice/render/mesh_asset.hpp>
#include <vice/render/dynamic_resolution.hpp>
#include <vice/render/rhi.hpp>
#include <vice/render/upscaler.hpp>
#include <vice/runtime/astronomy.hpp>
#include <vice/runtime/reality_matrix.hpp>
#include <vice/runtime/environment_debug.hpp>
#include <vice/runtime/color_grade.hpp>
#include <vice/runtime/directional_shadow.hpp>
#include <vice/runtime/material_cache_telemetry.hpp>
#include <vice/runtime/planetary_terrain_renderer.hpp>
#include <vice/runtime/water_surface_renderer.hpp>
#include <vice/runtime/foliage_renderer.hpp>
#include <vice/runtime/render_resolution.hpp>
#include <vice/runtime/sun_shadow.hpp>
#include <vice/runtime/ray_diffuse_gi_settings.hpp>
#include <vice/runtime/ray_tracing_telemetry.hpp>
#include <vice/runtime/visibility.hpp>
#include <vice/runtime/visual_quality.hpp>
#include <vice/runtime/weather.hpp>
#include <vice/runtime/weather_sim.hpp>
#include <vice/world/world.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vice/render/authored_tangent_stream.hpp>

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vice::runtime {
struct ProxyMeshCatalogueView;

// Only the renderer's private catalogue opts into dropping static CPU upload
// streams after full decode and meshlet-plan validation. Editor/full-decoder
// users continue to get complete MeshAsset values.
struct ValidatedStaticMeshPayload {
    render::MeshAssetHeader identity;
    RuntimeBoundingSphere bounds;
    float origin_radius = 0.0F;
};

struct CookedMeshRecord {
    world::ResourceId resource_id{};
    std::filesystem::path path;
    render::MeshAsset asset;
    bool runtime_generated = false;
    std::uint64_t additional_resident_geometry_bytes = 0;
    std::optional<ValidatedStaticMeshPayload> static_backing{};
    render::MeshAssetFileReceipt file_receipt{};
    // Admitted once against the complete, validated dense mesh. Immutable
    // companion bytes remain available across base CPU reclaim/GPU eviction.
    std::optional<render::authored_tangent::Stream> authored_tangents{};
    [[nodiscard]] std::size_t vertex_count() const noexcept {
        return static_backing ? static_backing->identity.vertex_count : asset.vertices.size();
    }
    [[nodiscard]] std::size_t index_count() const noexcept {
        return static_backing ? static_backing->identity.index_count : asset.indices.size();
    }
};

class CookedMeshCatalog final {
public:
    [[nodiscard]] bool load(const std::filesystem::path& content_root);
    void release_static_upload_payloads(std::span<const world::ResourceId> rig_meshes);
    [[nodiscard]] const CookedMeshRecord* find(world::ResourceId resource_id) const noexcept;
    [[nodiscard]] std::span<const CookedMeshRecord> records() const noexcept;
    [[nodiscard]] const std::string& diagnostics() const noexcept;
    bool erase_runtime_record(world::ResourceId resource) noexcept;
    [[nodiscard]] bool upsert_runtime_record(
        CookedMeshRecord record,
        std::string* diagnostics = nullptr
    );

private:
    std::vector<CookedMeshRecord> records_;
    std::string diagnostics_;
};

struct CookedRenderMaterialRecord {
    world::ResourceId resource_id{};
    std::filesystem::path path;
    render::RenderMaterialAsset asset;
};

class CookedRenderMaterialCatalog final {
public:
    [[nodiscard]] bool load(const std::filesystem::path& content_root);
    [[nodiscard]] const CookedRenderMaterialRecord* find(world::ResourceId resource_id) const noexcept;
    [[nodiscard]] std::span<const CookedRenderMaterialRecord> records() const noexcept;
    [[nodiscard]] const std::string& diagnostics() const noexcept;

private:
    std::vector<CookedRenderMaterialRecord> records_;
    std::string diagnostics_;
};

struct RenderMeshInstance {
    world::PersistentId entity{};
    world::ResourceId mesh{};
    std::optional<world::ResourceId> material;
    world::SpatialState spatial{};
    world::AuthoredTransform authored{};
    // Mesh-local node identity for a selected geometry piece, including after materialization.
    std::uint32_t geometry_node_index = render::virtual_geometry_invalid_node;
};

struct RuntimeCameraView {
    world::PersistentId entity{};
    world::Camera camera{};
    math::Vec3 position{};
    math::Vec3 forward{0.0F, 0.0F, -1.0F};
    math::Vec3 up{0.0F, 1.0F, 0.0F};
    float aspect_ratio = 1.0F;
    math::Mat4 view_projection{};
};

inline constexpr std::size_t max_runtime_lights = 8U;
inline constexpr std::size_t runtime_shadow_cascade_count = 4U;
inline constexpr std::uint32_t runtime_shadow_map_size = 2048U;
inline constexpr float runtime_shadow_distance = 250.0F;
inline constexpr float runtime_shadow_split_lambda = 0.65F;
inline constexpr float runtime_shadow_transition_fraction = 0.10F;
inline constexpr std::size_t runtime_point_shadow_light_count = 2U;
inline constexpr std::size_t runtime_point_shadow_face_count = 6U;
inline constexpr std::uint32_t runtime_point_shadow_map_size = 1024U;
inline constexpr std::size_t runtime_local_reflection_probe_count = 2U;
inline constexpr std::uint64_t default_runtime_geometry_residency_budget =
    512ULL * 1024ULL * 1024ULL;
inline constexpr std::uint64_t default_runtime_texture_residency_budget =
    1024ULL * 1024ULL * 1024ULL;

struct RuntimeRenderResourceBudgets {
    std::uint64_t geometry_bytes = default_runtime_geometry_residency_budget;
    std::uint64_t texture_bytes = default_runtime_texture_residency_budget;

    friend bool operator==(const RuntimeRenderResourceBudgets&, const RuntimeRenderResourceBudgets&) = default;
};

struct RuntimeLight {
    world::PersistentId entity{};
    world::Light light{};
    math::Vec3 position{};
    world::GlobalPosition global_position{};
    math::Vec3 direction{};
};

struct RuntimeAtmosphereSettings {
    float rayleigh_strength = 1.0F;
    float mie_strength = 0.35F;
    float mie_anisotropy = 0.76F;
    float sun_angular_radius = 0.004675F;
    // Earth-reference geometry for the default atmospheric horizon. Projects
    // may replace these values when they use a different planetary body.
    float planetary_radius_m = 6'371'000.0F;
    float rayleigh_scale_height_m = 8'500.0F;
    float aerial_density = 0.00045F;
    float horizon_falloff = 0.18F;
    // Exponential height fog. Zero falloff keeps the historical uniform haze.
    float height_falloff = 0.035F;
    float fog_base_height = 0.0F;
    math::Vec3 ground_albedo{0.025F, 0.03F, 0.04F};
};

struct RuntimeAtmosphereFrame {
    math::Vec3 sun_direction{0.431934F, 0.863868F, 0.259161F};
    math::Vec3 sun_color{1.0F, 0.952381F, 0.880952F};
    float sun_intensity = 4.2F;
    // Physically plausible moonlight inputs (zero by default so existing
    // callers and daytime frames remain identical).
    math::Vec3 moon_direction{0.0F, 1.0F, 0.0F};
    math::Vec3 moon_color{0.76F, 0.84F, 1.0F};
    float moon_direct_intensity = 0.0F;
    float moon_ambient_intensity = 0.0F;
    // Additive artificial skyglow, separate from astronomical starlight and Moon.
    math::Vec3 artificial_skyglow_color{1.0F, 0.82F, 0.62F};
    float artificial_skyglow_zenith_nits = 0.0F;
    float artificial_ground_illuminance_lux = 0.0F;
    math::Vec3 lightning_flash_direction{0.0F, 1.0F, 0.0F};
    float lightning_flash_intensity = 0.0F;
    float polarizer_angle_radians = 0.0F;
    float polarizer_strength = 0.0F;
    RuntimeAtmosphereSettings settings{};
};

[[nodiscard]] float runtime_atmosphere_density_scale(
    float camera_altitude_m,
    const RuntimeAtmosphereSettings& settings
) noexcept;

[[nodiscard]] float runtime_atmosphere_horizon_dip(
    float camera_altitude_m,
    const RuntimeAtmosphereSettings& settings
) noexcept;

struct RuntimeReflectionProbe {
    world::PersistentId entity{};
    world::ReflectionProbe probe{};
    world::ResourceId environment{};
    world::GlobalPosition position{};
    world::AuthoredTransform authored{};
    // Optional lighting profile. This lets a daylight bake leave the scene
    // when the viewing camera switches to a different sky.
    std::optional<world::ResourceId> sky_environment;
};

struct RuntimeReflectionBlend {
    std::array<std::optional<world::ResourceId>, runtime_local_reflection_probe_count> local_environments{};
    std::array<std::optional<std::size_t>, runtime_local_reflection_probe_count> local_probe_indices{};
    std::array<float, runtime_local_reflection_probe_count> local_weights{};
    float global_weight = 1.0F;
};

struct RuntimeShadowCascade {
    float split_near = 0.0F;
    float split_far = 0.0F;
    math::Mat4 view_projection{};
};

struct RuntimeShadowView {
    world::PersistentId light_entity{};
    std::size_t light_index = 0;
    std::array<RuntimeShadowCascade, runtime_shadow_cascade_count> cascades{};
};

struct RuntimeShadowCascadeBlend {
    std::size_t primary = 0U;
    std::size_t secondary = 0U;
    float secondary_weight = 0.0F;
};

enum class RuntimePointShadowFace : std::uint8_t {
    positive_x = 0,
    negative_x = 1,
    positive_y = 2,
    negative_y = 3,
    positive_z = 4,
    negative_z = 5,
};

struct RuntimePointShadowView {
    world::PersistentId light_entity{};
    std::size_t light_index = 0U;
    world::GlobalPosition global_position{};
    float range = 0.0F;
    std::array<math::Mat4, runtime_point_shadow_face_count> face_view_projections{};
};

[[nodiscard]] std::vector<RuntimeLight> collect_runtime_lights(const world::World& world);

[[nodiscard]] RuntimeAtmosphereFrame runtime_atmosphere_frame(
    std::span<const RuntimeLight> lights
) noexcept;

[[nodiscard]] math::Vec3 evaluate_runtime_sky_radiance(
    math::Vec3 view_direction,
    const RuntimeAtmosphereFrame& atmosphere
) noexcept;

// Evaluates the procedural sky from a camera above the reference planet's
// surface. Altitude is measured in world metres above fog_base_height.
[[nodiscard]] math::Vec3 evaluate_runtime_sky_radiance(
    math::Vec3 view_direction,
    const RuntimeAtmosphereFrame& atmosphere,
    float camera_altitude_m
) noexcept;

// Same atmosphere as the visible sky, without the solar disk. Surface IBL uses
// this so the directional light remains the only direct sun source.
[[nodiscard]] math::Vec3 evaluate_runtime_sky_lighting_radiance(
    math::Vec3 view_direction,
    const RuntimeAtmosphereFrame& atmosphere
) noexcept;

[[nodiscard]] float runtime_atmosphere_transmittance(
    float distance,
    const RuntimeAtmosphereSettings& settings
) noexcept;

[[nodiscard]] float runtime_atmosphere_optical_depth(
    float camera_height,
    float surface_height,
    float distance,
    const RuntimeAtmosphereSettings& settings
) noexcept;

[[nodiscard]] float runtime_atmosphere_height_transmittance(
    float camera_height,
    float surface_height,
    float distance,
    const RuntimeAtmosphereSettings& settings
) noexcept;

[[nodiscard]] std::vector<RuntimeReflectionProbe> collect_runtime_reflection_probes(
    const world::World& world
);

[[nodiscard]] RuntimeReflectionBlend select_runtime_reflection_probes(
    world::GlobalPosition point,
    std::span<const RuntimeReflectionProbe> probes
) noexcept;

[[nodiscard]] math::Vec3 parallax_correct_reflection_direction(
    world::GlobalPosition point,
    math::Vec3 world_direction,
    const RuntimeReflectionProbe& probe
) noexcept;

[[nodiscard]] std::optional<std::size_t> select_runtime_shadow_light(
    std::span<const RuntimeLight> lights
) noexcept;

[[nodiscard]] std::array<float, runtime_shadow_cascade_count> runtime_shadow_cascade_splits(
    const RuntimeCameraView& camera
) noexcept;

[[nodiscard]] RuntimeShadowCascadeBlend runtime_shadow_cascade_blend(
    float world_depth,
    const std::array<float, runtime_shadow_cascade_count>& splits
) noexcept;

[[nodiscard]] std::optional<RuntimeShadowView> directional_shadow_view(
    const RuntimeCameraView& camera,
    std::span<const RuntimeLight> lights
) noexcept;

[[nodiscard]] RuntimePointShadowFace runtime_point_shadow_face(math::Vec3 light_to_point) noexcept;

[[nodiscard]] math::Mat4 runtime_point_shadow_face_view_projection(
    RuntimePointShadowFace face,
    float range
) noexcept;

[[nodiscard]] RuntimeVisibilityFrustum runtime_point_shadow_face_frustum(
    RuntimePointShadowFace face,
    float range
) noexcept;

[[nodiscard]] std::array<std::optional<RuntimePointShadowView>, runtime_point_shadow_light_count>
runtime_point_shadow_views(
    world::GlobalPosition camera_position,
    std::span<const RuntimeLight> lights,
    const RuntimeVisibilityFrustum* receiver_frustum = nullptr
) noexcept;

[[nodiscard]] std::vector<RenderMeshInstance> collect_render_mesh_instances(
    const world::World& world
);

[[nodiscard]] math::Mat4 runtime_model_matrix(const RenderMeshInstance& instance) noexcept;

[[nodiscard]] math::Mat4 runtime_model_matrix_relative_to(
    const RenderMeshInstance& instance,
    world::GlobalPosition origin
) noexcept;

[[nodiscard]] std::optional<RuntimeCameraView> primary_camera_view(
    const world::World& world,
    float aspect_ratio
) noexcept;

struct SkinningInfo {
    std::size_t instances = 0, vertices = 0, evaluated_vertices = 0;
};
struct SkinningObservation {
    world::PersistentId entity{}, root{};
    world::ResourceId source{}, resource{};
    std::size_t vertices = 0;
    std::uint32_t clip = 0;
    double sampled_time = 0;
    std::uint64_t fingerprint = 0, previous_fingerprint = 0;
    math::Vec3 minimum{}, maximum{};
    bool reduced = false, gpu_uploaded = false;
};
// Select the raw forward-shading output for an inspection frame.
enum class RuntimeLightingView : std::uint8_t {
    beauty = 0,
    base_color = 1,
    world_normal = 2,
    roughness_metallic = 3,
    direct_diffuse = 4,
    direct_specular = 5,
    directional_visibility = 6,
    diffuse_gi = 7,
    diffuse_environment = 8,
    ambient_occlusion = 9,
    specular_environment = 10,
    device_depth = 11,
    indirect_diffuse = 12,
    ray_reflection_radiance = 13,
};

// Offscreen investigation controls. Defaults retain normal runtime rendering.
struct RuntimeRenderDiagnostics {
    bool ray_reflections = true;
    bool reflection_hit_history = true;
    bool ray_ambient_occlusion = true;
    bool screen_space_ambient_occlusion = true;
    bool screen_space_reflections = false;
    bool screen_space_diffuse_gi = false;
    bool temporal_antialiasing = true;
    bool reactive_transparency = true;
    bool local_reflection_probes = true;
    bool blended_surfaces = true;
    bool build_ray_scene = true;
    bool interleaved_occlusion = false;
    bool quarter_occlusion = false;
    bool point_shadow_cache = true;
};

struct RuntimeRenderFrameProfile {
    double residency_seconds = 0.0; // Planning, streaming and resource uploads.
    double prepare_seconds = 0.0;   // Visibility, frame constants and ray scene preparation.
    double encode_seconds = 0.0;    // Command encoding before the main submit.
    double submit_seconds = 0.0;    // Main submit and completion wait.
    double gpu_seconds = 0.0;       // Completed submissions across the frame.
    std::uint64_t geometry_bytes = 0U;
    std::uint64_t texture_bytes = 0U;
    std::size_t geometry_resources = 0U;
    std::size_t texture_resources = 0U;
    std::size_t resident_instances = 0U;
    std::size_t virtual_instances = 0U;
    std::size_t cluster_candidates = 0U;
    std::size_t legacy_color_draws = 0U;
    std::size_t directional_shadow_cascades_rendered = 0U;
    std::size_t directional_shadow_cascades_reused = 0U;
    std::size_t point_shadow_faces_rendered = 0U;
    std::size_t point_shadow_faces_reused = 0U;
    bool hiz_used = false;
    std::optional<std::uint32_t> frustum_survivors;
    std::optional<std::uint32_t> hiz_survivors;
    std::optional<std::size_t> resident_objects;
    std::optional<std::size_t> frustum_objects;
    std::optional<std::size_t> hiz_objects;
    // False after a failed/skipped render; no stale prior-frame observation.
    bool completed = false;
    bool virtual_instances_sampled = false;
    std::uint64_t conventional_texture_residency_generation = 0U;
    RuntimeMaterialCacheTelemetry material_cache{};
};

struct RuntimeLegacyForwardSubmission {
    world::ResourceId mesh{};
    world::ResourceId material{};
    std::uint32_t material_version = 0U;
    std::uint32_t index_count = 0U;
    bool masked = false;
    bool starts_masked_run = false;
};

class RuntimeSceneRenderer final {
public:
    RuntimeSceneRenderer();
    ~RuntimeSceneRenderer();

    RuntimeSceneRenderer(const RuntimeSceneRenderer&) = delete;
    RuntimeSceneRenderer& operator=(const RuntimeSceneRenderer&) = delete;
    RuntimeSceneRenderer(RuntimeSceneRenderer&&) noexcept;
    RuntimeSceneRenderer& operator=(RuntimeSceneRenderer&&) noexcept;

    [[nodiscard]] bool initialize(
        render::Device& device,
        render::TextureFormat color_format,
        const std::filesystem::path& content_root,
        std::string* diagnostics = nullptr
    );

    // Size scene targets, not the native window or swapchain.
    [[nodiscard]] bool resize(
        platform::WindowMetrics metrics,
        std::string* diagnostics = nullptr
    );

    // Transient world-image effect in the final tone map, before any game HUD.
    // Non-finite, negative and uncapped caller values cannot escape [0, 6].
    void set_background_blur_pixels(float pixels) noexcept;
    [[nodiscard]] bool set_astronomy_settings(
        RuntimeAstronomySettings settings,
        std::string* diagnostics = nullptr
    );
    // Optional debug-only environment scrubber override. Non-owning pointer;
    // pass nullptr to restore normal simulation-driven astronomy and weather.
    void set_environment_debug(const RuntimeEnvironmentDebugController* controller) noexcept;
    [[nodiscard]] RuntimeMoonlightFrame last_moonlight_frame() const noexcept;
    [[nodiscard]] RuntimeRealityMatrixFrame last_reality_matrix_frame() const noexcept;
    [[nodiscard]] RuntimeEnvironmentDebugSnapshot last_environment_snapshot() const noexcept;
    void set_adaptive_exposure(bool enabled) noexcept;
    [[nodiscard]] bool set_exposure(
        float exposure,
        std::string* diagnostics = nullptr
    );

    [[nodiscard]] bool set_bloom(
        float threshold,
        float soft_knee,
        float strength,
        std::string* diagnostics = nullptr
    );

    [[nodiscard]] bool set_color_grade(
        RuntimeColorGradeSettings settings,
        std::string* diagnostics = nullptr
    );
    [[nodiscard]] RuntimeColorGradeSettings color_grade() const noexcept;

    [[nodiscard]] bool set_visual_quality_tier(
        RenderQualityTier tier,
        std::string* diagnostics = nullptr
    );
    [[nodiscard]] RuntimeVisualQualitySettings visual_quality() const noexcept;

    // Weather input for the analytic cloud layer and its ground shadows.
    // Stores state only; constants are uploaded per frame after the slot wait.
    [[nodiscard]] bool set_cloud_weather(
        RuntimeCloudWeatherSettings settings,
        std::string* diagnostics = nullptr
    );
    [[nodiscard]] RuntimeCloudWeatherSettings cloud_weather() const noexcept;
    [[nodiscard]] bool set_weather_state(
        RuntimeWeatherState state,
        std::string* diagnostics = nullptr
    );
    [[nodiscard]] bool set_weather_transition(
        RuntimeWeatherTransition transition,
        std::string* diagnostics = nullptr
    );
    [[nodiscard]] RuntimeWeatherState weather_state() const noexcept;
    void clear_authored_weather() noexcept;
    [[nodiscard]] bool set_weather_sim_settings(
        RuntimeWeatherSimSettings settings,
        std::string* diagnostics = nullptr
    );
    [[nodiscard]] RuntimeWeatherSimSettings weather_sim_settings() const noexcept;
    [[nodiscard]] RuntimeWeatherSimState last_weather_sim_state() const noexcept;
    [[nodiscard]] RuntimeWeatherSource last_weather_source() const noexcept;
    [[nodiscard]] bool set_artificial_light_sources(
        std::span<const RuntimeArtificialLightSource> sources,
        std::string* diagnostics = nullptr
    );
    [[nodiscard]] bool set_sky_polarizer(
        float angle_radians,
        float strength,
        std::string* diagnostics = nullptr
    );
    void set_far_field_moon_visible(bool visible) noexcept;

    [[nodiscard]] bool set_vignette(
        float intensity,
        std::string* diagnostics = nullptr
    );

    // Opt in to drawing one selected planetary body in the forward HDR pass.
    // Refresh the body pose and selected draw tiles each frame. The GPU cache
    // must remain alive until clear_planetary_terrain() or renderer teardown.
    // The caller owns LOD, streaming, collision admission and the camera-space
    // solar direction supplied in material.
    [[nodiscard]] bool set_planetary_terrain(
        PlanetaryTerrainGpuCache& cache,
        const world::PlanetaryBodyDesc& body,
        const world::PlanetaryBodyPose& pose,
        std::span<const world::PlanetaryTerrainTileId> draw_tiles,
        PlanetaryTerrainMaterial material = {},
        std::string* diagnostics = nullptr
    );
    void clear_planetary_terrain() noexcept;

    // Draw a Reality Matrix-driven water patch after opaque forward geometry in
    // the HDR pass. Refresh camera position/orientation each frame; patch and
    // wave settings may remain unchanged. clear_water_surface() disables it.
    [[nodiscard]] bool set_water_surface(
        RuntimeWaterSurfaceRenderDesc desc,
        std::string* diagnostics = nullptr
    );
    void clear_water_surface() noexcept;

    // Submit indexed two-sided foliage geometry for the current and temporal
    // motion-vector passes. Input spans are copied and owned by the scene renderer.
    // Use update_foliage_instances() for low-copy per-frame transform refreshes.
    [[nodiscard]] bool set_foliage(
        const RuntimeFoliageRenderDesc& desc,
        std::string* diagnostics = nullptr
    );
    // Update per-frame transforms and view data without recopying static mesh geometry.
    [[nodiscard]] bool update_foliage_instances(
        std::span<const RuntimeFoliagePlantInstance> plants,
        math::Mat4 clip_from_world,
        math::Mat4 previous_clip_from_world,
        math::Vec3 camera_position_world,
        RuntimeFoliageMaterial material = {},
        std::string* diagnostics = nullptr
    );
    void clear_foliage() noexcept;

    [[nodiscard]] bool set_resource_budgets(
        RuntimeRenderResourceBudgets budgets,
        std::string* diagnostics = nullptr
    );

    // Stable shadow maps and local probes remain active in both review profiles.
    [[nodiscard]] bool set_gameplay_review_profile(bool ray_indirect, std::string* diagnostics);
    [[nodiscard]] bool set_ray_diffuse_gi_settings(
        RuntimeRayDiffuseGiSettings settings,
        std::string* diagnostics = nullptr
    );
    [[nodiscard]] RuntimeRayDiffuseGiSettings ray_diffuse_gi_settings() const noexcept;

    void set_lighting_view(const RuntimeLightingView view) noexcept;
    void set_render_diagnostics(RuntimeRenderDiagnostics settings) noexcept;
    [[nodiscard]] RuntimeRenderDiagnostics render_diagnostics() const noexcept { return render_diagnostics_; }
    [[nodiscard]] bool effective_screen_space_reflections_enabled() const noexcept;
    [[nodiscard]] bool effective_screen_space_diffuse_gi_enabled() const noexcept;
    [[nodiscard]] bool effective_volumetric_clouds_enabled() const noexcept;
    [[nodiscard]] render::DeviceCapabilities device_capabilities() const noexcept;
    void set_dynamic_resolution_settings(render::DynamicResolutionSettings settings) noexcept;
    [[nodiscard]] render::DynamicResolutionSettings dynamic_resolution_settings() const noexcept;
    [[nodiscard]] float render_scale() const noexcept;
    [[nodiscard]] bool temporal_history_valid() const noexcept;
    [[nodiscard]] std::uint64_t temporal_history_frames() const noexcept;

    void set_directional_shadow_mode(RuntimeDirectionalShadowMode mode) noexcept;
    [[nodiscard]] RuntimeDirectionalShadowMode directional_shadow_mode() const noexcept;
    [[nodiscard]] RuntimeDirectionalShadowTelemetry directional_shadow_telemetry() const noexcept;
    [[nodiscard]] RuntimeRayTracingTelemetry ray_tracing_telemetry() const noexcept;
    void enable_visibility_profile() noexcept { profile_visibility_ = true; }
    void enable_legacy_forward_profile() noexcept { profile_legacy_forward_ = true; }
    [[nodiscard]] std::span<const RuntimeLegacyForwardSubmission> legacy_forward_profile() const noexcept {
        return legacy_forward_profile_;
    }
    [[nodiscard]] RuntimeRenderFrameProfile frame_profile() const noexcept { return frame_profile_; }
    [[nodiscard]] SkinningInfo skinning_info() const noexcept;
    [[nodiscard]] ProxyMeshCatalogueView presentation_proxy_mesh_catalogue() const noexcept;
    [[nodiscard]] std::vector<SkinningObservation>
    skinning_observations(world::PersistentId endpoint) const;
    [[nodiscard]] render::Texture* reflection_surface_guide() const noexcept;
    [[nodiscard]] render::Texture* motion_vector_buffer() const noexcept;
    [[nodiscard]] render::Texture* diffuse_gi_buffer() const noexcept;
    [[nodiscard]] render::Texture* ray_reflection_radiance() const noexcept;
    [[nodiscard]] render::Buffer* ray_reflection_hits() const noexcept;

    [[nodiscard]] bool render(
        const world::World& world,
        render::Swapchain& swapchain,
        platform::WindowMetrics metrics,
        render::Color clear_color,
        std::string* diagnostics = nullptr
    );

    // Independently cap the scene targets; the final tone-map still fills the
    // supplied native drawable. The existing overload is always native.
    [[nodiscard]] bool render(
        const world::World& world,
        render::Swapchain& swapchain,
        platform::WindowMetrics output_metrics,
        RenderResolution resolution,
        render::Color clear_color,
        std::string* diagnostics = nullptr
    );

    // Render the standard frame graph to a same-size color attachment without presenting.
    [[nodiscard]] bool render_offscreen(
        const world::World& world,
        render::Texture& target,
        render::Color clear_color,
        std::string* diagnostics = nullptr
    );
    // Same production tone-map path as the swapchain, suitable for actual
    // backend readback of independently sized scene and presentation targets.
    [[nodiscard]] bool render_offscreen(
        const world::World& world,
        render::Texture& target,
        RenderResolution resolution,
        render::Color clear_color,
        std::string* diagnostics = nullptr
    );
    [[nodiscard]] render::Texture* raw_scene_color() const noexcept;
    [[nodiscard]] render::Texture* resolved_scene_color() const noexcept;
    // Post-process diagnostics: horizontally and vertically blurred bloom,
    // and the most recent exposure meter result.
    [[nodiscard]] render::Texture* bloom_color() const noexcept;
    [[nodiscard]] render::Texture* exposure_color() const noexcept;
    // False while a temporal upscaler owns the temporal resolve and the two TAA
    // color history textures have been released (issue #619).
    [[nodiscard]] bool taa_color_history_allocated() const noexcept;

private:
    [[nodiscard]] bool render_frame(
        const world::World& world,
        render::Swapchain* swapchain,
        render::Texture* target,
        platform::WindowMetrics metrics,
        platform::WindowMetrics output_metrics,
        render::Color clear_color,
        std::string* diagnostics
    );
    [[nodiscard]] bool render_legacy(
        const world::World& world,
        render::Swapchain* swapchain,
        render::Texture* target,
        platform::WindowMetrics metrics,
        platform::WindowMetrics output_metrics,
        render::Color clear_color,
        std::string* diagnostics
    );
    [[nodiscard]] bool complete_pending_scene_slot(
        std::uint32_t slot,
        std::string* diagnostics
    );
    [[nodiscard]] bool complete_pending_scene_frame(std::string* diagnostics);

    struct State;
    std::unique_ptr<State> state_;
    RuntimeRayDiffuseGiSettings ray_diffuse_gi_settings_{};
    RuntimeRenderDiagnostics render_diagnostics_{};
    RuntimeLightingView lighting_view_ = RuntimeLightingView::beauty;
    RuntimeDirectionalShadowMode directional_shadow_mode_ = RuntimeDirectionalShadowMode::automatic;
    RuntimeRenderFrameProfile frame_profile_{};
    bool profile_visibility_ = false;
    bool profile_legacy_forward_ = false;
    std::vector<RuntimeLegacyForwardSubmission> legacy_forward_profile_;
    RuntimeDirectionalShadowTelemetry directional_shadow_telemetry_{};
};

} // namespace vice::runtime
