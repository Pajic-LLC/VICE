#import "native_access.hpp"

#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>

#include <vice/render/upscaler.hpp>

#include <algorithm>
#include <memory>
#include <string>

namespace vice::render {
namespace {

void set_diagnostics(std::string* diagnostics, std::string message) {
    if (diagnostics != nullptr) *diagnostics = std::move(message);
}

class MetalSpatialUpscaler final : public Upscaler {
public:
    explicit MetalSpatialUpscaler(Device& device) : device_{&device} {}

    [[nodiscard]] UpscalerKind kind() const noexcept override { return UpscalerKind::spatial; }

    bool configure(const UpscalerDesc& desc, std::string* diagnostics) override {
        if (device_ == nullptr || desc.input_width == 0U || desc.input_height == 0U ||
            desc.output_width == 0U || desc.output_height == 0U) {
            set_diagnostics(diagnostics, "Metal spatial upscaler rejected an invalid description.");
            return false;
        }
        if (scaler_ != nil && desc_.input_width == desc.input_width &&
            desc_.input_height == desc.input_height && desc_.output_width == desc.output_width &&
            desc_.output_height == desc.output_height && desc_.color_format == desc.color_format) {
            desc_ = desc;
            if (diagnostics != nullptr) diagnostics->clear();
            return true;
        }

        id<MTLDevice> metal_device = metal_detail::native_device(*device_);
        if (metal_device == nil) {
            set_diagnostics(diagnostics, "Metal spatial upscaler has no native device.");
            return false;
        }
        if (@available(macOS 13.0, *)) {
            if (![MTLFXSpatialScalerDescriptor supportsDevice:metal_device]) {
                set_diagnostics(diagnostics, "MetalFX spatial scaling is unavailable on this device.");
                return false;
            }
            MTLFXSpatialScalerDescriptor* descriptor = [MTLFXSpatialScalerDescriptor new];
            descriptor.colorTextureFormat = desc.color_format == TextureFormat::rgba16_float
                ? MTLPixelFormatRGBA16Float
                : MTLPixelFormatBGRA8Unorm;
            descriptor.outputTextureFormat = descriptor.colorTextureFormat;
            descriptor.inputWidth = desc.input_width;
            descriptor.inputHeight = desc.input_height;
            descriptor.outputWidth = desc.output_width;
            descriptor.outputHeight = desc.output_height;
            descriptor.colorProcessingMode = desc.color_format == TextureFormat::rgba16_float
                ? MTLFXSpatialScalerColorProcessingModeHDR
                : MTLFXSpatialScalerColorProcessingModePerceptual;
            scaler_ = [descriptor newSpatialScalerWithDevice:metal_device];
            if (scaler_ == nil) {
                set_diagnostics(diagnostics, "MetalFX could not create a spatial scaler.");
                return false;
            }
            desc_ = desc;
            if (diagnostics != nullptr) diagnostics->clear();
            return true;
        }
        set_diagnostics(diagnostics, "MetalFX spatial scaling requires macOS 13.");
        return false;
    }

    bool encode(CommandList& commands, const UpscaleFrame& frame, std::string* diagnostics) override {
        if (scaler_ == nil || frame.color == nullptr || frame.output == nullptr) {
            set_diagnostics(diagnostics, "Metal spatial upscaler is missing encode inputs.");
            return false;
        }
        if (!metal_detail::end_encoders(commands)) {
            set_diagnostics(diagnostics, "Metal spatial upscaler could not end the active encoder.");
            return false;
        }
        id<MTLCommandBuffer> command_buffer = metal_detail::native_command_buffer(commands);
        id<MTLTexture> input = metal_detail::native_texture(*frame.color);
        id<MTLTexture> output = metal_detail::native_texture(*frame.output);
        if (command_buffer == nil || input == nil || output == nil) {
            set_diagnostics(diagnostics, "Metal spatial upscaler could not resolve native resources.");
            return false;
        }
        if (@available(macOS 13.0, *)) {
            const NSUInteger content_width = frame.content_width == 0U
                ? input.width
                : std::min<NSUInteger>(frame.content_width, input.width);
            const NSUInteger content_height = frame.content_height == 0U
                ? input.height
                : std::min<NSUInteger>(frame.content_height, input.height);
            scaler_.colorTexture = input;
            scaler_.outputTexture = output;
            scaler_.inputContentWidth = content_width;
            scaler_.inputContentHeight = content_height;
            [scaler_ encodeToCommandBuffer:command_buffer];
            scaler_.colorTexture = nil;
            scaler_.outputTexture = nil;
            if (diagnostics != nullptr) diagnostics->clear();
            return true;
        }
        set_diagnostics(diagnostics, "MetalFX spatial scaling requires macOS 13.");
        return false;
    }

private:
    Device* device_ = nullptr;
    UpscalerDesc desc_{};
    id<MTLFXSpatialScaler> scaler_ = nil;
};

} // namespace

std::unique_ptr<Upscaler> create_metal_spatial_upscaler(Device& device) {
    id<MTLDevice> metal_device = metal_detail::native_device(device);
    if (metal_device == nil) return nullptr;
    if (@available(macOS 13.0, *)) {
        if (![MTLFXSpatialScalerDescriptor supportsDevice:metal_device]) {
            return nullptr;
        }
        return std::make_unique<MetalSpatialUpscaler>(device);
    }
    return nullptr;
}

} // namespace vice::render
