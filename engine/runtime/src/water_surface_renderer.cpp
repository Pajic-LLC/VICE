#include <vice/runtime/water_surface_renderer.hpp>

#include <vice/render/constant_ring.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace vice::runtime {
namespace {

constexpr std::uint32_t minimum_grid_resolution = 8U;
constexpr std::uint32_t maximum_grid_resolution = 256U;

struct WaterGpuVertex {
    float camera_position[3]{};
    float camera_normal[3]{};
    float surface_data[2]{}; // foam coverage, world-up normal component.
};
static_assert(sizeof(WaterGpuVertex) == 8U * sizeof(float));

struct WaterMotionGpuVertex {
    float current_camera_position[3]{};
    float previous_camera_position[3]{};
};
static_assert(sizeof(WaterMotionGpuVertex) == 6U * sizeof(float));

struct WaterMotionFrameConstants {
    math::Mat4 current_clip_from_camera{};
    math::Mat4 previous_clip_from_camera{};
};
static_assert(sizeof(WaterMotionFrameConstants) == 128U);

struct WaterFrameConstants {
    math::Mat4 clip_from_camera{};
    float shallow_color[4]{};
    float deep_color[4]{};
    float foam_color[4]{};
    float sun_direction_intensity[4]{};
    float sun_color_roughness[4]{};
    float sky_irradiance_opacity[4]{};
};
static_assert(sizeof(WaterFrameConstants) == 160U);
static_assert(offsetof(WaterFrameConstants, shallow_color) == 64U);
static_assert(offsetof(WaterFrameConstants, deep_color) == 80U);
static_assert(offsetof(WaterFrameConstants, foam_color) == 96U);
static_assert(offsetof(WaterFrameConstants, sun_direction_intensity) == 112U);
static_assert(offsetof(WaterFrameConstants, sun_color_roughness) == 128U);
static_assert(offsetof(WaterFrameConstants, sky_irradiance_opacity) == 144U);

constexpr render::ShaderBindingKey water_frame_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0U, .space = 0U, .array_element = 0U,
};
constexpr std::array water_shader_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0U, .space = 0U, .count = 1U, .unbounded = false,
    },
};

constexpr render::ShaderBindingKey water_motion_frame_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 1U, .space = 0U, .array_element = 0U,
};
constexpr std::array water_motion_shader_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 1U, .space = 0U, .count = 1U, .unbounded = false,
    },
};

constexpr std::string_view water_hlsl_source = R"(
cbuffer WaterFrame : register(b0, space0) {
    float4x4 clip_from_camera;
    float4 shallow_color;
    float4 deep_color;
    float4 foam_color;
    float4 sun_direction_intensity;
    float4 sun_color_roughness;
    float4 sky_irradiance_opacity;
};

struct WaterVertexIn {
    float3 camera_position : POSITION0;
    float3 camera_normal : NORMAL0;
    float2 surface_data : TEXCOORD0;
};
struct WaterVertexOut {
    float4 position : SV_Position;
    float3 camera_position : TEXCOORD0;
    float3 camera_normal : TEXCOORD1;
    float foam : TEXCOORD2;
    float world_up_normal : TEXCOORD3;
};

WaterVertexOut vice_water_vs(WaterVertexIn input) {
    WaterVertexOut output;
    output.position = mul(clip_from_camera, float4(input.camera_position, 1.0));
    output.camera_position = input.camera_position;
    output.camera_normal = normalize(input.camera_normal);
    output.foam = saturate(input.surface_data.x);
    output.world_up_normal = saturate(input.surface_data.y);
    return output;
}

float4 vice_water_fs(WaterVertexOut input) : SV_Target0 {
    const float3 normal = normalize(input.camera_normal);
    const float3 view_direction = normalize(-input.camera_position);
    const float3 light_direction = normalize(sun_direction_intensity.xyz);
    const float ndv = saturate(dot(normal, view_direction));
    const float ndl = saturate(dot(normal, light_direction));
    const float fresnel = 0.02 + 0.98 * pow(1.0 - ndv, 5.0);
    const float3 half_direction = normalize(view_direction + light_direction);
    const float roughness = clamp(sun_color_roughness.w, 0.025, 0.85);
    const float specular_power = lerp(180.0, 18.0, roughness);
    const float specular = pow(saturate(dot(normal, half_direction)), specular_power) *
        max(sun_direction_intensity.w, 0.0);
    const float depth_tint = saturate(0.38 + (1.0 - input.world_up_normal) * 0.62);
    const float3 body_color = lerp(shallow_color.rgb, deep_color.rgb, depth_tint);
    const float3 ambient = body_color * max(sky_irradiance_opacity.rgb, 0.0);
    const float3 direct = body_color * max(sun_color_roughness.rgb, 0.0) *
        (0.12 + ndl * 0.32);
    const float3 reflection = max(sun_color_roughness.rgb, 0.0) * specular;
    const float3 water = ambient + direct + lerp(body_color, reflection, fresnel);
    const float foam = saturate(input.foam);
    const float3 final_color = lerp(water, foam_color.rgb, foam);
    const float alpha = saturate(sky_irradiance_opacity.w + foam * 0.08);
    return float4(final_color, alpha);
}
)";

