#include <vice/render/constant_ring.hpp>
#include <vice/render/dynamic_resolution.hpp>
#include <vice/render/rhi.hpp>
#include <vice/render/upscaler.hpp>
#include <vice/runtime/render_quality.hpp>
#include <vice/runtime/scene.hpp>

#include <cassert>
#include <cmath>
#include <memory>

int main() {
    using namespace vice::render;
    using vice::runtime::RenderQualityTier;
    using vice::runtime::RuntimeSceneRenderer;
    using vice::runtime::apply_render_quality_tier;

    assert(parse_render_scale("0.75") == 0.75F);
    assert(!parse_render_scale("dynamic").has_value());
    assert(!parse_render_scale("1.5").has_value());
    assert(parse_render_scale_mode("dynamic") == RenderScaleMode::dynamic);
    assert(parse_render_scale_mode("0.8") == RenderScaleMode::fixed);
    assert(parse_upscaler_kind("spatial") == UpscalerKind::spatial);
    assert(parse_upscaler_kind("bilinear") == UpscalerKind::bilinear);
    assert(parse_upscaler_kind("temporal") == UpscalerKind::temporal);
    assert(!parse_upscaler_kind("unknown").has_value());
    assert(clamp_render_scale(0.5F, 0.67F, 1.0F) == 0.67F);
    assert(clamp_render_scale(1.2F, 0.67F, 1.0F) == 1.0F);
    assert(scaled_extent(1920U, 0.67F) == 1286U);
    assert(scaled_extent(1080U, 1.0F) == 1080U);

    DeviceCapabilities software_rt{};
    software_rt.ray_tracing = true;
    const auto medium = default_dynamic_resolution_settings(software_rt, false);
    assert(medium.enabled);
    assert(medium.mode == RenderScaleMode::dynamic);
    assert(std::fabs(medium.min_scale - 0.67F) < 0.0001F);
    assert(std::fabs(medium.max_scale - 1.0F) < 0.0001F);

    DeviceCapabilities hardware_rt{};
    hardware_rt.hardware_ray_tracing = true;
    const auto high = default_dynamic_resolution_settings(hardware_rt, true);
    assert(!high.enabled);
    assert(high.mode == RenderScaleMode::fixed);
    assert(std::fabs(high.fixed_scale - 1.0F) < 0.0001F);

    DynamicResolutionController controller;
    controller.configure(medium);
    assert(std::fabs(controller.scale() - 1.0F) < 0.0001F);
    controller.update(1.0F / 30.0F);
    assert(std::fabs(controller.scale() - 1.0F) < 0.0001F);
    controller.update(1.0F / 30.0F);
    assert(controller.scale() < 1.0F);
    const float lowered = controller.scale();
    for (int i = 0; i < 7; ++i) controller.update(1.0F / 90.0F);
    assert(std::fabs(controller.scale() - lowered) < 0.0001F);
    controller.update(1.0F / 90.0F);
    assert(controller.scale() > lowered);
    for (int i = 0; i < 40; ++i) controller.update(1.0F / 30.0F);
    assert(controller.scale() >= medium.min_scale - 0.0001F);
    assert(controller.content_width(1920U) >= scaled_extent(1920U, medium.min_scale));

    DynamicResolutionSettings fixed = medium;
    fixed.mode = RenderScaleMode::fixed;
    fixed.enabled = false;
    fixed.fixed_scale = 0.75F;
    controller.configure(fixed);
    controller.update(1.0F / 20.0F);
    assert(std::fabs(controller.scale() - 0.75F) < 0.0001F);

    auto device = Device::create();
    assert(device != nullptr);
    auto ring = create_frame_buffered_uniform(*device, 256U, "ring-test");
    assert(ring != nullptr);
    set_frame_upload_slot(0U);
    const std::uint32_t first = 11U;
    assert(ring->write(0U, std::as_bytes(std::span{&first, 1})));
    auto* slot0 = &ring->binding_buffer();
    set_frame_upload_slot(1U);
    const std::uint32_t second = 22U;
    assert(ring->write(0U, std::as_bytes(std::span{&second, 1})));
    auto* slot1 = &ring->binding_buffer();
    assert(slot0 != slot1);
    set_frame_upload_slot(0U);
    assert(&ring->binding_buffer() == slot0);
    assert(frame_upload_slot_for_index(4U) == 1U);

    auto upscaler = create_upscaler(*device, UpscalerKind::bilinear);
    assert(upscaler != nullptr);
    assert(upscaler->kind() == UpscalerKind::bilinear);
    UpscalerDesc desc{
        .kind = UpscalerKind::bilinear,
        .color_format = TextureFormat::rgba16_float,
        .input_width = 8U,
        .input_height = 8U,
        .output_width = 16U,
        .output_height = 16U,
    };
    assert(upscaler->configure(desc));
    auto automatic = create_upscaler(*device, UpscalerKind::automatic);
    assert(automatic != nullptr);
    assert(resolve_upscaler_kind(UpscalerKind::temporal, device->capabilities()) ==
        UpscalerKind::temporal);
    assert(resolve_upscaler_kind(UpscalerKind::automatic, device->capabilities()) ==
        UpscalerKind::temporal);
    auto temporal = create_upscaler(*device, UpscalerKind::temporal);
    assert(temporal != nullptr);
    if (device->backend() == Backend::metal && temporal->temporal()) {
        assert(temporal->kind() == UpscalerKind::temporal);
        assert(automatic->temporal());
    } else {
        assert(!temporal->temporal());
        assert(temporal->kind() == UpscalerKind::spatial ||
            temporal->kind() == UpscalerKind::bilinear);
    }

    RuntimeSceneRenderer renderer;
    assert(apply_render_quality_tier(renderer, RenderQualityTier::medium));
    const auto settings = renderer.dynamic_resolution_settings();
    assert(settings.upscaler == UpscalerKind::temporal);
    assert(settings.enabled);

    return 0;
}
