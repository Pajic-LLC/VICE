#include <vice/render/upscaler.hpp>

#include <vice/render/constant_ring.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace vice::render {
namespace {

constexpr std::string_view bilinear_hlsl = R"(
cbuffer UpscaleFrame : register(b0) {
    float4 content_scale;
};
Texture2D<float4> source_color : register(t0);
SamplerState source_sampler : register(s0);
struct UpscaleVertexOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};
UpscaleVertexOut vice_upscale_vs(uint vertex_id : SV_VertexID) {
    const float2 uvs[3] = { float2(0.0, 0.0), float2(2.0, 0.0), float2(0.0, 2.0) };
    UpscaleVertexOut output;
    output.uv = uvs[vertex_id];
    output.position = float4(output.uv.x * 2.0 - 1.0, 1.0 - output.uv.y * 2.0, 0.0, 1.0);
    return output;
}
float4 vice_upscale_fs(UpscaleVertexOut input) : SV_Target0 {
    const float2 uv = input.uv * content_scale.xy;
    return source_color.SampleLevel(source_sampler, uv, 0.0);
}
)";

constexpr std::string_view bilinear_metal = R"(
#include <metal_stdlib>
using namespace metal;
struct UpscaleFrame { float4 content_scale; };
struct UpscaleVertexOut { float4 position [[position]]; float2 uv; };
vertex UpscaleVertexOut vice_upscale_vs(uint vertex_id [[vertex_id]]) {
    const float2 uvs[3] = { float2(0.0, 0.0), float2(2.0, 0.0), float2(0.0, 2.0) };
    UpscaleVertexOut output;
    output.uv = uvs[vertex_id];
    output.position = float4(output.uv.x * 2.0 - 1.0, 1.0 - output.uv.y * 2.0, 0.0, 1.0);
    return output;
}
fragment float4 vice_upscale_fs(
    UpscaleVertexOut input [[stage_in]],
    constant UpscaleFrame& frame [[buffer(0)]],
    texture2d<float> source_color [[texture(0)]],
    sampler source_sampler [[sampler(0)]]
) {
    const float2 uv = input.uv * frame.content_scale.xy;
    return source_color.sample(source_sampler, uv, level(0.0));
}
)";

constexpr std::array bilinear_fragment_resources{
    ShaderResourceBindingDesc{
        .register_class = ShaderRegisterClass::constant_buffer,
        .binding = 0,
        .space = 0,
        .count = 1,
    },
    ShaderResourceBindingDesc{
        .register_class = ShaderRegisterClass::shader_resource,
        .binding = 0,
        .space = 0,
        .count = 1,
    },
    ShaderResourceBindingDesc{
        .register_class = ShaderRegisterClass::sampler,
        .binding = 0,
        .space = 0,
        .count = 1,
    },
};

void set_diagnostics(std::string* diagnostics, std::string message) {
    if (diagnostics != nullptr) *diagnostics = std::move(message);
}

class BilinearUpscaler final : public Upscaler {
public:
    explicit BilinearUpscaler(Device& device) : device_{&device} {}

    [[nodiscard]] UpscalerKind kind() const noexcept override { return UpscalerKind::bilinear; }

