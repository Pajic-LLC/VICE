#pragma once

#include <vice/render/dynamic_resolution.hpp>
#include <vice/render/rhi.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace vice::render {

struct UpscalerDesc {
    UpscalerKind kind = UpscalerKind::automatic;
    TextureFormat color_format = TextureFormat::rgba16_float;
    std::uint32_t input_width = 1;
    std::uint32_t input_height = 1;
    std::uint32_t output_width = 1;
    std::uint32_t output_height = 1;
};

struct UpscaleFrame {
    Texture* color = nullptr;
    Texture* depth = nullptr;
    Texture* motion = nullptr;
    Texture* output = nullptr;
    std::uint32_t content_width = 0;
    std::uint32_t content_height = 0;
    float jitter_x = 0.0F;
    float jitter_y = 0.0F;
    bool reset = false;
};

class Upscaler {
public:
    virtual ~Upscaler() = default;

    [[nodiscard]] virtual UpscalerKind kind() const noexcept = 0;
    [[nodiscard]] virtual bool temporal() const noexcept { return false; }
    virtual bool configure(const UpscalerDesc& desc, std::string* diagnostics = nullptr) = 0;
    virtual bool encode(
        CommandList& commands,
        const UpscaleFrame& frame,
        std::string* diagnostics = nullptr
    ) = 0;
};

[[nodiscard]] std::unique_ptr<Upscaler> create_upscaler(
    Device& device,
    UpscalerKind requested = UpscalerKind::automatic
);

[[nodiscard]] UpscalerKind resolve_upscaler_kind(
    UpscalerKind requested,
    const DeviceCapabilities& capabilities
) noexcept;

} // namespace vice::render
