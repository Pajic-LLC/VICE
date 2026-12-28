#include <vice/render/telemetry.hpp>
#include <vice/render/upscaler.hpp>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>

namespace {
using namespace vice::render;
void require(bool ok, const char *message) {
    if (!ok) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

void check_pixels(Device &device, Upscaler &scaler) {
    // Linear HDR, the same color format and public command pathway the player uses.
    constexpr std::uint32_t in = 64, out = 96;
    const TextureUsage input_usage = TextureUsage::color_attachment | TextureUsage::sampled;
    auto source = device.create_texture(
        {.width = in, .height = in, .format = TextureFormat::rgba16_float, .usage = input_usage});
    auto target =
        device.create_texture({.width = out,
                               .height = out,
                               .format = TextureFormat::rgba16_float,
                               .usage = TextureUsage::color_attachment | TextureUsage::sampled |
                                        TextureUsage::storage | TextureUsage::copy_source});
    require(source && target, "create input/output");
    require(scaler.configure({.kind = scaler.kind(),
                              .color_format = TextureFormat::rgba16_float,
                              .input_width = in,
                              .input_height = in,
                              .output_width = out,
                              .output_height = out}),
            "configure scaler");
    for (unsigned selected : {0U, 2U}) {
        auto commands = device.create_command_list();
        require(bool(commands), "create commands");
        RenderPassDesc pass;
        pass.clear_color = (selected == 0U) ? Color{1, 0, 0, 1} : Color{0, 0, 1, 1};
        require(commands->begin_render_pass(*source, pass) && commands->end_render_pass(),
                "clear source");
        require(scaler.encode(*commands, {.color = source.get(),
                                          .output = target.get(),
                                          .content_width = in,
                                          .content_height = in}),
                "encode scaler");
        const auto id = device.submit(std::move(commands));
        require(id != invalid_submission && device.wait_for_submission(id), "complete scale");
        // Direct texture readback is a Metal RHI facility. Check both channels at five
        // locations to catch a blank target, stale prior frame or failed channel copy.
        if (device.backend() == Backend::metal) {
            std::array<std::uint16_t, out * out * 4> pixel{};
            require(target->read_2d(std::as_writable_bytes(std::span{pixel})), "read output");
            for (const std::uint32_t pos : {out + 1, 2 * out - 2, (out / 2) * (out + 1),
                                            (out - 2) * out + 1, (out - 1) * out - 2}) {
                const auto lit = pixel[pos * 4 + selected];
                require(lit >= 0x3800U && lit <= 0x4000U, "expected lit FP16 channel");
                require((pixel[pos * 4 + (2U - selected)] & 0x7fffU) < 0x2c00U,
                        "expected dark FP16 channel");
            }
        }
    }
}
} // namespace

int main() {
    auto raw = Device::create();
    require(bool(raw), "device unavailable");
    auto reference = create_upscaler(*raw, UpscalerKind::automatic);
    require(bool(reference), "raw automatic scaler unavailable");
    const auto expected = reference->kind();
    reference.reset();
    // Compose two ordinary decorators. No raw device handle is exposed to clients.
    auto device = instrument_device(instrument_device(std::move(raw)));
    require(bool(device) && device->valid(), "instrumented device unavailable");
    require(!create_upscaler(*device, UpscalerKind::none), "none must remain disabled");
    auto bilinear = create_upscaler(*device, UpscalerKind::bilinear);
    require(bilinear && bilinear->kind() == UpscalerKind::bilinear, "explicit bilinear changed");
    auto automatic = create_upscaler(*device, UpscalerKind::automatic);
    require(automatic && automatic->kind() == expected,
            "decorated device silently selected a different upscaler");
    auto spatial = create_upscaler(*device, UpscalerKind::spatial);
    require(spatial && spatial->kind() == expected, "decorated spatial request lost backend selection");
    check_pixels(*device, *automatic);
    std::cout << "raw and decorated " << upscaler_kind_name(expected) << "; two HDR frames completed\n";
}