    bool configure(const UpscalerDesc& desc, std::string* diagnostics) override {
        if (device_ == nullptr || desc.input_width == 0U || desc.input_height == 0U ||
            desc.output_width == 0U || desc.output_height == 0U ||
            desc.color_format == TextureFormat::undefined ||
            desc.color_format == TextureFormat::depth32_float) {
            set_diagnostics(diagnostics, "Bilinear upscaler rejected an invalid description.");
            return false;
        }
        desc_ = desc;
        if (pipeline_ != nullptr && constants_ != nullptr && sampler_ != nullptr) {
            if (diagnostics != nullptr) diagnostics->clear();
            return true;
        }

        const bool metal = device_->backend() == Backend::metal;
        ShaderModuleDesc vertex_desc;
        vertex_desc.stage = ShaderStage::vertex;
        vertex_desc.language = metal ? ShaderSourceLanguage::metal : ShaderSourceLanguage::hlsl;
        vertex_desc.source = metal ? bilinear_metal : bilinear_hlsl;
        vertex_desc.entry_point = "vice_upscale_vs";
        vertex_desc.debug_name = "VICE bilinear upscale vertex";
        vertex_shader_ = device_->create_shader_module(vertex_desc);

        ShaderModuleDesc fragment_desc = vertex_desc;
        fragment_desc.stage = ShaderStage::fragment;
        fragment_desc.resources = bilinear_fragment_resources;
        fragment_desc.entry_point = "vice_upscale_fs";
        fragment_desc.debug_name = "VICE bilinear upscale fragment";
        fragment_shader_ = device_->create_shader_module(fragment_desc);
        if (!vertex_shader_ || !fragment_shader_) {
            set_diagnostics(diagnostics, "Bilinear upscaler could not create shaders.");
            return false;
        }

        GraphicsPipelineDesc pipeline_desc;
        pipeline_desc.vertex_shader = vertex_shader_.get();
        pipeline_desc.fragment_shader = fragment_shader_.get();
        pipeline_desc.color_format = desc.color_format;
        pipeline_desc.cull_mode = CullMode::none;
        pipeline_desc.debug_name = "VICE bilinear upscale pipeline";
        pipeline_ = device_->create_graphics_pipeline(pipeline_desc);
        constants_ = create_frame_buffered_uniform(*device_, sizeof(float) * 4U, "VICE bilinear upscale constants");
        SamplerDesc sampler_desc;
        sampler_desc.min_filter = Filter::linear;
        sampler_desc.mag_filter = Filter::linear;
        sampler_desc.mip_filter = Filter::linear;
        sampler_desc.debug_name = "VICE bilinear upscale sampler";
        sampler_ = device_->create_sampler(sampler_desc);
        if (!pipeline_ || !constants_ || !sampler_) {
            set_diagnostics(diagnostics, "Bilinear upscaler could not create GPU resources.");
            return false;
        }
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

    bool encode(CommandList& commands, const UpscaleFrame& frame, std::string* diagnostics) override {
        if (pipeline_ == nullptr || constants_ == nullptr || sampler_ == nullptr ||
            frame.color == nullptr || frame.output == nullptr) {
            set_diagnostics(diagnostics, "Bilinear upscaler is missing encode inputs.");
            return false;
        }
        const std::uint32_t content_width = frame.content_width == 0U
            ? frame.color->width()
            : std::min(frame.content_width, frame.color->width());
        const std::uint32_t content_height = frame.content_height == 0U
            ? frame.color->height()
            : std::min(frame.content_height, frame.color->height());
        const float constants[4]{
            static_cast<float>(content_width) / static_cast<float>(std::max(1U, frame.color->width())),
            static_cast<float>(content_height) / static_cast<float>(std::max(1U, frame.color->height())),
            0.0F,
            0.0F,
        };
        RenderPassDesc pass;
        pass.clear_color = Color{0.0F, 0.0F, 0.0F, 1.0F};
        pass.debug_name = "VICE bilinear upscale";
        const ShaderBindingKey constant_binding{
            .register_class = ShaderRegisterClass::constant_buffer,
            .binding = 0,
        };
        const ShaderBindingKey texture_binding{
            .register_class = ShaderRegisterClass::shader_resource,
            .binding = 0,
        };
        const ShaderBindingKey sampler_binding{
            .register_class = ShaderRegisterClass::sampler,
            .binding = 0,
        };
        if (!constants_->write(0U, std::as_bytes(std::span{constants})) ||
            !commands.begin_render_pass(*frame.output, pass) ||
            !commands.set_viewport(Viewport{
                .width = static_cast<float>(frame.output->width()),
                .height = static_cast<float>(frame.output->height()),
            }) ||
            !commands.set_scissor_rect(ScissorRect{
                .width = frame.output->width(),
                .height = frame.output->height(),
            }) ||
            !commands.set_graphics_pipeline(*pipeline_) ||
            !commands.set_graphics_constant_buffer(
                constant_binding,
                *constants_,
                0U,
                sizeof(constants)
            ) ||
            !commands.set_graphics_texture(texture_binding, *frame.color) ||
            !commands.set_graphics_sampler(sampler_binding, *sampler_) ||
            !commands.draw(3U) ||
            !commands.end_render_pass()) {
            set_diagnostics(diagnostics, "Bilinear upscaler could not encode the upscale pass.");
            return false;
        }
        if (diagnostics != nullptr) diagnostics->clear();
        return true;
    }

private:
    Device* device_ = nullptr;
    UpscalerDesc desc_{};
    std::unique_ptr<ShaderModule> vertex_shader_;
    std::unique_ptr<ShaderModule> fragment_shader_;
    std::unique_ptr<GraphicsPipeline> pipeline_;
    std::unique_ptr<Buffer> constants_;
    std::unique_ptr<Sampler> sampler_;
};

std::unique_ptr<Upscaler> create_bilinear_upscaler(Device& device) {
    return std::make_unique<BilinearUpscaler>(device);
}

} // namespace

UpscalerKind resolve_upscaler_kind(
    const UpscalerKind requested,
    const DeviceCapabilities& capabilities
) noexcept {
    (void)capabilities;
    if (requested == UpscalerKind::none) return UpscalerKind::none;
    if (requested == UpscalerKind::bilinear) return UpscalerKind::bilinear;
    if (requested == UpscalerKind::temporal) return UpscalerKind::temporal;
    return UpscalerKind::spatial;
}

} // namespace vice::render

#if defined(__APPLE__)
namespace vice::render {
std::unique_ptr<Upscaler> create_metal_spatial_upscaler(Device& device);
std::unique_ptr<Upscaler> create_metal_temporal_upscaler(Device& device);
}
#endif

#if defined(_WIN32)
namespace vice::render {
std::unique_ptr<Upscaler> create_d3d12_spatial_upscaler(Device& device);
}
#endif

namespace vice::render {

std::unique_ptr<Upscaler> Device::create_native_spatial_upscaler() {
#if defined(__APPLE__)
    return create_metal_spatial_upscaler(*this);
#else
    return nullptr;
#endif
}

std::unique_ptr<Upscaler> Device::create_native_temporal_upscaler() {
#if defined(__APPLE__)
    return create_metal_temporal_upscaler(*this);
#else
    return nullptr;
#endif
}

std::unique_ptr<Upscaler> create_upscaler(Device& device, const UpscalerKind requested) {
    const auto resolved = resolve_upscaler_kind(requested, device.capabilities());
    if (resolved == UpscalerKind::none) {
        return nullptr;
    }
    if (resolved == UpscalerKind::temporal) {
        if (auto temporal = device.create_native_temporal_upscaler()) {
            return temporal;
        }
    }
    if (resolved == UpscalerKind::spatial || resolved == UpscalerKind::temporal) {
        if (auto spatial = device.create_native_spatial_upscaler()) {
            return spatial;
        }
    }
    return create_bilinear_upscaler(device);
}

} // namespace vice::render
