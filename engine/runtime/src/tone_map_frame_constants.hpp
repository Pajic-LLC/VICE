#pragma once
#include <vice/render/rhi.hpp>
#include <span>

namespace vice::runtime::detail {

struct ToneMapConstants {
    float exposure = 1.0F;
    float vignette_intensity = 0.12F;
    float vignette_inner = 0.35F;
    float vignette_outer = 1.50F;
    float background_blur_pixels = 0.0F;
    float padding[3]{};
};

// A ring slot owns a fresh uniform allocation. Its contents must be written
// after waiting for that slot and before binding it, every rendered frame.
[[nodiscard]] inline bool upload_tone_map_frame_constants(
    render::Buffer& buffer, const ToneMapConstants& constants
) {
    return buffer.write(0U, std::as_bytes(std::span{&constants, 1}));
}

} // namespace vice::runtime::detail