constexpr std::string_view water_metal_source = R"(
#include <metal_stdlib>
using namespace metal;

struct WaterFrame {
    float4x4 clip_from_camera;
    float4 shallow_color;
    float4 deep_color;
    float4 foam_color;
    float4 sun_direction_intensity;
    float4 sun_color_roughness;
    float4 sky_irradiance_opacity;
};
struct WaterVertexIn {
    float3 camera_position [[attribute(11)]];
    float3 camera_normal [[attribute(12)]];
    float2 surface_data [[attribute(13)]];
};
struct WaterVertexOut {
    float4 position [[position]];
    float3 camera_position;
    float3 camera_normal;
    float foam;
    float world_up_normal;
};

vertex WaterVertexOut vice_water_vs(
    WaterVertexIn input [[stage_in]],
    constant WaterFrame& frame [[buffer(0)]]
) {
    WaterVertexOut output;
    output.position = frame.clip_from_camera * float4(input.camera_position, 1.0f);
    output.camera_position = input.camera_position;
    output.camera_normal = normalize(input.camera_normal);
    output.foam = clamp(input.surface_data.x, 0.0f, 1.0f);
    output.world_up_normal = clamp(input.surface_data.y, 0.0f, 1.0f);
    return output;
}

fragment float4 vice_water_fs(
    WaterVertexOut input [[stage_in]],
    constant WaterFrame& frame [[buffer(0)]]
) {
    const float3 normal = normalize(input.camera_normal);
    const float3 view_direction = normalize(-input.camera_position);
    const float3 light_direction = normalize(frame.sun_direction_intensity.xyz);
    const float ndv = clamp(dot(normal, view_direction), 0.0f, 1.0f);
    const float ndl = clamp(dot(normal, light_direction), 0.0f, 1.0f);
    const float fresnel = 0.02f + 0.98f * pow(1.0f - ndv, 5.0f);
    const float3 half_direction = normalize(view_direction + light_direction);
    const float roughness = clamp(frame.sun_color_roughness.w, 0.025f, 0.85f);
    const float specular_power = mix(180.0f, 18.0f, roughness);
    const float specular = pow(clamp(dot(normal, half_direction), 0.0f, 1.0f),
        specular_power) * max(frame.sun_direction_intensity.w, 0.0f);
    const float depth_tint = clamp(0.38f + (1.0f - input.world_up_normal) * 0.62f, 0.0f, 1.0f);
    const float3 body_color = mix(frame.shallow_color.rgb, frame.deep_color.rgb, depth_tint);
    const float3 ambient = body_color * max(frame.sky_irradiance_opacity.rgb, float3(0.0f));
    const float3 direct = body_color * max(frame.sun_color_roughness.rgb, float3(0.0f)) *
        (0.12f + ndl * 0.32f);
    const float3 reflection = max(frame.sun_color_roughness.rgb, float3(0.0f)) * specular;
    const float3 water = ambient + direct + mix(body_color, reflection, fresnel);
    const float foam = clamp(input.foam, 0.0f, 1.0f);
    const float3 final_color = mix(water, frame.foam_color.rgb, foam);
    const float alpha = clamp(frame.sky_irradiance_opacity.w + foam * 0.08f, 0.0f, 1.0f);
    return float4(final_color, alpha);
}
)";

constexpr std::string_view water_motion_hlsl_source = R"(
cbuffer WaterMotionFrame : register(b1, space0) {
    float4x4 current_clip_from_camera;
    float4x4 previous_clip_from_camera;
};
struct WaterMotionVertexIn {
    float3 current_camera_position : POSITION0;
    float3 previous_camera_position : NORMAL0;
};
struct WaterMotionVertexOut {
    float4 position : SV_Position;
    float4 current_clip : TEXCOORD0;
    float4 previous_clip : TEXCOORD1;
};
WaterMotionVertexOut vice_water_motion_vs(WaterMotionVertexIn input) {
    WaterMotionVertexOut output;
    output.current_clip = mul(current_clip_from_camera, float4(input.current_camera_position, 1.0));
    output.previous_clip = mul(previous_clip_from_camera, float4(input.previous_camera_position, 1.0));
    output.position = output.current_clip;
    output.position.z -= 1.1920928955e-7 * output.position.w;
    return output;
}
float4 vice_water_motion_fs(WaterMotionVertexOut input) : SV_Target0 {
    float current_w = abs(input.current_clip.w) > 0.000001
        ? input.current_clip.w : (input.current_clip.w < 0.0 ? -0.000001 : 0.000001);
    float previous_w = abs(input.previous_clip.w) > 0.000001
        ? input.previous_clip.w : (input.previous_clip.w < 0.0 ? -0.000001 : 0.000001);
    float2 current_ndc = input.current_clip.xy / current_w;
    float2 previous_ndc = input.previous_clip.xy / previous_w;
    float2 velocity = (current_ndc - previous_ndc) * float2(0.5, -0.5);
    return float4(velocity, input.previous_clip.w, 1.0);
}
)";

