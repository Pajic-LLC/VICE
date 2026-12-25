#pragma once
#include <vice/runtime/screen_overlay.hpp>
#include <vice/render/rhi.hpp>
#include <array>
#include <cstddef>
#include <memory>

namespace vice::runtime::detail {
inline constexpr std::string_view overlay_hlsl=R"(
struct OverlayIn {
    float2 ndc : POSITION0;
    float2 local_px : TEXCOORD0;
    float3 shape_px : TEXCOORD1;
    float4 rgba : COLOR0;
};
struct OverlayOut {
    float4 position : SV_Position;
    float2 local_px : TEXCOORD0;
    float3 shape_px : TEXCOORD1;
    float4 rgba : COLOR0;
};
OverlayOut vice_screen_overlay_vs(OverlayIn v) {
    OverlayOut o;
    o.position=float4(v.ndc,0.0,1.0);
    o.local_px=v.local_px;o.shape_px=v.shape_px;o.rgba=v.rgba;
    return o;
}
float4 vice_screen_overlay_fs(OverlayOut v) : SV_Target0 {
    float2 q=abs(v.local_px)-v.shape_px.xy+v.shape_px.z;
    float d=length(max(q,0.0))+min(max(q.x,q.y),0.0)-v.shape_px.z;
    return float4(v.rgba.rgb,v.rgba.a*saturate(0.5-d));
}
)";
inline constexpr std::string_view overlay_metal=R"(
#include <metal_stdlib>
using namespace metal;
struct OverlayIn {
    float2 ndc [[attribute(0)]];
    float2 local_px [[attribute(1)]];
    float3 shape_px [[attribute(2)]];
    float4 rgba [[attribute(3)]];
};
struct OverlayOut {
    float4 position [[position]];
    float2 local_px;
    float3 shape_px;
    float4 rgba;
};
vertex OverlayOut vice_screen_overlay_vs(OverlayIn v [[stage_in]]) {
    OverlayOut o;
    o.position=float4(v.ndc,0.0f,1.0f);
    o.local_px=v.local_px;o.shape_px=v.shape_px;o.rgba=v.rgba;
    return o;
}
fragment float4 vice_screen_overlay_fs(OverlayOut v [[stage_in]]) {
    float2 q=abs(v.local_px)-v.shape_px.xy+v.shape_px.z;
    float d=length(max(q,float2(0.0f)))+min(max(q.x,q.y),0.0f)-v.shape_px.z;
    return float4(v.rgba.rgb,v.rgba.a*saturate(0.5f-d));
}
)";
inline constexpr std::array overlay_attributes{
    render::VertexAttributeDesc{"POSITION",0,0,render::VertexFormat::float32x2,offsetof(OverlayVertex,ndc)},
    render::VertexAttributeDesc{"TEXCOORD",0,1,render::VertexFormat::float32x2,offsetof(OverlayVertex,local_px)},
    render::VertexAttributeDesc{"TEXCOORD",1,2,render::VertexFormat::float32x3,offsetof(OverlayVertex,shape_px)},
    render::VertexAttributeDesc{"COLOR",0,3,render::VertexFormat::float32x4,offsetof(OverlayVertex,rgba)}
};
inline constexpr std::array overlay_layouts{
    render::VertexBufferLayoutDesc{sizeof(OverlayVertex),render::VertexStepMode::per_vertex,1,overlay_attributes}
};

// Reuse one bounded upload and one pipeline. RuntimeSceneRenderer waits for
// each submitted frame before returning, so this upload is not overwritten
// while in flight. No buffer/shader/pipeline is created for an empty batch.
class ScreenOverlayPass final {
public:
    void set(const ScreenOverlay& frame) noexcept {
        pending_=valid_screen_overlay(frame)?frame:ScreenOverlay{};
    }
    [[nodiscard]] bool prepare(render::Device& device,render::TextureFormat format,
        std::uint32_t width,std::uint32_t height) {
        count_=0;
        if (!pending_.count) return true;
        const auto mesh=make_overlay_mesh(pending_,width,height);
        pending_.count=0;
        if (!mesh.count) return true;
        // Same manually display-encoded UNORM presentation target as the
        // tone-map shader. Do not implicitly double-encode an sRGB attachment.
        if (format!=render::TextureFormat::bgra8_unorm &&
            format!=render::TextureFormat::rgba8_unorm) return false;
        if (!pipeline_) {
            const bool metal=device.backend()==render::Backend::metal;
            render::ShaderModuleDesc vs;
            vs.stage=render::ShaderStage::vertex;
            vs.language=metal?render::ShaderSourceLanguage::metal:render::ShaderSourceLanguage::hlsl;
            vs.source=metal?overlay_metal:overlay_hlsl;
            vs.entry_point="vice_screen_overlay_vs";vs.debug_name="VICE screen overlay vertex";
            auto fs=vs;fs.stage=render::ShaderStage::fragment;
            fs.entry_point="vice_screen_overlay_fs";fs.debug_name="VICE screen overlay fragment";
            auto vertex=device.create_shader_module(vs),fragment=device.create_shader_module(fs);
            if (!vertex||!fragment) return false;
            render::GraphicsPipelineDesc desc;
            desc.vertex_shader=vertex.get();desc.fragment_shader=fragment.get();
            desc.color_format=format;desc.cull_mode=render::CullMode::none;
            desc.blend=render::BlendMode::alpha;desc.write_alpha=false;
            desc.vertex_buffers=overlay_layouts;desc.debug_name="VICE screen overlay";
            auto pipeline=device.create_graphics_pipeline(desc);
            auto vertices=device.create_buffer(render::BufferDesc{
                .size=module::screen_overlay_capacity*6*sizeof(OverlayVertex),
                .usage=render::BufferUsage::vertex,.memory=render::MemoryLocation::cpu_to_gpu,
                .debug_name="VICE screen overlay vertices"});
            if (!pipeline||!vertices) return false;
            vertex_=std::move(vertex);fragment_=std::move(fragment);
            pipeline_=std::move(pipeline);vertices_=std::move(vertices);format_=format;
        }
        if (format_!=format || !vertices_->write(0,std::as_bytes(mesh.view()))) return false;
        count_=mesh.count;
        return true;
    }
    [[nodiscard]] bool draw(render::CommandList& list) {
        if (!count_) return true;
        const auto count=count_;
        count_=0;
        return list.set_graphics_pipeline(*pipeline_)&&list.set_vertex_buffer(0,*vertices_)&&list.draw(count);
    }
private:
    ScreenOverlay pending_{};
    std::unique_ptr<render::ShaderModule> vertex_,fragment_;
    std::unique_ptr<render::GraphicsPipeline> pipeline_;
    std::unique_ptr<render::Buffer> vertices_;
    render::TextureFormat format_=render::TextureFormat::undefined;
    std::uint32_t count_=0;
};
} // namespace vice::runtime::detail
