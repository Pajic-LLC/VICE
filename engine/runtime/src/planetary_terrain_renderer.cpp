#include <vice/runtime/planetary_terrain_renderer.hpp>

#include <vice/render/constant_ring.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace vice::runtime {
namespace {

constexpr std::uint64_t constant_stride = 256U;
constexpr render::ShaderBindingKey terrain_frame_binding{
    .register_class = render::ShaderRegisterClass::constant_buffer,
    .binding = 0U,
    .space = 0U,
    .array_element = 0U,
};

inline constexpr std::array terrain_shader_resources{
    render::ShaderResourceBindingDesc{
        .register_class = render::ShaderRegisterClass::constant_buffer,
        .binding = 0U,
        .space = 0U,
        .count = 1U,
        .unbounded = false,
    },
};

struct PlanetaryTerrainFrameConstants {
    math::Mat4 clip_from_body{};
    math::Mat4 camera_from_body{};
    float base_color_roughness[4]{};
    float sun_direction_intensity[4]{};
    float sun_color_ambient[4]{};
};

static_assert(sizeof(math::Mat4) == 64U);
static_assert(sizeof(PlanetaryTerrainFrameConstants) == 176U);
static_assert(sizeof(PlanetaryTerrainFrameConstants) <= constant_stride);

constexpr std::string_view terrain_hlsl_source = R"(
static const float VICE_TERRAIN_PI = 3.14159265358979323846;

cbuffer PlanetaryTerrainFrame : register(b0, space0) {
    float4x4 clip_from_body;
    float4x4 camera_from_body;
    float4 base_color_roughness;
    float4 sun_direction_intensity;
    float4 sun_color_ambient;
};

struct PlanetaryTerrainVertexIn {
    float3 position : POSITION0;
    float3 normal : NORMAL0;
    float2 uv : TEXCOORD0;
};

struct PlanetaryTerrainVertexOut {
    float4 position : SV_Position;
    float3 camera_position : TEXCOORD0;
    float3 camera_normal : TEXCOORD1;
    float2 uv : TEXCOORD2;
};

PlanetaryTerrainVertexOut vice_planetary_terrain_vs(PlanetaryTerrainVertexIn input) {
    PlanetaryTerrainVertexOut output;
    const float4 local_position = float4(input.position, 1.0);
    const float4 camera_position = mul(camera_from_body, local_position);
    output.position = mul(clip_from_body, local_position);
    output.camera_position = camera_position.xyz;
    output.camera_normal = normalize(mul((float3x3)camera_from_body, input.normal));
    output.uv = input.uv;
    return output;
}

float3 vice_terrain_fresnel(float cosine) {
    const float grazing = pow(saturate(1.0 - cosine), 5.0);
    return float3(0.04, 0.04, 0.04) + (1.0 - float3(0.04, 0.04, 0.04)) * grazing;
}

float4 vice_planetary_terrain_fs(PlanetaryTerrainVertexOut input) : SV_Target0 {
    const float3 normal = normalize(input.camera_normal);
    const float3 view_direction = normalize(-input.camera_position);
    const float3 light_direction = normalize(sun_direction_intensity.xyz);
    const float3 half_direction = normalize(view_direction + light_direction);

    const float roughness = clamp(base_color_roughness.w, 0.045, 1.0);
    const float alpha = roughness * roughness;
    const float alpha_squared = alpha * alpha;
    const float n_dot_l = saturate(dot(normal, light_direction));
    const float n_dot_v = max(saturate(dot(normal, view_direction)), 0.001);
    const float n_dot_h = saturate(dot(normal, half_direction));
    const float v_dot_h = saturate(dot(view_direction, half_direction));

    const float denominator = n_dot_h * n_dot_h * (alpha_squared - 1.0) + 1.0;
    const float distribution = alpha_squared /
        max(VICE_TERRAIN_PI * denominator * denominator, 0.0001);
    const float k = (roughness + 1.0) * (roughness + 1.0) * 0.125;
    const float geometry_v = n_dot_v / max(n_dot_v * (1.0 - k) + k, 0.001);
    const float geometry_l = n_dot_l / max(n_dot_l * (1.0 - k) + k, 0.001);
    const float3 fresnel = vice_terrain_fresnel(v_dot_h);
    const float3 specular = distribution * geometry_v * geometry_l * fresnel /
        max(4.0 * n_dot_v * max(n_dot_l, 0.001), 0.001);

    const float3 albedo = max(base_color_roughness.rgb, 0.0);
    const float3 diffuse = (1.0 - fresnel) * albedo / VICE_TERRAIN_PI;
    const float3 direct = (diffuse + specular) * max(sun_color_ambient.rgb, 0.0) *
        max(sun_direction_intensity.w, 0.0) * n_dot_l;
    const float3 ambient = albedo * max(sun_color_ambient.w, 0.0);
    return float4(max(direct + ambient, 0.0), 1.0);
}
)";