constexpr std::string_view water_motion_metal_source = R"(
#include <metal_stdlib>
using namespace metal;
struct WaterMotionFrame {
    float4x4 current_clip_from_camera;
    float4x4 previous_clip_from_camera;
};
struct WaterMotionVertexIn {
    float3 current_camera_position [[attribute(11)]];
    float3 previous_camera_position [[attribute(12)]];
};
struct WaterMotionVertexOut {
    float4 position [[position]];
    float4 current_clip;
    float4 previous_clip;
};
vertex WaterMotionVertexOut vice_water_motion_vs(
    WaterMotionVertexIn input [[stage_in]],
    constant WaterMotionFrame& frame [[buffer(1)]]
) {
    WaterMotionVertexOut output;
    output.current_clip = frame.current_clip_from_camera * float4(input.current_camera_position, 1.0f);
    output.previous_clip = frame.previous_clip_from_camera * float4(input.previous_camera_position, 1.0f);
    output.position = output.current_clip;
    output.position.z -= 1.1920928955e-7f * output.position.w;
    return output;
}
fragment float4 vice_water_motion_fs(WaterMotionVertexOut input [[stage_in]]) {
    const float current_w = abs(input.current_clip.w) > 0.000001f
        ? input.current_clip.w : (input.current_clip.w < 0.0f ? -0.000001f : 0.000001f);
    const float previous_w = abs(input.previous_clip.w) > 0.000001f
        ? input.previous_clip.w : (input.previous_clip.w < 0.0f ? -0.000001f : 0.000001f);
    const float2 current_ndc = input.current_clip.xy / current_w;
    const float2 previous_ndc = input.previous_clip.xy / previous_w;
    const float2 velocity = (current_ndc - previous_ndc) * float2(0.5f, -0.5f);
    return float4(velocity, input.previous_clip.w, 1.0f);
}
)";

[[nodiscard]] bool finite_vec3(const math::Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] math::Vec3 rotate_vector(
    const math::Mat4& rotation,
    const math::Vec3 value
) noexcept {
    return {
        rotation(0U, 0U) * value.x + rotation(0U, 1U) * value.y + rotation(0U, 2U) * value.z,
        rotation(1U, 0U) * value.x + rotation(1U, 1U) * value.y + rotation(1U, 2U) * value.z,
        rotation(2U, 0U) * value.x + rotation(2U, 1U) * value.y + rotation(2U, 2U) * value.z,
    };
}

[[nodiscard]] bool valid_rotation_matrix(const math::Mat4& matrix) noexcept {
    const std::array rows{
        math::Vec3{matrix(0U, 0U), matrix(0U, 1U), matrix(0U, 2U)},
        math::Vec3{matrix(1U, 0U), matrix(1U, 1U), matrix(1U, 2U)},
        math::Vec3{matrix(2U, 0U), matrix(2U, 1U), matrix(2U, 2U)},
    };
    for (const auto& row : rows) {
        if (std::abs(math::dot(row, row) - 1.0F) > 0.02F) return false;
    }
    return std::abs(math::dot(rows[0], rows[1])) < 0.02F &&
        std::abs(math::dot(rows[0], rows[2])) < 0.02F &&
        std::abs(math::dot(rows[1], rows[2])) < 0.02F;
}

[[nodiscard]] bool valid_render_desc(const RuntimeWaterSurfaceRenderDesc& desc) noexcept {
    const auto finite_matrix = [](const math::Mat4& matrix) {
        return std::ranges::all_of(matrix.values, [](const float value) {
            return std::isfinite(value);
        });
    };
    return finite_matrix(desc.clip_from_camera) &&
        finite_matrix(desc.world_to_camera_rotation) &&
        valid_rotation_matrix(desc.world_to_camera_rotation) &&
        std::isfinite(desc.camera_position.x) &&
        std::isfinite(desc.camera_position.y) &&
        std::isfinite(desc.camera_position.z) &&
        std::isfinite(desc.patch_origin.x) &&
        std::isfinite(desc.patch_origin.y) &&
        std::isfinite(desc.patch_origin.z) &&
        std::isfinite(desc.width_m) && desc.width_m >= 1.0F && desc.width_m <= 2'000'000.0F &&
        std::isfinite(desc.depth_m) && desc.depth_m >= 1.0F && desc.depth_m <= 2'000'000.0F &&
        runtime_water_surface_settings_valid(desc.waves) &&
        finite_vec3(desc.material.deep_color) && finite_vec3(desc.material.shallow_color) &&
        finite_vec3(desc.material.foam_color) && finite_vec3(desc.material.sun_direction_world) &&
        finite_vec3(desc.material.sun_color) && finite_vec3(desc.material.sky_irradiance) &&
        std::isfinite(desc.material.sun_intensity) && desc.material.sun_intensity >= 0.0F &&
        desc.material.sun_intensity <= 100.0F &&
        std::isfinite(desc.material.roughness) && desc.material.roughness >= 0.025F &&
        desc.material.roughness <= 0.85F &&
        std::isfinite(desc.material.opacity) && desc.material.opacity >= 0.0F &&
        desc.material.opacity <= 1.0F;
}

} // namespace

