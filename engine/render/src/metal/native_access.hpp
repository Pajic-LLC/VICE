#pragma once

#import <Metal/Metal.h>

#include <vice/render/rhi.hpp>

namespace vice::render::metal_detail {

[[nodiscard]] id<MTLDevice> native_device(Device& device) noexcept;
[[nodiscard]] id<MTLCommandBuffer> native_command_buffer(CommandList& commands) noexcept;
[[nodiscard]] id<MTLTexture> native_texture(Texture& texture) noexcept;
bool end_encoders(CommandList& commands) noexcept;

} // namespace vice::render::metal_detail