constexpr std::string_view terrain_metal_source = R"(
#include <metal_stdlib>
using namespace metal;

constant float VICE_TERRAIN_PI = 3.14159265358979323846f;

struct PlanetaryTerrainFrame {
    float4x4 clip_from_body;
    float4x4 camera_from_body;
    float4 base_color_roughness;
    float4 sun_direction_intensity;
    float4 sun_color_ambient;
};

struct PlanetaryTerrainVertexIn {
    float3 position [[attribute(0)]];
    float3 normal [[attribute(1)]];
    float2 uv [[attribute(2)]];
};

struct PlanetaryTerrainVertexOut {
    float4 position [[position]];
    float3 camera_position;
    float3 camera_normal;
    float2 uv;
};

vertex PlanetaryTerrainVertexOut vice_planetary_terrain_vs(
    PlanetaryTerrainVertexIn input [[stage_in]],
    constant PlanetaryTerrainFrame& frame [[buffer(0)]]
) {
    PlanetaryTerrainVertexOut output;
    const float4 local_position = float4(input.position, 1.0f);
    const float4 camera_position = frame.camera_from_body * local_position;
    output.position = frame.clip_from_body * local_position;
    output.camera_position = camera_position.xyz;
    output.camera_normal = normalize(float3x3(frame.camera_from_body) * input.normal);
    output.uv = input.uv;
    return output;
}

float3 vice_terrain_fresnel(float cosine) {
    const float grazing = pow(clamp(1.0f - cosine, 0.0f, 1.0f), 5.0f);
    return float3(0.04f) + float3(0.96f) * grazing;
}

fragment float4 vice_planetary_terrain_fs(
    PlanetaryTerrainVertexOut input [[stage_in]],
    constant PlanetaryTerrainFrame& frame [[buffer(0)]]
) {
    const float3 normal = normalize(input.camera_normal);
    const float3 view_direction = normalize(-input.camera_position);
    const float3 light_direction = normalize(frame.sun_direction_intensity.xyz);
    const float3 half_direction = normalize(view_direction + light_direction);

    const float roughness = clamp(frame.base_color_roughness.w, 0.045f, 1.0f);
    const float alpha = roughness * roughness;
    const float alpha_squared = alpha * alpha;
    const float n_dot_l = clamp(dot(normal, light_direction), 0.0f, 1.0f);
    const float n_dot_v = max(clamp(dot(normal, view_direction), 0.0f, 1.0f), 0.001f);
    const float n_dot_h = clamp(dot(normal, half_direction), 0.0f, 1.0f);
    const float v_dot_h = clamp(dot(view_direction, half_direction), 0.0f, 1.0f);

    const float denominator = n_dot_h * n_dot_h * (alpha_squared - 1.0f) + 1.0f;
    const float distribution = alpha_squared /
        max(VICE_TERRAIN_PI * denominator * denominator, 0.0001f);
    const float k = (roughness + 1.0f) * (roughness + 1.0f) * 0.125f;
    const float geometry_v = n_dot_v / max(n_dot_v * (1.0f - k) + k, 0.001f);
    const float geometry_l = n_dot_l / max(n_dot_l * (1.0f - k) + k, 0.001f);
    const float3 fresnel = vice_terrain_fresnel(v_dot_h);
    const float3 specular = distribution * geometry_v * geometry_l * fresnel /
        max(4.0f * n_dot_v * max(n_dot_l, 0.001f), 0.001f);

    const float3 albedo = max(frame.base_color_roughness.rgb, float3(0.0f));
    const float3 diffuse = (1.0f - fresnel) * albedo / VICE_TERRAIN_PI;
    const float3 direct = (diffuse + specular) * max(frame.sun_color_ambient.rgb, float3(0.0f)) *
        max(frame.sun_direction_intensity.w, 0.0f) * n_dot_l;
    const float3 ambient = albedo * max(frame.sun_color_ambient.w, 0.0f);
    return float4(max(direct + ambient, float3(0.0f)), 1.0f);
}
)";

