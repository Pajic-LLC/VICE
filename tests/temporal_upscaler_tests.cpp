#include <vice/render/telemetry.hpp>
#include <vice/render/upscaler.hpp>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>

namespace {
using namespace vice::render;

void require(bool ok, const char* message) {
    if (!ok) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}
} // namespace

int main() {
    auto raw = Device::create();
    require(bool(raw), "device unavailable");
    auto device = instrument_device(instrument_device(std::move(raw)));
    require(bool(device) && device->valid(), "instrumented device unavailable");

    require(resolve_upscaler_kind(UpscalerKind::temporal, device->capabilities()) ==
            UpscalerKind::temporal,
        "temporal requests must stay temporal");
    require(resolve_upscaler_kind(UpscalerKind::spatial, device->capabilities()) ==
            UpscalerKind::spatial,
        "spatial requests must stay spatial");
    require(resolve_upscaler_kind(UpscalerKind::automatic, device->capabilities()) ==
            UpscalerKind::spatial,
        "automatic requests must keep the spatial default");
    auto automatic = create_upscaler(*device, UpscalerKind::automatic);
    require(automatic && !automatic->temporal(), "automatic must not select temporal");

    auto spatial = create_upscaler(*device, UpscalerKind::spatial);
    auto temporal = create_upscaler(*device, UpscalerKind::temporal);
    require(spatial && temporal, "spatial and temporal requests must create a scaler");
    require(spatial->kind() != UpscalerKind::temporal, "spatial request selected temporal");

    const char* require_temporal_env = std::getenv("VICE_REQUIRE_TEMPORAL_UPSCALER");
    const bool require_temporal = require_temporal_env != nullptr && require_temporal_env[0] == '1';
    if (!temporal->temporal()) {
        require(temporal->kind() == UpscalerKind::spatial ||
                temporal->kind() == UpscalerKind::bilinear,
            "unavailable temporal scaling must fall back");
        std::cout << "METALFX_TEMPORAL_UNAVAILABLE backend="
                  << static_cast<int>(device->backend()) << " fallback="
                  << upscaler_kind_name(temporal->kind()) << '\n';
        if (require_temporal) return 2;
        return 0;
    }

    require(temporal->kind() == UpscalerKind::temporal, "temporal scaler kind");
    std::cout << "METALFX_TEMPORAL_SUPPORTED backend="
              << static_cast<int>(device->backend()) << " input=64x64 output=96x96\n";
    constexpr std::uint32_t in = 64, out = 96;
    const TextureUsage input_usage = TextureUsage::color_attachment | TextureUsage::sampled;
    auto color = device->create_texture(
        {.width = in, .height = in, .format = TextureFormat::rgba16_float, .usage = input_usage});
    auto depth = device->create_texture({
        .width = in,
        .height = in,
        .format = TextureFormat::depth32_float,
        .usage = TextureUsage::depth_attachment | TextureUsage::sampled,
    });
    auto motion = device->create_texture(
        {.width = in, .height = in, .format = TextureFormat::rgba16_float, .usage = input_usage});
    auto output = device->create_texture({
        .width = out,
        .height = out,
        .format = TextureFormat::rgba16_float,
        .usage = TextureUsage::color_attachment | TextureUsage::sampled | TextureUsage::storage |
            TextureUsage::copy_source,
    });
    require(color && depth && motion && output, "create temporal targets");
    require(temporal->configure({
                .kind = UpscalerKind::temporal,
                .color_format = TextureFormat::rgba16_float,
                .input_width = in,
                .input_height = in,
                .output_width = out,
                .output_height = out,
            }),
        "configure temporal scaler");

    auto submit_frame = [&](const Color clear, const bool reset) {
        auto list = device->create_command_list();
        require(bool(list), "create commands");
        RenderPassDesc color_pass;
        color_pass.clear_color = clear;
        RenderPassDesc motion_pass;
        motion_pass.clear_color = Color{0.0F, 0.0F, 0.0F, 0.0F};
        require(list->begin_render_pass(*color, color_pass) && list->end_render_pass(), "clear color");
        require(list->begin_render_pass(*motion, motion_pass) && list->end_render_pass(),
            "clear motion");
        require(list->begin_depth_render_pass(*depth, 1.0F, true) && list->end_render_pass(),
            "clear depth");
        require(temporal->encode(*list, {
                    .color = color.get(),
                    .depth = depth.get(),
                    .motion = motion.get(),
                    .output = output.get(),
                    .content_width = in,
                    .content_height = in,
                    .jitter_x = reset ? 0.0F : 0.25F,
                    .jitter_y = reset ? 0.0F : -0.25F,
                    .reset = reset,
                }),
            "encode temporal scaler");
        const auto id = device->submit(std::move(list));
        require(id != invalid_submission && device->wait_for_submission(id), "complete temporal");
    };

    submit_frame(Color{1, 0, 0, 1}, true);
    submit_frame(Color{0, 0, 1, 1}, false);

    if (device->backend() == Backend::metal) {
        std::array<std::uint16_t, out * out * 4> pixel{};
        require(output->read_2d(std::as_writable_bytes(std::span{pixel})), "read temporal output");
        for (const std::uint32_t pos : {out + 1, 2 * out - 2, (out / 2) * (out + 1),
                                        (out - 2) * out + 1, (out - 1) * out - 2}) {
            const auto blue = pixel[pos * 4 + 2];
            require(blue >= 0x3800U && blue <= 0x4000U, "expected lit FP16 blue after temporal upscale");
            require((pixel[pos * 4] & 0x7fffU) < 0x2c00U, "expected dark FP16 red after temporal upscale");
        }
    }

    std::cout << "METALFX_TEMPORAL_ENCODED frames=2 format=rgba16_float\n";
    return 0;
}
