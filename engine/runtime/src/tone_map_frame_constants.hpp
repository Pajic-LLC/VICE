#pragma once
#include <vice/render/rhi.hpp>
#include <span>

namespace vice::runtime::detail {

struct ToneMapConstants {
    float exposure = 1.0F;
    float vignette_intensity = 0.10F;
    float vignette_inner = 0.35F;
    float vignette_outer = 1.50F;
    float background_blur_pixels = 0.0F;
    float blur_padding[3]{};
    float contrast = 1.06F;
    float saturation = 0.94F;
    float temperature = 0.035F;
    float tint = 0.0F;
    float lift[4]{0.0F, 0.0F, 0.0F, 0.0F};
    float gamma[4]{1.0F, 1.0F, 1.0F, 0.0F};
    float gain[4]{1.0F, 1.0F, 1.0F, 0.0F};
};

// A ring slot owns a fresh uniform allocation. Its contents must be written
// after waiting for that slot and before binding it, every rendered frame.
[[nodiscard]] inline bool upload_tone_map_frame_constants(
    render::Buffer& buffer, const ToneMapConstants& constants
) {
    return buffer.write(0U, std::as_bytes(std::span{&constants, 1}));
}

} // namespace vice::runtime::detail