void set_diagnostics(std::string* const diagnostics, std::string message) {
    if (diagnostics != nullptr) *diagnostics = std::move(message);
}

[[nodiscard]] bool finite(const math::Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] bool finite(const math::Mat4& value) noexcept {
    return std::all_of(value.values.begin(), value.values.end(),
        [](const float component) { return std::isfinite(component); });
}

[[nodiscard]] bool finite(const world::GlobalPosition value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] bool valid_rotation_matrix(const math::Mat4& value) noexcept {
    constexpr float tolerance = 2.0e-3F;
    if (!finite(value) ||
        std::abs(value(3U, 0U)) > tolerance ||
        std::abs(value(3U, 1U)) > tolerance ||
        std::abs(value(3U, 2U)) > tolerance ||
        std::abs(value(0U, 3U)) > tolerance ||
        std::abs(value(1U, 3U)) > tolerance ||
        std::abs(value(2U, 3U)) > tolerance ||
        std::abs(value(3U, 3U) - 1.0F) > tolerance) {
        return false;
    }
    for (std::size_t left = 0U; left < 3U; ++left) {
        for (std::size_t right = 0U; right < 3U; ++right) {
            float dot = 0.0F;
            for (std::size_t axis = 0U; axis < 3U; ++axis) {
                dot += value(axis, left) * value(axis, right);
            }
            const float expected = left == right ? 1.0F : 0.0F;
            if (std::abs(dot - expected) > tolerance) return false;
        }
    }
    const float determinant =
        value(0U, 0U) * (value(1U, 1U) * value(2U, 2U) - value(1U, 2U) * value(2U, 1U)) -
        value(0U, 1U) * (value(1U, 0U) * value(2U, 2U) - value(1U, 2U) * value(2U, 0U)) +
        value(0U, 2U) * (value(1U, 0U) * value(2U, 1U) - value(1U, 1U) * value(2U, 0U));
    return std::abs(determinant - 1.0F) <= tolerance;
}

[[nodiscard]] std::optional<math::Quat> to_math_quaternion(
    const world::PlanetaryQuaternion value
) noexcept {
    math::Quat result{
        static_cast<float>(value.x),
        static_cast<float>(value.y),
        static_cast<float>(value.z),
        static_cast<float>(value.w),
    };
    if (!std::isfinite(result.x) || !std::isfinite(result.y) ||
        !std::isfinite(result.z) || !std::isfinite(result.w)) {
        return std::nullopt;
    }
    const float length_squared = result.x * result.x + result.y * result.y +
        result.z * result.z + result.w * result.w;
    if (!std::isfinite(length_squared) || length_squared <= 1.0e-8F) {
        return std::nullopt;
    }
    const float inverse_length = 1.0F / std::sqrt(length_squared);
    result.x *= inverse_length;
    result.y *= inverse_length;
    result.z *= inverse_length;
    result.w *= inverse_length;
    return result;
}

[[nodiscard]] bool valid_material(const PlanetaryTerrainMaterial& material) noexcept {
    return finite(material.base_color) &&
        material.base_color.x >= 0.0F && material.base_color.x <= 1.0F &&
        material.base_color.y >= 0.0F && material.base_color.y <= 1.0F &&
        material.base_color.z >= 0.0F && material.base_color.z <= 1.0F &&
        std::isfinite(material.roughness) &&
        material.roughness >= 0.045F && material.roughness <= 1.0F &&
        finite(material.sun_direction_camera) &&
        math::dot(material.sun_direction_camera, material.sun_direction_camera) > 1.0e-8F &&
        std::isfinite(material.sun_intensity) && material.sun_intensity >= 0.0F &&
        finite(material.sun_color) &&
        material.sun_color.x >= 0.0F && material.sun_color.y >= 0.0F &&
        material.sun_color.z >= 0.0F &&
        std::isfinite(material.ambient_intensity) && material.ambient_intensity >= 0.0F;
}

} // namespace