render::VertexBufferLayoutDesc runtime_water_surface_vertex_layout() noexcept {
    static constexpr std::array attributes{
        render::VertexAttributeDesc{
            .semantic = "POSITION", .semantic_index = 0U, .shader_location = 0U,
            .format = render::VertexFormat::float32x3, .offset = 0U,
        },
        render::VertexAttributeDesc{
            .semantic = "NORMAL", .semantic_index = 0U, .shader_location = 1U,
            .format = render::VertexFormat::float32x3, .offset = 12U,
        },
        render::VertexAttributeDesc{
            .semantic = "TEXCOORD", .semantic_index = 0U, .shader_location = 2U,
            .format = render::VertexFormat::float32x2, .offset = 24U,
        },
    };
    return render::VertexBufferLayoutDesc{
        .stride = static_cast<std::uint32_t>(sizeof(WaterGpuVertex)),
        .step_mode = render::VertexStepMode::per_vertex,
        .step_rate = 1U,
        .attributes = attributes,
    };
}

render::VertexBufferLayoutDesc runtime_water_surface_motion_vertex_layout() noexcept {
    static constexpr std::array attributes{
        render::VertexAttributeDesc{
            .semantic = "POSITION", .semantic_index = 0U, .shader_location = 0U,
            .format = render::VertexFormat::float32x3, .offset = 0U,
        },
        render::VertexAttributeDesc{
            .semantic = "NORMAL", .semantic_index = 0U, .shader_location = 1U,
            .format = render::VertexFormat::float32x3, .offset = 12U,
        },
    };
    return render::VertexBufferLayoutDesc{
        .stride = static_cast<std::uint32_t>(sizeof(WaterMotionGpuVertex)),
        .step_mode = render::VertexStepMode::per_vertex,
        .step_rate = 1U,
        .attributes = attributes,
    };
}

class RuntimeWaterSurfaceRenderer::Impl final {
public:
    explicit Impl(const std::uint32_t requested_resolution) : resolution{requested_resolution} {
        config_valid = resolution >= minimum_grid_resolution &&
            resolution <= maximum_grid_resolution;
        if (config_valid) {
            const std::uint64_t side = static_cast<std::uint64_t>(resolution) + 1U;
            const std::uint64_t vertex_count = side * side;
            const std::uint64_t index_count =
                static_cast<std::uint64_t>(resolution) * resolution * 6U;
            config_valid = vertex_count <= std::numeric_limits<std::uint32_t>::max() &&
                index_count <= std::numeric_limits<std::uint32_t>::max() &&
                vertex_count <= std::numeric_limits<std::uint64_t>::max() / sizeof(WaterGpuVertex);
            maximum_vertices = static_cast<std::uint32_t>(vertex_count);
            maximum_indices = static_cast<std::uint32_t>(index_count);
        }
    }

    std::uint32_t resolution = 64U;
    std::uint32_t maximum_vertices = 0U;
    std::uint32_t maximum_indices = 0U;
    bool config_valid = false;
    render::Device* device = nullptr;
    std::unique_ptr<render::ShaderModule> vertex_shader;
    std::unique_ptr<render::ShaderModule> fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> pipeline;
    std::unique_ptr<render::Buffer> index_buffer;
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> vertex_buffers{};
    std::unique_ptr<render::Buffer> frame_constants;
    std::unique_ptr<render::ShaderModule> motion_vertex_shader;
    std::unique_ptr<render::ShaderModule> motion_fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> motion_pipeline;
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> motion_vertex_buffers{};
    std::unique_ptr<render::Buffer> motion_frame_constants;
};

RuntimeWaterSurfaceRenderer::RuntimeWaterSurfaceRenderer(const std::uint32_t grid_resolution)
    : impl_{std::make_unique<Impl>(grid_resolution)} {}

RuntimeWaterSurfaceRenderer::~RuntimeWaterSurfaceRenderer() = default;
RuntimeWaterSurfaceRenderer::RuntimeWaterSurfaceRenderer(RuntimeWaterSurfaceRenderer&&) noexcept = default;
RuntimeWaterSurfaceRenderer& RuntimeWaterSurfaceRenderer::operator=(RuntimeWaterSurfaceRenderer&&) noexcept = default;

bool RuntimeWaterSurfaceRenderer::valid() const noexcept {
    return impl_ != nullptr && impl_->config_valid;
}

std::uint32_t RuntimeWaterSurfaceRenderer::grid_resolution() const noexcept {
    return impl_ != nullptr ? impl_->resolution : 0U;
}