class PlanetaryTerrainRenderer::Impl final {
public:
    explicit Impl(const PlanetaryTerrainRenderSettings requested) : settings{requested} {
        config_valid = settings.maximum_draw_tiles > 0U &&
            settings.maximum_draw_tiles <= 4096U &&
            std::isfinite(settings.maximum_camera_relative_anchor_m) &&
            settings.maximum_camera_relative_anchor_m > 0.0 &&
            static_cast<std::uint64_t>(settings.maximum_draw_tiles) <=
                std::numeric_limits<std::uint64_t>::max() / constant_stride;
    }

    PlanetaryTerrainRenderSettings settings{};
    bool config_valid = false;
    render::Device* device = nullptr;
    std::unique_ptr<render::ShaderModule> vertex_shader;
    std::unique_ptr<render::ShaderModule> fragment_shader;
    std::unique_ptr<render::GraphicsPipeline> pipeline;
    std::unique_ptr<render::Buffer> frame_constants;
};

PlanetaryTerrainRenderer::PlanetaryTerrainRenderer(
    const PlanetaryTerrainRenderSettings settings
) : impl_{std::make_unique<Impl>(settings)} {}

PlanetaryTerrainRenderer::~PlanetaryTerrainRenderer() = default;

bool PlanetaryTerrainRenderer::initialize(
    render::Device& device,
    const render::TextureFormat color_format,
    std::string* const diagnostics
) {
    if (!valid() || color_format == render::TextureFormat::undefined) {
        set_diagnostics(diagnostics, "Invalid planetary terrain renderer settings or color format.");
        return false;
    }
    if (impl_->device != nullptr && impl_->device != &device) {
        set_diagnostics(diagnostics,
            "Planetary terrain renderer cannot migrate live resources between Devices.");
        return false;
    }

    const bool metal = device.backend() == render::Backend::metal;
    const auto language = metal
        ? render::ShaderSourceLanguage::metal
        : render::ShaderSourceLanguage::hlsl;

    render::ShaderModuleDesc vertex_desc;
    vertex_desc.stage = render::ShaderStage::vertex;
    vertex_desc.language = language;
    vertex_desc.source = metal ? terrain_metal_source : terrain_hlsl_source;
    vertex_desc.resources = terrain_shader_resources;
    vertex_desc.entry_point = "vice_planetary_terrain_vs";
    vertex_desc.debug_name = "VICE planetary terrain vertex";

    render::ShaderModuleDesc fragment_desc;
    fragment_desc.stage = render::ShaderStage::fragment;
    fragment_desc.language = language;
    fragment_desc.source = vertex_desc.source;
    fragment_desc.resources = terrain_shader_resources;
    fragment_desc.entry_point = "vice_planetary_terrain_fs";
    fragment_desc.debug_name = "VICE planetary terrain fragment";

    auto vertex_shader = device.create_shader_module(vertex_desc);
    auto fragment_shader = device.create_shader_module(fragment_desc);
    if (vertex_shader == nullptr || fragment_shader == nullptr ||
        vertex_shader->stage() != render::ShaderStage::vertex ||
        fragment_shader->stage() != render::ShaderStage::fragment) {
        set_diagnostics(diagnostics, "Could not create the planetary terrain shader pair.");
        return false;
    }

    const auto vertex_layout = planetary_terrain_vertex_layout();
    const std::array layouts{vertex_layout};
    render::GraphicsPipelineDesc pipeline_desc;
    pipeline_desc.vertex_shader = vertex_shader.get();
    pipeline_desc.fragment_shader = fragment_shader.get();
    pipeline_desc.color_format = color_format;
    pipeline_desc.cull_mode = render::CullMode::none;
    pipeline_desc.depth.format = render::TextureFormat::depth32_float;
    pipeline_desc.depth.test_enabled = true;
    pipeline_desc.depth.write_enabled = true;
    pipeline_desc.depth.compare = render::CompareOp::less_equal;
    pipeline_desc.vertex_buffers = layouts;
    pipeline_desc.debug_name = "VICE planetary terrain HDR pipeline";

    auto pipeline = device.create_graphics_pipeline(pipeline_desc);
    if (pipeline == nullptr) {
        set_diagnostics(diagnostics, "Could not create the planetary terrain HDR pipeline.");
        return false;
    }

    const std::uint64_t constants_size =
        static_cast<std::uint64_t>(impl_->settings.maximum_draw_tiles) * constant_stride;
    auto constants = render::create_frame_buffered_uniform(
        device, constants_size, "VICE planetary terrain draw constants"
    );
    if (constants == nullptr) {
        set_diagnostics(diagnostics, "Could not allocate frame-buffered planetary terrain constants.");
        return false;
    }

    impl_->device = &device;
    impl_->vertex_shader = std::move(vertex_shader);
    impl_->fragment_shader = std::move(fragment_shader);
    impl_->pipeline = std::move(pipeline);
    impl_->frame_constants = std::move(constants);
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool PlanetaryTerrainRenderer::valid() const noexcept {
    return impl_ && impl_->config_valid;
}

PlanetaryTerrainRenderResult PlanetaryTerrainRenderer::draw(
    render::CommandList& commands,
    const PlanetaryTerrainGpuCache& cache,
    const std::span<const world::PlanetaryTerrainTileId> draw_tiles,
    const world::PlanetaryBodyDesc& body,
    const world::PlanetaryBodyPose& pose,
    const PlanetaryTerrainCameraFrame& camera,
    const PlanetaryTerrainMaterial& material
) {
    PlanetaryTerrainRenderResult result;
    if (!valid() || impl_->device == nullptr || impl_->pipeline == nullptr ||
        impl_->frame_constants == nullptr) {
        result.diagnostics = "Planetary terrain renderer is not initialized.";
        return result;
    }
    if (!world::planetary_body_desc_valid(body) ||
        pose.body_id != body.id || pose.center != body.center ||
        !world::planetary_quaternion_valid(pose.body_to_global) ||
        !world::planetary_quaternion_valid(pose.global_to_body) ||
        !(std::isfinite(camera.camera_position.x) &&
          std::isfinite(camera.camera_position.y) &&
          std::isfinite(camera.camera_position.z)) ||
        !finite(camera.clip_from_camera) ||
        !valid_rotation_matrix(camera.world_to_camera_rotation) ||
        !valid_material(material)) {
        result.diagnostics = "Invalid planetary body pose, camera frame or terrain material.";
        return result;
    }
    if (draw_tiles.size() > impl_->settings.maximum_draw_tiles) {
        result.diagnostics = "Planetary terrain draw selection exceeds the per-frame tile budget.";
        return result;
    }
    for (std::size_t index = 0U; index < draw_tiles.size(); ++index) {
        if (!world::planetary_terrain_tile_id_valid(draw_tiles[index]) ||
            draw_tiles[index].body != body.id) {
            result.diagnostics = "Planetary terrain draw selection contains an invalid or foreign tile.";
            return result;
        }
        for (std::size_t previous = 0U; previous < index; ++previous) {
            if (draw_tiles[index] == draw_tiles[previous]) {
                result.diagnostics = "Planetary terrain draw selection contains duplicate tile identities.";
                return result;
            }
        }
    }
    if (draw_tiles.empty()) return result;

    const auto rotation = to_math_quaternion(pose.body_to_global);
    if (!rotation) {
        result.diagnostics = "Planetary body orientation cannot be represented by the terrain renderer.";
        return result;
    }

    if (!cache.uses_device(*impl_->device)) {
        result.diagnostics = "Planetary terrain GPU cache belongs to a different or uninitialized RHI Device.";
        return result;
    }
    const auto resolved = cache.resolve(draw_tiles);
    result.missing_gpu_tiles = draw_tiles.size() - resolved.size();
    if (resolved.empty()) return result;

    struct PreparedDraw {
        const PlanetaryTerrainGpuTile* tile = nullptr;
        PlanetaryTerrainFrameConstants constants{};
    };
    std::vector<PreparedDraw> prepared;
    prepared.reserve(resolved.size());

    const math::Vec3 sun_direction = math::normalize(material.sun_direction_camera);
    const math::Mat4 body_rotation = math::rotation(*rotation);
    for (const PlanetaryTerrainGpuTile* const tile : resolved) {
        if (tile == nullptr || !tile->valid() || tile->tile().body != body.id) {
            result.diagnostics = "Planetary terrain GPU cache returned an invalid or foreign tile.";
            return result;
        }
        const auto anchor_global = world::body_fixed_to_global(
            body, pose, tile->body_fixed_anchor()
        );
        const auto anchor_relative_global = anchor_global
            ? world::to_local_position(*anchor_global, camera.camera_position)
            : std::nullopt;
        if (!anchor_global || !anchor_relative_global) {
            result.diagnostics = "Could not rebase the planetary terrain tile anchor to the camera.";
            return result;
        }

        const world::BodyFixedPosition relative{
            static_cast<double>(anchor_relative_global->x),
            static_cast<double>(anchor_relative_global->y),
            static_cast<double>(anchor_relative_global->z),
        };
        const double anchor_distance = std::hypot(
            std::hypot(relative.x, relative.y), relative.z
        );
        if (!std::isfinite(anchor_distance) ||
            anchor_distance > impl_->settings.maximum_camera_relative_anchor_m) {
            result.diagnostics = "Planetary terrain tile anchor exceeds the camera-relative precision budget.";
            return result;
        }

        const math::Vec3 anchor_world_relative{
            anchor_relative_global->x,
            anchor_relative_global->y,
            anchor_relative_global->z,
        };
        const math::Mat4 camera_from_body = math::multiply(
            camera.world_to_camera_rotation,
            math::multiply(math::translation(anchor_world_relative), body_rotation)
        );
        const math::Mat4 clip_from_body = math::multiply(
            camera.clip_from_camera, camera_from_body
        );
        if (!finite(camera_from_body) || !finite(clip_from_body)) {
            result.diagnostics = "Planetary terrain camera transform overflowed float precision.";
            return result;
        }

        PlanetaryTerrainFrameConstants constants;
        constants.clip_from_body = clip_from_body;
        constants.camera_from_body = camera_from_body;
        constants.base_color_roughness[0] = material.base_color.x;
        constants.base_color_roughness[1] = material.base_color.y;
        constants.base_color_roughness[2] = material.base_color.z;
        constants.base_color_roughness[3] = material.roughness;
        constants.sun_direction_intensity[0] = sun_direction.x;
        constants.sun_direction_intensity[1] = sun_direction.y;
        constants.sun_direction_intensity[2] = sun_direction.z;
        constants.sun_direction_intensity[3] = material.sun_intensity;
        constants.sun_color_ambient[0] = material.sun_color.x;
        constants.sun_color_ambient[1] = material.sun_color.y;
        constants.sun_color_ambient[2] = material.sun_color.z;
        constants.sun_color_ambient[3] = material.ambient_intensity;
        prepared.push_back(PreparedDraw{.tile = tile, .constants = constants});
    }

    // Validate every tile and every transform before encoding any draw. A stale
    // tile at the tail of a selection must not leave a partial planetary frame.
    if (!commands.set_graphics_pipeline(*impl_->pipeline)) {
        result.diagnostics = "Could not bind the planetary terrain HDR pipeline.";
        return result;
    }

    for (const auto& draw : prepared) {
        const std::uint64_t constant_offset =
            static_cast<std::uint64_t>(result.drawn_tiles) * constant_stride;
        if (!impl_->frame_constants->write(
                constant_offset,
                std::as_bytes(std::span<const PlanetaryTerrainFrameConstants>{
                    &draw.constants, 1U
                })
            ) ||
            !commands.set_graphics_constant_buffer(
                terrain_frame_binding,
                *impl_->frame_constants,
                constant_offset,
                sizeof(PlanetaryTerrainFrameConstants)
            ) ||
            !draw.tile->draw(commands)) {
            result.diagnostics = "Could not upload tile constants or encode a planetary terrain draw.";
            return result;
        }
        ++result.drawn_tiles;
        result.triangles += draw.tile->index_count() / 3U;
    }

    return result;
}

std::uint32_t PlanetaryTerrainRenderer::maximum_draw_tiles() const noexcept {
    return impl_ ? impl_->settings.maximum_draw_tiles : 0U;
}

} // namespace vice::runtime