bool RuntimeWaterSurfaceRenderer::initialize(
    render::Device& device,
    const render::TextureFormat color_format,
    std::string* const diagnostics
) {
    const auto fail = [&](const std::string_view message) {
        if (diagnostics != nullptr) *diagnostics = message;
        return false;
    };
    if (!valid() || color_format == render::TextureFormat::undefined ||
        color_format == render::TextureFormat::depth32_float) {
        return fail("Invalid water renderer settings or HDR color format.");
    }
    if (impl_->device != nullptr && impl_->device != &device) {
        return fail("Water renderer cannot migrate live resources between Devices.");
    }
    if (impl_->pipeline != nullptr) {
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    const bool metal = device.backend() == render::Backend::metal;
    const auto language = metal
        ? render::ShaderSourceLanguage::metal
        : render::ShaderSourceLanguage::hlsl;

    render::ShaderModuleDesc vertex_desc;
    vertex_desc.stage = render::ShaderStage::vertex;
    vertex_desc.language = language;
    vertex_desc.source = metal ? water_metal_source : water_hlsl_source;
    vertex_desc.resources = water_shader_resources;
    vertex_desc.entry_point = "vice_water_vs";
    vertex_desc.debug_name = "VICE water surface vertex";
    render::ShaderModuleDesc fragment_desc = vertex_desc;
    fragment_desc.stage = render::ShaderStage::fragment;
    fragment_desc.entry_point = "vice_water_fs";
    fragment_desc.debug_name = "VICE water surface fragment";

    auto vertex_shader = device.create_shader_module(vertex_desc);
    auto fragment_shader = device.create_shader_module(fragment_desc);
    if (vertex_shader == nullptr || fragment_shader == nullptr ||
        vertex_shader->stage() != render::ShaderStage::vertex ||
        fragment_shader->stage() != render::ShaderStage::fragment) {
        return fail("Could not create the water surface shader pair.");
    }

    const auto layout = runtime_water_surface_vertex_layout();
    const std::array layouts{layout};
    render::GraphicsPipelineDesc pipeline_desc;
    pipeline_desc.vertex_shader = vertex_shader.get();
    pipeline_desc.fragment_shader = fragment_shader.get();
    pipeline_desc.color_format = color_format;
    pipeline_desc.topology = render::PrimitiveTopology::triangle_list;
    pipeline_desc.cull_mode = render::CullMode::none;
    pipeline_desc.blend = render::BlendMode::alpha;
    pipeline_desc.depth.format = render::TextureFormat::depth32_float;
    pipeline_desc.depth.test_enabled = true;
    pipeline_desc.depth.write_enabled = false;
    pipeline_desc.depth.compare = render::CompareOp::less_equal;
    pipeline_desc.vertex_buffers = layouts;
    pipeline_desc.debug_name = "VICE water surface HDR pipeline";
    auto pipeline = device.create_graphics_pipeline(pipeline_desc);
    if (pipeline == nullptr) {
        return fail("Could not create the water surface HDR pipeline.");
    }

    render::ShaderModuleDesc motion_vertex_desc;
    motion_vertex_desc.stage = render::ShaderStage::vertex;
    motion_vertex_desc.language = language;
    motion_vertex_desc.source = metal ? water_motion_metal_source : water_motion_hlsl_source;
    motion_vertex_desc.resources = water_motion_shader_resources;
    motion_vertex_desc.entry_point = "vice_water_motion_vs";
    motion_vertex_desc.debug_name = "VICE water motion vertex";
    render::ShaderModuleDesc motion_fragment_desc = motion_vertex_desc;
    motion_fragment_desc.stage = render::ShaderStage::fragment;
    motion_fragment_desc.entry_point = "vice_water_motion_fs";
    motion_fragment_desc.debug_name = "VICE water motion fragment";
    auto motion_vertex_shader = device.create_shader_module(motion_vertex_desc);
    auto motion_fragment_shader = device.create_shader_module(motion_fragment_desc);
    if (motion_vertex_shader == nullptr || motion_fragment_shader == nullptr ||
        motion_vertex_shader->stage() != render::ShaderStage::vertex ||
        motion_fragment_shader->stage() != render::ShaderStage::fragment) {
        return fail("Could not create the water motion shader pair.");
    }

    const auto motion_layout = runtime_water_surface_motion_vertex_layout();
    const std::array motion_layouts{motion_layout};
    render::GraphicsPipelineDesc motion_pipeline_desc = pipeline_desc;
    motion_pipeline_desc.vertex_shader = motion_vertex_shader.get();
    motion_pipeline_desc.fragment_shader = motion_fragment_shader.get();
    motion_pipeline_desc.color_format = render::TextureFormat::rgba16_float;
    motion_pipeline_desc.blend = render::BlendMode::opaque;
    motion_pipeline_desc.depth.write_enabled = false;
    motion_pipeline_desc.vertex_buffers = motion_layouts;
    motion_pipeline_desc.debug_name = "VICE water motion-vector pipeline";
    auto motion_pipeline = device.create_graphics_pipeline(motion_pipeline_desc);
    if (motion_pipeline == nullptr) {
        return fail("Could not create the water motion-vector pipeline.");
    }

    const render::BufferDesc vertex_desc_buffer{
        .size = static_cast<std::uint64_t>(impl_->maximum_vertices) * sizeof(WaterGpuVertex),
        .usage = render::BufferUsage::vertex,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE water surface dynamic vertices",
    };
    if (!render::is_valid(vertex_desc_buffer)) {
        return fail("Water surface vertex buffer descriptor is invalid.");
    }
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> vertex_buffers{};
    for (auto& buffer : vertex_buffers) {
        buffer = device.create_buffer(vertex_desc_buffer);
        if (buffer == nullptr) {
            return fail("Could not allocate a frame-local water surface vertex buffer.");
        }
    }

    const render::BufferDesc motion_vertex_desc_buffer{
        .size = static_cast<std::uint64_t>(impl_->maximum_vertices) * sizeof(WaterMotionGpuVertex),
        .usage = render::BufferUsage::vertex,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE water temporal motion vertices",
    };
    if (!render::is_valid(motion_vertex_desc_buffer)) {
        return fail("Water surface motion vertex buffer descriptor is invalid.");
    }
    std::array<std::unique_ptr<render::Buffer>, render::max_frames_in_flight> motion_vertex_buffers{};
    for (auto& buffer : motion_vertex_buffers) {
        buffer = device.create_buffer(motion_vertex_desc_buffer);
        if (buffer == nullptr) return fail("Could not allocate a frame-local water motion vertex buffer.");
    }

    std::vector<std::uint32_t> indices;
    indices.reserve(impl_->maximum_indices);
    const std::uint32_t side = impl_->resolution + 1U;
    for (std::uint32_t z = 0U; z < impl_->resolution; ++z) {
        for (std::uint32_t x = 0U; x < impl_->resolution; ++x) {
            const std::uint32_t a = z * side + x;
            const std::uint32_t b = a + 1U;
            const std::uint32_t c = a + side;
            const std::uint32_t d = c + 1U;
            indices.insert(indices.end(), {a, c, b, b, c, d});
        }
    }

    const render::BufferDesc index_desc{
        .size = static_cast<std::uint64_t>(indices.size()) * sizeof(std::uint32_t),
        .usage = render::BufferUsage::index,
        .memory = render::MemoryLocation::cpu_to_gpu,
        .debug_name = "VICE water surface grid indices",
    };
    auto index_buffer = device.create_buffer(index_desc);
    if (!render::is_valid(index_desc) || index_buffer == nullptr ||
        !index_buffer->write(0U, std::as_bytes(std::span<const std::uint32_t>{indices}))) {
        return fail("Could not allocate or upload the water surface index buffer.");
    }
    auto constants = render::create_frame_buffered_uniform(
        device, sizeof(WaterFrameConstants), "VICE water surface frame constants"
    );
    if (constants == nullptr) {
        return fail("Could not allocate water surface frame constants.");
    }
    auto motion_constants = render::create_frame_buffered_uniform(
        device, sizeof(WaterMotionFrameConstants), "VICE water motion frame constants"
    );
    if (motion_constants == nullptr) {
        return fail("Could not allocate water motion frame constants.");
    }

    impl_->device = &device;
    impl_->vertex_shader = std::move(vertex_shader);
    impl_->fragment_shader = std::move(fragment_shader);
    impl_->pipeline = std::move(pipeline);
    impl_->index_buffer = std::move(index_buffer);
    impl_->vertex_buffers = std::move(vertex_buffers);
    impl_->frame_constants = std::move(constants);
    impl_->motion_vertex_shader = std::move(motion_vertex_shader);
    impl_->motion_fragment_shader = std::move(motion_fragment_shader);
    impl_->motion_pipeline = std::move(motion_pipeline);
    impl_->motion_vertex_buffers = std::move(motion_vertex_buffers);
    impl_->motion_frame_constants = std::move(motion_constants);
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

RuntimeWaterSurfaceRenderResult RuntimeWaterSurfaceRenderer::draw(
    render::CommandList& commands,
    const RuntimeRealityMatrixFrame& reality,
    const RuntimeWaterSurfaceRenderDesc& desc
) {
    RuntimeWaterSurfaceRenderResult result;
    const auto fail = [&](const std::string_view message) {
        result.diagnostics = message;
        return result;
    };
    if (!valid() || impl_->device == nullptr || impl_->pipeline == nullptr ||
        impl_->index_buffer == nullptr || impl_->frame_constants == nullptr) {
        return fail("Water surface renderer is not initialized.");
    }
    if (!reality.valid || !std::isfinite(reality.unix_seconds) ||
        !valid_render_desc(desc)) {
        return fail("Invalid Reality Matrix frame or water surface render description.");
    }
    const std::uint32_t slot = render::frame_upload_slot();
    if (slot >= render::max_frames_in_flight || impl_->vertex_buffers[slot] == nullptr) {
        return fail("Water surface upload slot is outside the frame-buffered resource ring.");
    }

    const std::uint32_t side = impl_->resolution + 1U;
    std::vector<WaterGpuVertex> vertices;
    vertices.reserve(impl_->maximum_vertices);
    for (std::uint32_t z = 0U; z < side; ++z) {
        const double v = static_cast<double>(z) / static_cast<double>(impl_->resolution) - 0.5;
        for (std::uint32_t x = 0U; x < side; ++x) {
            const double u = static_cast<double>(x) / static_cast<double>(impl_->resolution) - 0.5;
            const double world_x = desc.patch_origin.x + u * static_cast<double>(desc.width_m);
            const double world_z = desc.patch_origin.z + v * static_cast<double>(desc.depth_m);
            const auto surface = evaluate_runtime_water_surface(
                reality, desc.waves, world_x, world_z
            );
            const double displaced_world_x =
                world_x + static_cast<double>(surface.displacement_x_m);
            const double displaced_world_z =
                world_z + static_cast<double>(surface.displacement_z_m);
            const double world_y = desc.patch_origin.y + static_cast<double>(surface.height_m);
            const math::Vec3 relative_world{
                static_cast<float>(displaced_world_x - desc.camera_position.x),
                static_cast<float>(world_y - desc.camera_position.y),
                static_cast<float>(displaced_world_z - desc.camera_position.z),
            };
            const math::Vec3 camera_position = rotate_vector(
                desc.world_to_camera_rotation, relative_world
            );
            const math::Vec3 camera_normal = math::normalize(rotate_vector(
                desc.world_to_camera_rotation,
                {surface.normal_x, surface.normal_y, surface.normal_z}
            ));
            if (!finite_vec3(camera_position) || !finite_vec3(camera_normal) ||
                !std::isfinite(surface.foam_potential)) {
                return fail("Water surface evaluation produced a non-finite vertex.");
            }
            vertices.push_back(WaterGpuVertex{
                .camera_position = {camera_position.x, camera_position.y, camera_position.z},
                .camera_normal = {camera_normal.x, camera_normal.y, camera_normal.z},
                .surface_data = {
                    std::clamp(surface.foam_potential, 0.0F, 1.0F),
                    std::clamp(surface.normal_y, 0.0F, 1.0F),
                },
            });
        }
    }

    WaterFrameConstants constants{};
    constants.clip_from_camera = desc.clip_from_camera;
    const auto copy_color = [](float (&destination)[4], const math::Vec3 color, const float alpha) {
        destination[0] = std::max(color.x, 0.0F);
        destination[1] = std::max(color.y, 0.0F);
        destination[2] = std::max(color.z, 0.0F);
        destination[3] = alpha;
    };
    copy_color(constants.shallow_color, desc.material.shallow_color, 1.0F);
    copy_color(constants.deep_color, desc.material.deep_color, 1.0F);
    copy_color(constants.foam_color, desc.material.foam_color, 1.0F);
    const math::Vec3 camera_sun_direction = math::normalize(
        rotate_vector(desc.world_to_camera_rotation, desc.material.sun_direction_world)
    );
    constants.sun_direction_intensity[0] = camera_sun_direction.x;
    constants.sun_direction_intensity[1] = camera_sun_direction.y;
    constants.sun_direction_intensity[2] = camera_sun_direction.z;
    constants.sun_direction_intensity[3] = desc.material.sun_intensity;
    copy_color(constants.sun_color_roughness, desc.material.sun_color, desc.material.roughness);
    copy_color(constants.sky_irradiance_opacity, desc.material.sky_irradiance, desc.material.opacity);

    if (!impl_->vertex_buffers[slot]->write(
            0U, std::as_bytes(std::span<const WaterGpuVertex>{vertices})
        ) ||
        !impl_->frame_constants->write(
            0U, std::as_bytes(std::span<const WaterFrameConstants>{&constants, 1U})
        ) ||
        !commands.set_graphics_pipeline(*impl_->pipeline) ||
        !commands.set_graphics_constant_buffer(
            water_frame_binding, *impl_->frame_constants, 0U, sizeof(WaterFrameConstants)
        ) ||
        !commands.set_vertex_buffer_resolved(0U, *impl_->vertex_buffers[slot]) ||
        !commands.set_index_buffer_resolved(*impl_->index_buffer, render::IndexFormat::uint32) ||
        !commands.draw_indexed(impl_->maximum_indices)) {
        return fail("Could not upload water vertices/constants or encode the water surface draw.");
    }

    result.drawn = true;
    result.vertices = impl_->maximum_vertices;
    result.triangles = impl_->maximum_indices / 3U;
    return result;
}

 
RuntimeWaterSurfaceRenderResult RuntimeWaterSurfaceRenderer::draw_motion_vectors(
    render::CommandList& commands,
    const RuntimeRealityMatrixFrame& current_reality,
    const RuntimeRealityMatrixFrame& previous_reality,
    const RuntimeWaterSurfaceRenderDesc& current_desc,
    const RuntimeWaterSurfaceRenderDesc& previous_desc,
    const bool history_valid
) {
    RuntimeWaterSurfaceRenderResult result;
    const auto fail = [&](const std::string_view message) {
        result.diagnostics = message;
        return result;
    };
    if (!valid() || impl_->device == nullptr || impl_->motion_pipeline == nullptr ||
        impl_->index_buffer == nullptr || impl_->motion_frame_constants == nullptr) {
        return fail("Water motion renderer is not initialized.");
    }
    if (!current_reality.valid || !std::isfinite(current_reality.unix_seconds) ||
        !valid_render_desc(current_desc) ||
        (history_valid && (!previous_reality.valid ||
            !std::isfinite(previous_reality.unix_seconds) || !valid_render_desc(previous_desc)))) {
        return fail("Invalid current/previous Reality Matrix frame or water motion description.");
    }
    const RuntimeRealityMatrixFrame& prior_reality = history_valid
        ? previous_reality : current_reality;
    const RuntimeWaterSurfaceRenderDesc& prior_desc = history_valid
        ? previous_desc : current_desc;

    const std::uint32_t slot = render::frame_upload_slot();
    if (slot >= render::max_frames_in_flight || impl_->motion_vertex_buffers[slot] == nullptr) {
        return fail("Water motion upload slot is outside the frame-buffered resource ring.");
    }
    const std::uint32_t side = impl_->resolution + 1U;
    std::vector<WaterMotionGpuVertex> vertices;
    vertices.reserve(impl_->maximum_vertices);
    for (std::uint32_t z = 0U; z < side; ++z) {
        const double v = static_cast<double>(z) /
            static_cast<double>(impl_->resolution) - 0.5;
        for (std::uint32_t x = 0U; x < side; ++x) {
            const double u = static_cast<double>(x) /
                static_cast<double>(impl_->resolution) - 0.5;
            const double current_world_x =
                current_desc.patch_origin.x + u * static_cast<double>(current_desc.width_m);
            const double current_world_z =
                current_desc.patch_origin.z + v * static_cast<double>(current_desc.depth_m);
            const double prior_world_x =
                prior_desc.patch_origin.x + u * static_cast<double>(prior_desc.width_m);
            const double prior_world_z =
                prior_desc.patch_origin.z + v * static_cast<double>(prior_desc.depth_m);
            const auto current_surface = evaluate_runtime_water_surface(
                current_reality, current_desc.waves, current_world_x, current_world_z
            );
            const auto prior_surface = evaluate_runtime_water_surface(
                prior_reality, prior_desc.waves, prior_world_x, prior_world_z
            );
            const math::Vec3 current_relative_world{
                static_cast<float>(
                    current_world_x + static_cast<double>(current_surface.displacement_x_m) -
                    current_desc.camera_position.x
                ),
                static_cast<float>(
                    current_desc.patch_origin.y + static_cast<double>(current_surface.height_m) -
                    current_desc.camera_position.y
                ),
                static_cast<float>(
                    current_world_z + static_cast<double>(current_surface.displacement_z_m) -
                    current_desc.camera_position.z
                ),
            };
            const math::Vec3 prior_relative_world{
                static_cast<float>(
                    prior_world_x + static_cast<double>(prior_surface.displacement_x_m) -
                    prior_desc.camera_position.x
                ),
                static_cast<float>(
                    prior_desc.patch_origin.y + static_cast<double>(prior_surface.height_m) -
                    prior_desc.camera_position.y
                ),
                static_cast<float>(
                    prior_world_z + static_cast<double>(prior_surface.displacement_z_m) -
                    prior_desc.camera_position.z
                ),
            };
            const math::Vec3 current_camera = rotate_vector(
                current_desc.world_to_camera_rotation, current_relative_world
            );
            const math::Vec3 prior_camera = rotate_vector(
                prior_desc.world_to_camera_rotation, prior_relative_world
            );
            if (!finite_vec3(current_camera) || !finite_vec3(prior_camera)) {
                return fail("Water motion evaluation produced a non-finite vertex.");
            }
            vertices.push_back(WaterMotionGpuVertex{
                .current_camera_position = {
                    current_camera.x, current_camera.y, current_camera.z
                },
                .previous_camera_position = {
                    prior_camera.x, prior_camera.y, prior_camera.z
                },
            });
        }
    }

    const WaterMotionFrameConstants constants{
        .current_clip_from_camera = current_desc.clip_from_camera,
        .previous_clip_from_camera = prior_desc.clip_from_camera,
    };
    if (!impl_->motion_vertex_buffers[slot]->write(
            0U, std::as_bytes(std::span<const WaterMotionGpuVertex>{vertices})
        ) ||
        !impl_->motion_frame_constants->write(
            0U, std::as_bytes(std::span<const WaterMotionFrameConstants>{&constants, 1U})
        ) ||
        !commands.set_graphics_pipeline(*impl_->motion_pipeline) ||
        !commands.set_graphics_constant_buffer(
            water_motion_frame_binding, *impl_->motion_frame_constants,
            0U, sizeof(WaterMotionFrameConstants)
        ) ||
        !commands.set_vertex_buffer_resolved(0U, *impl_->motion_vertex_buffers[slot]) ||
        !commands.set_index_buffer_resolved(*impl_->index_buffer, render::IndexFormat::uint32) ||
        !commands.draw_indexed(impl_->maximum_indices)) {
        return fail("Could not upload water motion geometry/constants or encode the motion draw.");
    }

    result.drawn = true;
    result.vertices = impl_->maximum_vertices;
    result.triangles = impl_->maximum_indices / 3U;
    return result;
}

} // namespace vice::runtime
