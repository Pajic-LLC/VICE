#import "compute_pipeline.hpp"
#import "native_access.hpp"
#import "ray_tracing.hpp"
#import "pass_profile.hpp"

#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <dispatch/dispatch.h>

#include <vice/core/log.hpp>
#include <vice/platform/native_window.hpp>
#include <vice/render/pipeline_layout.hpp>
#include <vice/render/rhi.hpp>
#include <vice/render/submission_timings.hpp>
#include <vice/render/texture_startup_memory_ledger.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace vice::render {
namespace {

constexpr NSUInteger metal_shader_converter_argument_buffer_bind_point = 2U;
constexpr NSUInteger metal_shader_converter_vertex_buffer_base = 6U;
constexpr NSUInteger metal_shader_converter_vertex_attribute_base = 11U;
constexpr std::uint64_t metal_descriptor_entry_size = 3U * sizeof(std::uint64_t);
static_assert(sizeof(IndexedIndirectDrawArguments) == sizeof(MTLDrawIndexedPrimitivesIndirectArguments));

struct alignas(std::uint64_t) MetalDescriptorTableEntry {
    std::uint64_t gpu_address = 0;
    std::uint64_t texture_view_id = 0;
    std::uint64_t metadata = 0;
};

static_assert(sizeof(MetalDescriptorTableEntry) == metal_descriptor_entry_size);

[[nodiscard]] NSString* make_label(const std::string_view text) {
    if (text.empty()) {
        return nil;
    }
    return [[NSString alloc] initWithBytes:text.data()
                                    length:text.size()
                                  encoding:NSUTF8StringEncoding];
}

void log_error(const char* prefix, NSError* error) {
    std::string message{prefix};
    if (error != nil && error.localizedDescription != nil) {
        message += " ";
        message += error.localizedDescription.UTF8String;
    }
    core::log(core::LogLevel::error, message);
}

[[nodiscard]] bool texture_needs_store(const TextureUsage usage) noexcept {
    return has_usage(usage, TextureUsage::sampled) ||
        has_usage(usage, TextureUsage::storage) ||
        has_usage(usage, TextureUsage::copy_source);
}

[[nodiscard]] MTLStoreAction texture_store_action(const TextureUsage usage) noexcept {
    return texture_needs_store(usage) ? MTLStoreActionStore : MTLStoreActionDontCare;
}

[[nodiscard]] MTLResourceOptions resource_options(const MemoryLocation memory) noexcept {
    switch (memory) {
    case MemoryLocation::gpu_only:
        return MTLResourceStorageModePrivate;
    case MemoryLocation::cpu_to_gpu:
    case MemoryLocation::gpu_to_cpu:
        return MTLResourceStorageModeShared;
    }
    return MTLResourceStorageModePrivate;
}

[[nodiscard]] MTLPixelFormat pixel_format(const TextureFormat format) noexcept {
    switch (format) {
    case TextureFormat::rgba8_unorm: return MTLPixelFormatRGBA8Unorm;
    case TextureFormat::rgba8_unorm_srgb: return MTLPixelFormatRGBA8Unorm_sRGB;
    case TextureFormat::bgra8_unorm: return MTLPixelFormatBGRA8Unorm;
    case TextureFormat::rgba16_float: return MTLPixelFormatRGBA16Float;
    case TextureFormat::r32_float: return MTLPixelFormatR32Float;
    case TextureFormat::depth32_float: return MTLPixelFormatDepth32Float;
    case TextureFormat::undefined: return MTLPixelFormatInvalid;
    }
    return MTLPixelFormatInvalid;
}

[[nodiscard]] MTLVertexFormat vertex_format(const VertexFormat format) noexcept {
    switch (format) {
    case VertexFormat::float32: return MTLVertexFormatFloat;
    case VertexFormat::float32x2: return MTLVertexFormatFloat2;
    case VertexFormat::float32x3: return MTLVertexFormatFloat3;
    case VertexFormat::float32x4: return MTLVertexFormatFloat4;
    case VertexFormat::float16x2: return MTLVertexFormatHalf2;
    case VertexFormat::float16x4: return MTLVertexFormatHalf4;
    case VertexFormat::uint32: return MTLVertexFormatUInt;
    case VertexFormat::uint32x2: return MTLVertexFormatUInt2;
    case VertexFormat::uint32x3: return MTLVertexFormatUInt3;
    case VertexFormat::uint32x4: return MTLVertexFormatUInt4;
    case VertexFormat::sint32: return MTLVertexFormatInt;
    case VertexFormat::sint32x2: return MTLVertexFormatInt2;
    case VertexFormat::sint32x3: return MTLVertexFormatInt3;
    case VertexFormat::sint32x4: return MTLVertexFormatInt4;
    case VertexFormat::uint8x2: return MTLVertexFormatUChar2;
    case VertexFormat::uint8x4: return MTLVertexFormatUChar4;
    case VertexFormat::sint8x2: return MTLVertexFormatChar2;
    case VertexFormat::sint8x4: return MTLVertexFormatChar4;
    case VertexFormat::unorm8x2: return MTLVertexFormatUChar2Normalized;
    case VertexFormat::unorm8x4: return MTLVertexFormatUChar4Normalized;
    case VertexFormat::snorm8x2: return MTLVertexFormatChar2Normalized;
    case VertexFormat::snorm8x4: return MTLVertexFormatChar4Normalized;
    case VertexFormat::uint16x2: return MTLVertexFormatUShort2;
    case VertexFormat::uint16x4: return MTLVertexFormatUShort4;
    case VertexFormat::sint16x2: return MTLVertexFormatShort2;
    case VertexFormat::sint16x4: return MTLVertexFormatShort4;
    case VertexFormat::unorm16x2: return MTLVertexFormatUShort2Normalized;
    case VertexFormat::unorm16x4: return MTLVertexFormatUShort4Normalized;
    case VertexFormat::snorm16x2: return MTLVertexFormatShort2Normalized;
    case VertexFormat::snorm16x4: return MTLVertexFormatShort4Normalized;
    }
    return MTLVertexFormatInvalid;
}

[[nodiscard]] MTLIndexType index_type(const IndexFormat format) noexcept {
    return format == IndexFormat::uint16 ? MTLIndexTypeUInt16 : MTLIndexTypeUInt32;
}

[[nodiscard]] MTLCompareFunction comparison_func(const CompareOp compare) noexcept {
    switch (compare) {
    case CompareOp::never: return MTLCompareFunctionNever;
    case CompareOp::less: return MTLCompareFunctionLess;
    case CompareOp::less_equal: return MTLCompareFunctionLessEqual;
    case CompareOp::greater: return MTLCompareFunctionGreater;
    case CompareOp::greater_equal: return MTLCompareFunctionGreaterEqual;
    case CompareOp::equal: return MTLCompareFunctionEqual;
    case CompareOp::not_equal: return MTLCompareFunctionNotEqual;
    case CompareOp::always: return MTLCompareFunctionAlways;
    }
    return MTLCompareFunctionAlways;
}

[[nodiscard]] MTLTextureUsage texture_usage(const TextureUsage usage) noexcept {
    MTLTextureUsage result = MTLTextureUsageUnknown;
    if (has_usage(usage, TextureUsage::sampled)) {
        result |= MTLTextureUsageShaderRead;
    }
    if (has_usage(usage, TextureUsage::storage)) {
        result |= MTLTextureUsageShaderWrite;
    }
    if (has_usage(usage, TextureUsage::color_attachment) ||
        has_usage(usage, TextureUsage::depth_attachment)) {
        result |= MTLTextureUsageRenderTarget;
    }
    return result;
}

[[nodiscard]] MTLTextureType texture_type(const TextureDesc& desc) noexcept {
    switch (desc.dimension) {
    case TextureDimension::d1:
        return desc.array_layers > 1 ? MTLTextureType1DArray : MTLTextureType1D;
    case TextureDimension::d2:
        if (desc.sample_count > 1) {
            return MTLTextureType2DMultisample;
        }
        return desc.array_layers > 1 ? MTLTextureType2DArray : MTLTextureType2D;
    case TextureDimension::d3:
        return MTLTextureType3D;
    }
    return MTLTextureType2D;
}

[[nodiscard]] MTLSamplerMinMagFilter min_mag_filter(const Filter filter) noexcept {
    return filter == Filter::nearest ? MTLSamplerMinMagFilterNearest : MTLSamplerMinMagFilterLinear;
}

[[nodiscard]] MTLSamplerMipFilter mip_filter(const Filter filter) noexcept {
    return filter == Filter::nearest ? MTLSamplerMipFilterNearest : MTLSamplerMipFilterLinear;
}

[[nodiscard]] MTLSamplerAddressMode address_mode(const AddressMode mode) noexcept {
    switch (mode) {
    case AddressMode::clamp_to_edge: return MTLSamplerAddressModeClampToEdge;
    case AddressMode::repeat: return MTLSamplerAddressModeRepeat;
    case AddressMode::mirrored_repeat: return MTLSamplerAddressModeMirrorRepeat;
    }
    return MTLSamplerAddressModeClampToEdge;
}

[[nodiscard]] MTLCullMode cull_mode(const CullMode mode) noexcept {
    switch (mode) {
    case CullMode::none: return MTLCullModeNone;
    case CullMode::front: return MTLCullModeFront;
    case CullMode::back: return MTLCullModeBack;
    }
    return MTLCullModeNone;
}

[[nodiscard]] MTLWinding front_winding(const FrontFace face) noexcept {
    return face == FrontFace::counter_clockwise ? MTLWindingCounterClockwise : MTLWindingClockwise;
}

[[nodiscard]] ShaderStageMask stage_mask(const ShaderStage stage) noexcept {
    switch (stage) {
    case ShaderStage::vertex: return ShaderStageMask::vertex;
    case ShaderStage::fragment: return ShaderStageMask::fragment;
    case ShaderStage::compute: return ShaderStageMask::compute;
    }
    return ShaderStageMask::none;
}

[[nodiscard]] bool same_binding(
    const ShaderBindingKey& left,
    const ShaderBindingKey& right
) noexcept {
    return left.register_class == right.register_class &&
        left.binding == right.binding && left.space == right.space &&
        left.array_element == right.array_element;
}

[[nodiscard]] bool same_location_namespace(
    const MetalShaderResourceLocationDesc& location,
    const ShaderResourceBindingDesc& resource
) noexcept {
    return location.register_class == resource.register_class &&
        location.binding == resource.binding && location.space == resource.space;
}

[[nodiscard]] bool validate_metal_shader_layout(
    const std::span<const ShaderResourceBindingDesc> resources,
    const std::span<const MetalShaderResourceLocationDesc> locations,
    std::string& diagnostics
) {
    if (resources.empty()) {
        if (!locations.empty()) {
            diagnostics = "Metal shader locations exist without reflected logical resources.";
            return false;
        }
        return true;
    }
    for (const auto& resource : resources) {
        const auto found = std::find_if(
            locations.begin(),
            locations.end(),
            [&](const MetalShaderResourceLocationDesc& location) {
                return same_location_namespace(location, resource);
            }
        );
        if (found == locations.end()) {
            diagnostics = "Metal shader is missing a converter-reflected resource location.";
            return false;
        }
        if (found->model == MetalShaderResourceBindingModel::descriptor_table) {
            if (found->size != sizeof(std::uint64_t)) {
                diagnostics = "Metal descriptor-table root location must contain one GPU address.";
                return false;
            }
            continue;
        }
        if (resource.unbounded) {
            diagnostics =
                "Metal unbounded ranges require the explicit descriptor-table conversion path.";
            return false;
        }
        const std::uint64_t required =
            static_cast<std::uint64_t>(resource.count) * metal_descriptor_entry_size;
        if (found->size < required) {
            diagnostics = "Metal resource location is too small for the reflected resource array.";
            return false;
        }
    }
    for (std::size_t index = 0; index < locations.size(); ++index) {
        const auto& location = locations[index];
        const auto logical = std::find_if(
            resources.begin(),
            resources.end(),
            [&](const ShaderResourceBindingDesc& resource) {
                return same_location_namespace(location, resource);
            }
        );
        if (logical == resources.end()) {
            diagnostics = "Metal converter location does not match a logical shader resource.";
            return false;
        }
        for (std::size_t other = index + 1U; other < locations.size(); ++other) {
            if (locations[other].register_class == location.register_class &&
                locations[other].binding == location.binding &&
                locations[other].space == location.space) {
                diagnostics = "Metal shader contains duplicate converter resource locations.";
                return false;
            }
        }
    }
    return true;
}

struct MetalVertexStreamInfo {
    std::uint32_t stride = 0;
    VertexStepMode step_mode = VertexStepMode::per_vertex;
    std::uint32_t step_rate = 1;
};

class MetalBuffer final : public Buffer {
public:
    MetalBuffer(const BufferDesc& desc, id<MTLBuffer> buffer)
        : size_{desc.size}, usage_{desc.usage}, memory_{desc.memory}, buffer_{buffer} {}

    [[nodiscard]] std::uint64_t size() const noexcept override { return size_; }
    [[nodiscard]] BufferUsage usage() const noexcept override { return usage_; }
    [[nodiscard]] MemoryLocation memory_location() const noexcept override { return memory_; }

    bool write(const std::uint64_t offset, const std::span<const std::byte> data) override {
        if (memory_ != MemoryLocation::cpu_to_gpu || buffer_ == nil ||
            offset > size_ || data.size() > size_ - offset) {
            return false;
        }
        if (data.empty()) {
            return true;
        }
        auto* destination = static_cast<std::byte*>([buffer_ contents]);
        if (destination == nullptr) {
            return false;
        }
        std::memcpy(destination + static_cast<std::size_t>(offset), data.data(), data.size());
        return true;
    }

    bool read(const std::uint64_t offset, const std::span<std::byte> data) override {
        if (memory_ != MemoryLocation::gpu_to_cpu || buffer_ == nil ||
            offset > size_ || data.size() > size_ - offset) {
            return false;
        }
        if (data.empty()) {
            return true;
        }
        const auto* source = static_cast<const std::byte*>([buffer_ contents]);
        if (source == nullptr) {
            return false;
        }
        std::memcpy(data.data(), source + static_cast<std::size_t>(offset), data.size());
        return true;
    }

    [[nodiscard]] id<MTLBuffer> native() const noexcept { return buffer_; }

private:
    std::uint64_t size_ = 0;
    BufferUsage usage_ = BufferUsage::none;
    MemoryLocation memory_ = MemoryLocation::gpu_only;
    id<MTLBuffer> buffer_ = nil;
};


class MetalAccelerationStructure final : public AccelerationStructure {
public:
    explicit MetalAccelerationStructure(metal::AccelerationStructureResources resources)
        : resources_{std::move(resources)} {}

    [[nodiscard]] AccelerationStructureType type() const noexcept override {
        return resources_.type;
    }
    [[nodiscard]] std::uint64_t size() const noexcept override {
        return resources_.sizes.result_size;
    }
    [[nodiscard]] id<MTLAccelerationStructure> native() const noexcept {
        return resources_.result;
    }
    [[nodiscard]] metal::AccelerationStructureResources& resources() noexcept {
        return resources_;
    }
    [[nodiscard]] const metal::AccelerationStructureResources& resources() const noexcept {
        return resources_;
    }

private:
    metal::AccelerationStructureResources resources_{};
};

[[nodiscard]] metal::BufferBinding resolve_metal_buffer_binding(const Buffer& buffer) noexcept {
    Buffer& binding = const_cast<Buffer&>(buffer).binding_buffer();
    const auto* native = dynamic_cast<const MetalBuffer*>(&binding);
    if (native == nullptr || native->native() == nil || buffer.binding_offset() > binding.size()) {
        return {};
    }
    return metal::BufferBinding{
        .buffer = native->native(),
        .offset = buffer.binding_offset(),
    };
}

[[nodiscard]] id<MTLAccelerationStructure> resolve_metal_acceleration_structure(
    const AccelerationStructure& structure
) noexcept {
    const auto* native = dynamic_cast<const MetalAccelerationStructure*>(&structure);
    return native != nullptr ? native->native() : nil;
}

class MetalTexture final : public Texture {
public:
    MetalTexture(
        const TextureDesc& desc,
        id<MTLDevice> device,
        id<MTLCommandQueue> command_queue,
        id<MTLTexture> texture
    ) : desc_{desc}, device_{device}, command_queue_{command_queue}, texture_{texture} {
        desc_.debug_name = {};
    }

    [[nodiscard]] TextureDimension dimension() const noexcept override { return desc_.dimension; }
    [[nodiscard]] TextureFormat format() const noexcept override { return desc_.format; }
    [[nodiscard]] TextureUsage usage() const noexcept override { return desc_.usage; }
    [[nodiscard]] std::uint32_t width() const noexcept override { return desc_.width; }
    [[nodiscard]] std::uint32_t height() const noexcept override { return desc_.height; }
    [[nodiscard]] std::uint32_t depth() const noexcept override { return desc_.depth; }
    [[nodiscard]] std::uint32_t mip_levels() const noexcept override { return desc_.mip_levels; }

    bool read_2d(const std::span<std::byte> data) override {
        @autoreleasepool {
            if (texture_ == nil || desc_.dimension != TextureDimension::d2 ||
                desc_.array_layers != 1U || desc_.sample_count != 1U ||
                desc_.format == TextureFormat::depth32_float ||
                !has_usage(desc_.usage, TextureUsage::copy_source)) return false;
            const NSUInteger row = static_cast<NSUInteger>(desc_.width) *
                texture_format_bytes_per_pixel(desc_.format);
            if (row == 0U || data.size() != row * desc_.height) return false;
            const NSUInteger pitch = (row + 255U) & ~NSUInteger{255U};
            const NSUInteger size = pitch * desc_.height;
            id<MTLBuffer> buffer = [device_ newBufferWithLength:size options:MTLResourceStorageModeShared];
            id<MTLCommandBuffer> commands = [command_queue_ commandBuffer];
            id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
            if (buffer == nil || blit == nil) return false;
            [blit copyFromTexture:texture_ sourceSlice:0 sourceLevel:0
                     sourceOrigin:MTLOriginMake(0, 0, 0)
                       sourceSize:MTLSizeMake(desc_.width, desc_.height, 1)
                         toBuffer:buffer destinationOffset:0 destinationBytesPerRow:pitch
           destinationBytesPerImage:size];
            [blit endEncoding];
            [commands commit];
            [commands waitUntilCompleted];
            if (commands.status != MTLCommandBufferStatusCompleted) return false;
            const auto* source = static_cast<const std::byte*>(buffer.contents);
            for (NSUInteger y = 0; y < desc_.height; ++y) {
                std::memcpy(data.data() + y * row, source + y * pitch, row);
            }
            return true;
        }
    }

    bool write_2d(
        const std::span<const std::byte> data,
        const std::uint64_t bytes_per_row,
        const std::uint32_t mip_level
    ) override {
        @autoreleasepool {
            if (device_ == nil || command_queue_ == nil || texture_ == nil ||
                desc_.dimension != TextureDimension::d2 || desc_.depth != 1U ||
                desc_.array_layers != 1U || desc_.sample_count != 1U ||
                mip_level >= desc_.mip_levels ||
                !has_usage(desc_.usage, TextureUsage::copy_destination) ||
                desc_.format == TextureFormat::depth32_float) {
                return false;
            }

            const std::uint32_t mip_width = std::max(1U, desc_.width >> mip_level);
            const std::uint32_t mip_height = std::max(1U, desc_.height >> mip_level);
            const std::uint64_t bytes_per_pixel = texture_format_bytes_per_pixel(desc_.format);
            if (bytes_per_pixel == 0U ||
                mip_width > std::numeric_limits<std::uint64_t>::max() / bytes_per_pixel) {
                return false;
            }
            const std::uint64_t minimum_row = static_cast<std::uint64_t>(mip_width) * bytes_per_pixel;
            if (bytes_per_row < minimum_row ||
                mip_height > 0U && bytes_per_row >
                    std::numeric_limits<std::uint64_t>::max() / mip_height) {
                return false;
            }
            const std::uint64_t required_source = bytes_per_row * mip_height;
            if (required_source > data.size()) {
                return false;
            }

            constexpr std::uint64_t row_alignment = 256U;
            if (minimum_row > std::numeric_limits<std::uint64_t>::max() - (row_alignment - 1U)) {
                return false;
            }
            const std::uint64_t staging_row =
                (minimum_row + row_alignment - 1U) / row_alignment * row_alignment;
            if (mip_height > 0U && staging_row >
                std::numeric_limits<std::uint64_t>::max() / mip_height) {
                return false;
            }
            const std::uint64_t staging_size = staging_row * mip_height;
            if (staging_size == 0U || staging_size > std::numeric_limits<NSUInteger>::max()) {
                return false;
            }

            id<MTLBuffer> staging = [device_ newBufferWithLength:static_cast<NSUInteger>(staging_size)
                                                        options:MTLResourceStorageModeShared];
            if (staging == nil || [staging contents] == nullptr) {
                return false;
            }
            if (auto* const observer = ScopedTextureStartupUploadObservation::current_for(
                    static_cast<const Texture*>(this), mip_level)) {
                // Store only a pending padded request; the caller commits it
                // only after this synchronous blit returns success. The
                // whole-device sample is not staging-specific residency.
                observer->note_native_staging_request(staging_size, device_.currentAllocatedSize);
            }
            auto* destination = static_cast<std::byte*>([staging contents]);
            for (std::uint32_t row = 0U; row < mip_height; ++row) {
                std::memcpy(
                    destination + static_cast<std::size_t>(row) * static_cast<std::size_t>(staging_row),
                    data.data() + static_cast<std::size_t>(row) * static_cast<std::size_t>(bytes_per_row),
                    static_cast<std::size_t>(minimum_row)
                );
            }

            id<MTLCommandBuffer> command_buffer = [command_queue_ commandBuffer];
            id<MTLBlitCommandEncoder> blit = [command_buffer blitCommandEncoder];
            if (command_buffer == nil || blit == nil) {
                return false;
            }
            [blit copyFromBuffer:staging
                    sourceOffset:0U
               sourceBytesPerRow:static_cast<NSUInteger>(staging_row)
             sourceBytesPerImage:static_cast<NSUInteger>(staging_size)
                      sourceSize:MTLSizeMake(mip_width, mip_height, 1U)
                       toTexture:texture_
                destinationSlice:0U
                destinationLevel:static_cast<NSUInteger>(mip_level)
               destinationOrigin:MTLOriginMake(0U, 0U, 0U)];
            [blit endEncoding];
            [command_buffer commit];
            [command_buffer waitUntilCompleted];
            return [command_buffer status] == MTLCommandBufferStatusCompleted;
        }
    }

    [[nodiscard]] id<MTLTexture> native() const noexcept { return texture_; }

private:
    TextureDesc desc_{};
    id<MTLDevice> device_ = nil;
    id<MTLCommandQueue> command_queue_ = nil;
    id<MTLTexture> texture_ = nil;
};

class MetalSampler final : public Sampler {
public:
    explicit MetalSampler(id<MTLSamplerState> sampler) : sampler_{sampler} {}
    [[nodiscard]] id<MTLSamplerState> native() const noexcept { return sampler_; }

private:
    id<MTLSamplerState> sampler_ = nil;
};

class MetalShaderModule final : public ShaderModule {
public:
    MetalShaderModule(
        const ShaderStage stage,
        id<MTLLibrary> library,
        id<MTLFunction> function,
        std::vector<ShaderResourceBindingDesc> resources = {},
        std::vector<MetalShaderResourceLocationDesc> locations = {}
    ) : stage_{stage}, library_{library}, function_{function},
        resources_{std::move(resources)}, locations_{std::move(locations)} {}

    [[nodiscard]] ShaderStage stage() const noexcept override { return stage_; }
    [[nodiscard]] std::span<const ShaderResourceBindingDesc> resources() const noexcept override {
        return resources_;
    }
    [[nodiscard]] std::span<const MetalShaderResourceLocationDesc> locations() const noexcept {
        return locations_;
    }
    [[nodiscard]] id<MTLFunction> function() const noexcept { return function_; }

private:
    ShaderStage stage_ = ShaderStage::vertex;
    id<MTLLibrary> library_ = nil;
    id<MTLFunction> function_ = nil;
    std::vector<ShaderResourceBindingDesc> resources_;
    std::vector<MetalShaderResourceLocationDesc> locations_;
};

class MetalGraphicsPipeline final : public GraphicsPipeline {
public:
    MetalGraphicsPipeline(
        id<MTLRenderPipelineState> state,
        id<MTLDepthStencilState> depth_state,
        const PrimitiveTopology topology,
        const CullMode cull,
        const FrontFace front,
        const TextureFormat color_format,
        const DepthStateDesc depth,
        PipelineLayout layout,
        std::vector<MetalShaderResourceLocationDesc> vertex_locations,
        std::vector<MetalShaderResourceLocationDesc> fragment_locations,
        std::vector<MetalVertexStreamInfo> vertex_streams
    ) : state_{state}, depth_state_{depth_state}, topology_{topology}, cull_{cull}, front_{front},
        color_format_{color_format}, depth_{depth}, layout_{std::move(layout)},
        vertex_locations_{std::move(vertex_locations)},
        fragment_locations_{std::move(fragment_locations)},
        vertex_streams_{std::move(vertex_streams)} {}

    [[nodiscard]] PrimitiveTopology topology() const noexcept override { return topology_; }
    [[nodiscard]] id<MTLRenderPipelineState> native() const noexcept { return state_; }
    [[nodiscard]] id<MTLDepthStencilState> depth_state() const noexcept { return depth_state_; }
    [[nodiscard]] CullMode cull() const noexcept { return cull_; }
    [[nodiscard]] FrontFace front() const noexcept { return front_; }
    [[nodiscard]] TextureFormat color_format() const noexcept { return color_format_; }
    [[nodiscard]] const DepthStateDesc& depth() const noexcept { return depth_; }
    [[nodiscard]] const PipelineLayout& layout() const noexcept { return layout_; }
    [[nodiscard]] std::size_t vertex_stream_count() const noexcept { return vertex_streams_.size(); }
    [[nodiscard]] const MetalVertexStreamInfo* vertex_stream(const std::uint32_t slot) const noexcept {
        return slot < vertex_streams_.size() ? &vertex_streams_[slot] : nullptr;
    }

    [[nodiscard]] bool has_binding(
        const ShaderBindingKey& key,
        const ShaderRegisterClass expected_class,
        const ShaderResourceKind expected_kind = ShaderResourceKind::generic
    ) const noexcept {
        if (key.register_class != expected_class) {
            return false;
        }
        const auto found = std::find_if(
            layout_.resources.begin(),
            layout_.resources.end(),
            [&](const PipelineResourceBinding& resource) {
                if (resource.register_class != key.register_class ||
                    resource.binding != key.binding || resource.space != key.space ||
                    resource.kind != expected_kind) {
                    return false;
                }
                return resource.unbounded || key.array_element < resource.count;
            }
        );
        return found != layout_.resources.end();
    }

    [[nodiscard]] std::span<const MetalShaderResourceLocationDesc> locations(
        const ShaderStage stage
    ) const noexcept {
        return stage == ShaderStage::vertex
            ? std::span<const MetalShaderResourceLocationDesc>{vertex_locations_}
            : std::span<const MetalShaderResourceLocationDesc>{fragment_locations_};
    }

private:
    id<MTLRenderPipelineState> state_ = nil;
    id<MTLDepthStencilState> depth_state_ = nil;
    PrimitiveTopology topology_ = PrimitiveTopology::triangle_list;
    CullMode cull_ = CullMode::back;
    FrontFace front_ = FrontFace::counter_clockwise;
    TextureFormat color_format_ = TextureFormat::undefined;
    DepthStateDesc depth_{};
    PipelineLayout layout_;
    std::vector<MetalShaderResourceLocationDesc> vertex_locations_;
    std::vector<MetalShaderResourceLocationDesc> fragment_locations_;
    std::vector<MetalVertexStreamInfo> vertex_streams_;
};

class MetalComputePipeline final : public ComputePipeline {
public:
    MetalComputePipeline(
        id<MTLComputePipelineState> state,
        NSString* label,
        PipelineLayout layout,
        std::vector<MetalShaderResourceLocationDesc> locations,
        const ComputeThreadGroupSize thread_group_size
    ) : state_{state}, label_{label}, layout_{std::move(layout)}, locations_{std::move(locations)},
        thread_group_size_{thread_group_size} {}

    [[nodiscard]] id<MTLComputePipelineState> native() const noexcept { return state_; }
    [[nodiscard]] NSString* label() const noexcept { return label_; }
    [[nodiscard]] const PipelineLayout& layout() const noexcept { return layout_; }
    [[nodiscard]] std::span<const MetalShaderResourceLocationDesc> locations() const noexcept {
        return locations_;
    }
    [[nodiscard]] ComputeThreadGroupSize thread_group_size() const noexcept {
        return thread_group_size_;
    }

    [[nodiscard]] bool has_binding(
        const ShaderBindingKey& key,
        const ShaderRegisterClass expected_class,
        const ShaderResourceKind expected_kind = ShaderResourceKind::generic
    ) const noexcept {
        if (key.register_class != expected_class) {
            return false;
        }
        const auto found = std::find_if(
            layout_.resources.begin(),
            layout_.resources.end(),
            [&](const PipelineResourceBinding& resource) {
                if (resource.register_class != key.register_class ||
                    resource.binding != key.binding || resource.space != key.space ||
                    resource.kind != expected_kind) {
                    return false;
                }
                return resource.unbounded || key.array_element < resource.count;
            }
        );
        return found != layout_.resources.end();
    }

private:
    id<MTLComputePipelineState> state_ = nil;
    NSString* label_ = nil;
    PipelineLayout layout_;
    std::vector<MetalShaderResourceLocationDesc> locations_;
    ComputeThreadGroupSize thread_group_size_{};
};

class MetalSwapchain final : public Swapchain {
public:
    MetalSwapchain(
        platform::Window& window,
        id<MTLDevice> device,
        id<MTLCommandQueue> command_queue
    ) : window_{&window}, device_{device}, command_queue_{command_queue} {
        const auto native = platform::NativeWindowAccess::get(window);
        if (native.system != platform::NativeWindowSystem::cocoa || native.view == nullptr) {
            return;
        }

        view_ = (__bridge NSView*)native.view;
        layer_ = [CAMetalLayer layer];
        [layer_ setDevice:device_];
        [layer_ setPixelFormat:MTLPixelFormatBGRA8Unorm];
        [layer_ setFramebufferOnly:YES];
        [layer_ setOpaque:YES];
        [view_ setWantsLayer:YES];
        [view_ setLayer:layer_];
        valid_ = resize(window.metrics());
    }

    ~MetalSwapchain() override {
        @autoreleasepool {
            if (view_ != nil && [view_ layer] == layer_) {
                [view_ setLayer:nil];
            }
            layer_ = nil;
            view_ = nil;
        }
    }

    [[nodiscard]] bool valid() const noexcept { return valid_; }

    [[nodiscard]] platform::WindowId window_id() const noexcept override {
        return window_ != nullptr ? window_->id() : platform::invalid_window_id;
    }

    [[nodiscard]] TextureFormat color_format() const noexcept override {
        return TextureFormat::bgra8_unorm;
    }

    [[nodiscard]] bool tag_sdr_srgb_presentation() override {
        @autoreleasepool {
            if (layer_ == nil || [layer_ pixelFormat] != MTLPixelFormatBGRA8Unorm) return false;
            CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
            if (srgb == nullptr) return false;
            // Layer metadata tells the compositor what the already-encoded
            // bytes mean; BGRA8Unorm deliberately does not encode them again.
            [layer_ setColorspace:srgb];
            const CGColorSpaceRef configured = [layer_ colorspace];
            const bool tagged = configured != nullptr && CFEqual(configured, srgb);
            CGColorSpaceRelease(srgb);
            return tagged;
        }
    }

    bool resize(const platform::WindowMetrics metrics) override {
        if (layer_ == nil) {
            return false;
        }
        const auto width = std::max<std::uint32_t>(1U, metrics.drawable_width);
        const auto height = std::max<std::uint32_t>(1U, metrics.drawable_height);
        const CGFloat scale = metrics.scale_factor > 0.0F
            ? static_cast<CGFloat>(metrics.scale_factor)
            : 1.0;
        [layer_ setContentsScale:scale];
        [layer_ setDrawableSize:CGSizeMake(
            static_cast<CGFloat>(width),
            static_cast<CGFloat>(height)
        )];
        return true;
    }

    bool clear_and_present(const Color color) override {
        @autoreleasepool {
            if (!valid_ || layer_ == nil || command_queue_ == nil) {
                return false;
            }
            id<CAMetalDrawable> drawable = [layer_ nextDrawable];
            if (drawable == nil) {
                return false;
            }
            id<MTLCommandBuffer> command_buffer = [command_queue_ commandBuffer];
            if (command_buffer == nil) {
                return false;
            }
            MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
            pass.colorAttachments[0].texture = drawable.texture;
            pass.colorAttachments[0].loadAction = MTLLoadActionClear;
            pass.colorAttachments[0].storeAction = MTLStoreActionStore;
            pass.colorAttachments[0].clearColor = MTLClearColorMake(
                color.red, color.green, color.blue, color.alpha
            );
            id<MTLRenderCommandEncoder> encoder = [command_buffer renderCommandEncoderWithDescriptor:pass];
            if (encoder == nil) {
                return false;
            }
            [encoder endEncoding];
            [command_buffer presentDrawable:drawable];
            [command_buffer commit];
            return true;
        }
    }

    [[nodiscard]] id<CAMetalDrawable> acquire_drawable() const {
        return layer_ != nil ? [layer_ nextDrawable] : nil;
    }

private:
    platform::Window* window_ = nullptr;
    id<MTLDevice> device_ = nil;
    id<MTLCommandQueue> command_queue_ = nil;
    NSView* view_ = nil;
    CAMetalLayer* layer_ = nil;
    bool valid_ = false;
};

enum class MetalBoundKind : std::uint8_t {
    constant_buffer,
    read_buffer,
    write_buffer,
    texture,
    storage_texture,
    sampler,
    acceleration_structure,
};

struct MetalBoundResource {
    ShaderBindingKey key{};
    MetalBoundKind kind = MetalBoundKind::read_buffer;
    MetalBuffer* buffer = nullptr;
    MetalTexture* texture = nullptr;
    MetalSampler* sampler = nullptr;
    MetalAccelerationStructure* acceleration_structure = nullptr;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;

    [[nodiscard]] bool references_same_range(const MetalBoundResource& other) const noexcept {
        return kind == other.kind && buffer == other.buffer && texture == other.texture &&
            sampler == other.sampler && acceleration_structure == other.acceleration_structure &&
            offset == other.offset && size == other.size;
    }
};

// The host loop is C++, so native encoding operations own their autorelease
// scopes. Temporary handle returns must not retain completed command resources
// until application exit. Encoders and command-owned arenas retain GPU inputs.
class MetalCommandList final : public CommandList, public RayTracingCommandList {
public:
    MetalCommandList(id<MTLDevice> device, id<MTLCommandBuffer> command_buffer)
        : device_{device}, command_buffer_{command_buffer},
          profile_{device}, retained_argument_buffers_{[[NSMutableArray alloc] init]},
          retained_samplers_{[[NSMutableArray alloc] init]} {}

    ~MetalCommandList() override {
        if (render_encoder_ != nil) {
            [render_encoder_ endEncoding];
        }
    }

    [[nodiscard]] bool valid() const noexcept { return command_buffer_ != nil; }

    bool copy_buffer(
        Buffer& source,
        const std::uint64_t source_offset,
        Buffer& destination,
        const std::uint64_t destination_offset,
        const std::uint64_t size
    ) override {
        @autoreleasepool {
            if (render_encoder_ != nil) {
                return false;
            }
            auto* source_buffer = dynamic_cast<MetalBuffer*>(&source);
            auto* destination_buffer = dynamic_cast<MetalBuffer*>(&destination);
            if (source_buffer == nullptr || destination_buffer == nullptr || command_buffer_ == nil ||
                !has_usage(source.usage(), BufferUsage::copy_source) ||
                !has_usage(destination.usage(), BufferUsage::copy_destination) ||
                source_offset > source.size() || size > source.size() - source_offset ||
                destination_offset > destination.size() || size > destination.size() - destination_offset) {
                return false;
            }
            if (size == 0) {
                return true;
            }
            id<MTLBlitCommandEncoder> encoder = [command_buffer_ blitCommandEncoder];
            if (encoder == nil) {
                return false;
            }
            [encoder copyFromBuffer:source_buffer->native()
                       sourceOffset:static_cast<NSUInteger>(source_offset)
                           toBuffer:destination_buffer->native()
                  destinationOffset:static_cast<NSUInteger>(destination_offset)
                               size:static_cast<NSUInteger>(size)];
            [encoder endEncoding];
            return true;
        }
    }

    bool begin_render_pass(Swapchain& swapchain, const RenderPassDesc& desc) override {
        @autoreleasepool {
            if (render_encoder_ != nil || drawable_ != nil || command_buffer_ == nil) {
                return false;
            }
            auto* metal_swapchain = dynamic_cast<MetalSwapchain*>(&swapchain);
            if (metal_swapchain == nullptr) {
                return false;
            }
            drawable_ = metal_swapchain->acquire_drawable();
            if (drawable_ == nil) {
                return false;
            }

            MetalTexture* depth_texture = nullptr;
            if (desc.depth_attachment != nullptr) {
                depth_texture = dynamic_cast<MetalTexture*>(desc.depth_attachment);
                if (depth_texture == nullptr || depth_texture->native() == nil ||
                    depth_texture->format() != TextureFormat::depth32_float ||
                    !has_usage(depth_texture->usage(), TextureUsage::depth_attachment) ||
                    depth_texture->width() != drawable_.texture.width ||
                    depth_texture->height() != drawable_.texture.height) {
                    return false;
        }
        }

        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = drawable_.texture;
        pass.colorAttachments[0].loadAction = desc.clear_color_attachment
            ? MTLLoadActionClear
            : MTLLoadActionLoad;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(
            desc.clear_color.red,
            desc.clear_color.green,
            desc.clear_color.blue,
            desc.clear_color.alpha
        );
        if (depth_texture != nullptr) {
            pass.depthAttachment.texture = depth_texture->native();
            pass.depthAttachment.loadAction = desc.clear_depth_attachment
                ? MTLLoadActionClear
                : MTLLoadActionLoad;
            pass.depthAttachment.storeAction = texture_store_action(depth_texture->usage());
            pass.depthAttachment.clearDepth = desc.clear_depth;
        }

        NSString* label = make_label(desc.debug_name) ?: @"VICE presentation";
        profile_.begin_render(pass, label);
        render_encoder_ = [command_buffer_ renderCommandEncoderWithDescriptor:pass];
        render_encoder_.label = label;
        active_swapchain_ = metal_swapchain;
        active_color_texture_ = nullptr;
        active_depth_texture_ = depth_texture;
        reset_mesh_state();
        active_pipeline_ = nullptr;
        bound_resources_.clear();
        pipeline_bound_ = false;
        return render_encoder_ != nil;
            }
    }

    bool begin_render_pass(Texture& color_attachment, const RenderPassDesc& desc) override {
        @autoreleasepool {
            if (render_encoder_ != nil || drawable_ != nil || command_buffer_ == nil ||
                desc.clear_depth < 0.0F || desc.clear_depth > 1.0F) {
                return false;
            }
            auto* color_texture = dynamic_cast<MetalTexture*>(&color_attachment);
            if (color_texture == nullptr || color_texture->native() == nil ||
                color_texture->format() == TextureFormat::depth32_float ||
                color_texture->dimension() != TextureDimension::d2 ||
                !has_usage(color_texture->usage(), TextureUsage::color_attachment)) {
                return false;
            }

            MetalTexture* depth_texture = nullptr;
            if (desc.depth_attachment != nullptr) {
                depth_texture = dynamic_cast<MetalTexture*>(desc.depth_attachment);
                if (depth_texture == nullptr || depth_texture->native() == nil ||
                    depth_texture->format() != TextureFormat::depth32_float ||
                    !has_usage(depth_texture->usage(), TextureUsage::depth_attachment) ||
                    depth_texture->width() != color_texture->width() ||
                    depth_texture->height() != color_texture->height()) {
                    return false;
        }
        }

        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = color_texture->native();
        pass.colorAttachments[0].loadAction = desc.clear_color_attachment
            ? MTLLoadActionClear
            : MTLLoadActionLoad;
        pass.colorAttachments[0].storeAction = texture_store_action(color_texture->usage());
        pass.colorAttachments[0].clearColor = MTLClearColorMake(
            desc.clear_color.red,
            desc.clear_color.green,
            desc.clear_color.blue,
            desc.clear_color.alpha
        );
        if (depth_texture != nullptr) {
            pass.depthAttachment.texture = depth_texture->native();
            pass.depthAttachment.loadAction = desc.clear_depth_attachment
                ? MTLLoadActionClear
                : MTLLoadActionLoad;
            pass.depthAttachment.storeAction = texture_store_action(depth_texture->usage());
            pass.depthAttachment.clearDepth = desc.clear_depth;
        }

        NSString* label = make_label(desc.debug_name) ?: color_texture->native().label;
        profile_.begin_render(pass, label);
        render_encoder_ = [command_buffer_ renderCommandEncoderWithDescriptor:pass];
        render_encoder_.label = label;
        if (render_encoder_ == nil) {
            return false;
        }
        const MTLViewport viewport{
            0.0,
            0.0,
            static_cast<double>(color_texture->width()),
            static_cast<double>(color_texture->height()),
            0.0,
            1.0,
        };
        const MTLScissorRect scissor{
            0U,
            0U,
            static_cast<NSUInteger>(color_texture->width()),
            static_cast<NSUInteger>(color_texture->height()),
        };
        [render_encoder_ setViewport:viewport];
        [render_encoder_ setScissorRect:scissor];
        active_swapchain_ = nullptr;
        active_color_texture_ = color_texture;
        active_depth_texture_ = depth_texture;
        reset_mesh_state();
        active_pipeline_ = nullptr;
        bound_resources_.clear();
        pipeline_bound_ = false;
        return true;
            }
    }

    bool begin_depth_render_pass(
        Texture& depth_attachment,
        const float clear_depth,
        const bool clear_depth_attachment
    ) override {
        @autoreleasepool {
            if (render_encoder_ != nil || drawable_ != nil || command_buffer_ == nil ||
                clear_depth < 0.0F || clear_depth > 1.0F) {
                return false;
            }
            auto* depth_texture = dynamic_cast<MetalTexture*>(&depth_attachment);
            if (depth_texture == nullptr || depth_texture->native() == nil ||
                depth_texture->format() != TextureFormat::depth32_float ||
                !has_usage(depth_texture->usage(), TextureUsage::depth_attachment)) {
                return false;
            }

            MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
            pass.depthAttachment.texture = depth_texture->native();
            pass.depthAttachment.loadAction = clear_depth_attachment
                ? MTLLoadActionClear
                : MTLLoadActionLoad;
            pass.depthAttachment.storeAction = texture_store_action(depth_texture->usage());
            pass.depthAttachment.clearDepth = clear_depth;
            NSString* label = depth_texture->native().label;
            profile_.begin_render(pass, label);
            render_encoder_ = [command_buffer_ renderCommandEncoderWithDescriptor:pass];
            render_encoder_.label = label;
            active_swapchain_ = nullptr;
            active_color_texture_ = nullptr;
            active_depth_texture_ = depth_texture;
            reset_mesh_state();
            active_pipeline_ = nullptr;
            bound_resources_.clear();
            pipeline_bound_ = false;
            return render_encoder_ != nil;
        }
    }

    bool set_viewport(const Viewport& viewport) override {
        if (render_encoder_ == nil || !is_valid(viewport)) {
            return false;
        }
        const MTLViewport native{
            static_cast<double>(viewport.x),
            static_cast<double>(viewport.y),
            static_cast<double>(viewport.width),
            static_cast<double>(viewport.height),
            static_cast<double>(viewport.min_depth),
            static_cast<double>(viewport.max_depth),
        };
        [render_encoder_ setViewport:native];
        return true;
    }

    bool set_scissor_rect(const ScissorRect& scissor) override {
        if (render_encoder_ == nil || !is_valid(scissor) || scissor.x < 0 || scissor.y < 0) {
            return false;
        }
        const std::uint64_t right =
            static_cast<std::uint64_t>(scissor.x) + static_cast<std::uint64_t>(scissor.width);
        const std::uint64_t bottom =
            static_cast<std::uint64_t>(scissor.y) + static_cast<std::uint64_t>(scissor.height);
        if (right > std::numeric_limits<NSUInteger>::max() ||
            bottom > std::numeric_limits<NSUInteger>::max()) {
            return false;
        }
        const MTLScissorRect native{
            static_cast<NSUInteger>(scissor.x),
            static_cast<NSUInteger>(scissor.y),
            static_cast<NSUInteger>(scissor.width),
            static_cast<NSUInteger>(scissor.height),
        };
        [render_encoder_ setScissorRect:native];
        return true;
    }

    bool set_graphics_pipeline(GraphicsPipeline& pipeline) override {
        @autoreleasepool {
            if (render_encoder_ == nil) {
                return false;
            }
            auto* metal_pipeline = dynamic_cast<MetalGraphicsPipeline*>(&pipeline);
            if (metal_pipeline == nullptr || metal_pipeline->native() == nil) {
                return false;
            }
            const TextureFormat active_color_format = active_color_texture_ != nullptr
                ? active_color_texture_->format()
                : (active_swapchain_ != nullptr
                    ? active_swapchain_->color_format()
                    : TextureFormat::undefined);
            if (metal_pipeline->color_format() != active_color_format) {
                return false;
            }
            const auto& depth = metal_pipeline->depth();
            if (depth.format != TextureFormat::undefined &&
                (active_depth_texture_ == nullptr || active_depth_texture_->format() != depth.format)) {
                return false;
            }
            [render_encoder_ setRenderPipelineState:metal_pipeline->native()];
            if (metal_pipeline->depth_state() != nil) {
                [render_encoder_ setDepthStencilState:metal_pipeline->depth_state()];
            }
            [render_encoder_ setCullMode:cull_mode(metal_pipeline->cull())];
            [render_encoder_ setFrontFacingWinding:front_winding(metal_pipeline->front())];
            active_pipeline_ = metal_pipeline;
            bound_resources_.clear();
            reset_mesh_state();
            pipeline_bound_ = true;
            return true;
        }
    }

    bool set_vertex_buffer(
        const std::uint32_t slot,
        Buffer& buffer,
        const std::uint64_t offset
    ) override {
        @autoreleasepool {
            auto* metal_buffer = dynamic_cast<MetalBuffer*>(&buffer);
            if (render_encoder_ == nil || !pipeline_bound_ || active_pipeline_ == nullptr ||
                metal_buffer == nullptr || !has_usage(buffer.usage(), BufferUsage::vertex) ||
                offset > buffer.size()) {
                return false;
            }
            const MetalVertexStreamInfo* stream = active_pipeline_->vertex_stream(slot);
            if (stream == nullptr || stream->stride == 0U) {
                return false;
            }
            const std::uint64_t remaining = buffer.size() - offset;
            if (remaining < stream->stride ||
                metal_shader_converter_vertex_buffer_base + slot >= 31U) {
                return false;
            }
            [render_encoder_ setVertexBuffer:metal_buffer->native()
                                      offset:static_cast<NSUInteger>(offset)
                                     atIndex:metal_shader_converter_vertex_buffer_base + slot];
            vertex_buffers_bound_[slot] = true;
            vertex_capacities_[slot] = remaining / stream->stride;
            return true;
        }
    }

    bool set_index_buffer(
        Buffer& buffer,
        const IndexFormat format,
        const std::uint64_t offset
    ) override {
        auto* metal_buffer = dynamic_cast<MetalBuffer*>(&buffer);
        const std::uint32_t element_size = index_format_size(format);
        if (render_encoder_ == nil || !pipeline_bound_ || metal_buffer == nullptr ||
            !has_usage(buffer.usage(), BufferUsage::index) || element_size == 0U ||
            offset > buffer.size() || offset % element_size != 0U) {
            return false;
        }
        const std::uint64_t remaining = buffer.size() - offset;
        if (remaining < element_size) {
            return false;
        }
        index_buffer_ = metal_buffer;
        index_format_ = format;
        index_offset_ = offset;
        index_capacity_ = remaining / element_size;
        index_buffer_bound_ = true;
        return true;
    }

    bool set_graphics_constant_buffer(
        const ShaderBindingKey& binding,
        Buffer& buffer,
        const std::uint64_t offset,
        const std::uint64_t size
    ) override {
        Buffer& resolved = buffer.binding_buffer();
        const std::uint64_t resolved_offset = buffer.binding_offset() + offset;
        auto* metal_buffer = dynamic_cast<MetalBuffer*>(&resolved);
        if (!binding_allowed(binding, ShaderRegisterClass::constant_buffer) ||
            metal_buffer == nullptr || !has_usage(resolved.usage(), BufferUsage::uniform) ||
            offset > buffer.size() || (size != 0U && size > buffer.size() - offset) ||
            resolved_offset > resolved.size()) {
            return false;
        }
        const std::uint64_t resolved_size = size == 0U ? buffer.size() - offset : size;
        if (resolved_size == 0U || resolved_size > resolved.size() - resolved_offset) {
            return false;
        }
        upsert_bound(MetalBoundResource{
            .key = binding,
            .kind = MetalBoundKind::constant_buffer,
            .buffer = metal_buffer,
            .offset = resolved_offset,
            .size = resolved_size,
        });
        return true;
    }

    bool set_graphics_buffer(
        const ShaderBindingKey& binding,
        Buffer& buffer,
        const BufferViewDesc& view
    ) override {
        auto* metal_buffer = dynamic_cast<MetalBuffer*>(&buffer);
        std::uint64_t offset = 0;
        std::uint64_t size = 0;
        if (!binding_allowed(binding, ShaderRegisterClass::shader_resource) ||
            metal_buffer == nullptr || !has_usage(buffer.usage(), BufferUsage::storage) ||
            !resolve_buffer_view(buffer, view, offset, size)) {
            return false;
        }
        upsert_bound(MetalBoundResource{
            .key = binding,
            .kind = MetalBoundKind::read_buffer,
            .buffer = metal_buffer,
            .offset = offset,
            .size = size,
        });
        return true;
    }

    bool set_graphics_storage_buffer(
        const ShaderBindingKey& binding,
        Buffer& buffer,
        const BufferViewDesc& view
    ) override {
        auto* metal_buffer = dynamic_cast<MetalBuffer*>(&buffer);
        std::uint64_t offset = 0;
        std::uint64_t size = 0;
        if (!binding_allowed(binding, ShaderRegisterClass::unordered_access) ||
            metal_buffer == nullptr || !has_usage(buffer.usage(), BufferUsage::storage) ||
            !resolve_buffer_view(buffer, view, offset, size)) {
            return false;
        }
        upsert_bound(MetalBoundResource{
            .key = binding,
            .kind = MetalBoundKind::write_buffer,
            .buffer = metal_buffer,
            .offset = offset,
            .size = size,
        });
        return true;
    }

    bool set_graphics_texture(const ShaderBindingKey& binding, Texture& texture) override {
        auto* metal_texture = dynamic_cast<MetalTexture*>(&texture);
        if (!binding_allowed(binding, ShaderRegisterClass::shader_resource) ||
            metal_texture == nullptr || !has_usage(texture.usage(), TextureUsage::sampled)) {
            return false;
        }
        upsert_bound(MetalBoundResource{
            .key = binding,
            .kind = MetalBoundKind::texture,
            .texture = metal_texture,
        });
        return true;
    }

    bool set_graphics_storage_texture(
        const ShaderBindingKey& binding,
        Texture& texture
    ) override {
        auto* metal_texture = dynamic_cast<MetalTexture*>(&texture);
        if (!binding_allowed(binding, ShaderRegisterClass::unordered_access) ||
            metal_texture == nullptr || !has_usage(texture.usage(), TextureUsage::storage)) {
            return false;
        }
        upsert_bound(MetalBoundResource{
            .key = binding,
            .kind = MetalBoundKind::storage_texture,
            .texture = metal_texture,
        });
        return true;
    }

    bool set_graphics_sampler(const ShaderBindingKey& binding, Sampler& sampler) override {
        auto* metal_sampler = dynamic_cast<MetalSampler*>(&sampler);
        if (!binding_allowed(binding, ShaderRegisterClass::sampler) || metal_sampler == nullptr) {
            return false;
        }
        upsert_bound(MetalBoundResource{
            .key = binding,
            .kind = MetalBoundKind::sampler,
            .sampler = metal_sampler,
        });
        return true;
    }

    bool set_compute_pipeline(ComputePipeline& pipeline) override {
        if (!valid() || render_encoder_ != nil) {
            return false;
        }
        auto* metal_pipeline = dynamic_cast<MetalComputePipeline*>(&pipeline);
        if (metal_pipeline == nullptr || metal_pipeline->native() == nil) {
            return false;
        }
        active_compute_pipeline_ = metal_pipeline;
        bound_compute_resources_.clear();
        compute_pipeline_bound_ = true;
        return true;
    }

    bool set_compute_constant_buffer(
        const ShaderBindingKey& binding,
        Buffer& buffer,
        const std::uint64_t offset,
        const std::uint64_t size
    ) override {
        Buffer& resolved = buffer.binding_buffer();
        const std::uint64_t resolved_offset = buffer.binding_offset() + offset;
        auto* metal_buffer = dynamic_cast<MetalBuffer*>(&resolved);
        if (!compute_binding_allowed(binding, ShaderRegisterClass::constant_buffer) ||
            metal_buffer == nullptr || !has_usage(resolved.usage(), BufferUsage::uniform) ||
            offset > buffer.size() || (size != 0U && size > buffer.size() - offset) ||
            resolved_offset > resolved.size()) {
            return false;
        }
        const std::uint64_t resolved_size = size == 0U ? buffer.size() - offset : size;
        if (resolved_size == 0U || resolved_size > resolved.size() - resolved_offset) {
            return false;
        }
        upsert_compute_bound(MetalBoundResource{
            .key = binding,
            .kind = MetalBoundKind::constant_buffer,
            .buffer = metal_buffer,
            .offset = resolved_offset,
            .size = resolved_size,
        });
        return true;
    }

    bool set_compute_buffer(
        const ShaderBindingKey& binding,
        Buffer& buffer,
        const BufferViewDesc& view
    ) override {
        auto* metal_buffer = dynamic_cast<MetalBuffer*>(&buffer);
        std::uint64_t offset = 0U;
        std::uint64_t size = 0U;
        if (!compute_binding_allowed(binding, ShaderRegisterClass::shader_resource) ||
            metal_buffer == nullptr || !has_usage(buffer.usage(), BufferUsage::storage) ||
            !resolve_buffer_view(buffer, view, offset, size)) {
            return false;
        }
        upsert_compute_bound(MetalBoundResource{
            .key = binding,
            .kind = MetalBoundKind::read_buffer,
            .buffer = metal_buffer,
            .offset = offset,
            .size = size,
        });
        return true;
    }

    bool set_compute_acceleration_structure(
        const ShaderBindingKey& binding,
        AccelerationStructure& acceleration_structure
    ) override {
        auto* native = dynamic_cast<MetalAccelerationStructure*>(&acceleration_structure);
        if (!compute_binding_allowed(
                binding,
                ShaderRegisterClass::shader_resource,
                ShaderResourceKind::acceleration_structure
            ) || native == nullptr || native->type() != AccelerationStructureType::top_level ||
            native->native() == nil) {
            return false;
        }
        upsert_compute_bound(MetalBoundResource{
            .key = binding,
            .kind = MetalBoundKind::acceleration_structure,
            .acceleration_structure = native,
        });
        return true;
    }

    bool set_compute_storage_buffer(
        const ShaderBindingKey& binding,
        Buffer& buffer,
        const BufferViewDesc& view
    ) override {
        auto* metal_buffer = dynamic_cast<MetalBuffer*>(&buffer);
        std::uint64_t offset = 0U;
        std::uint64_t size = 0U;
        if (!compute_binding_allowed(binding, ShaderRegisterClass::unordered_access) ||
            metal_buffer == nullptr || !has_usage(buffer.usage(), BufferUsage::storage) ||
            !resolve_buffer_view(buffer, view, offset, size)) {
            return false;
        }
        upsert_compute_bound(MetalBoundResource{
            .key = binding,
            .kind = MetalBoundKind::write_buffer,
            .buffer = metal_buffer,
            .offset = offset,
            .size = size,
        });
        return true;
    }

    bool set_compute_texture(const ShaderBindingKey& binding, Texture& texture) override {
        auto* metal_texture = dynamic_cast<MetalTexture*>(&texture);
        if (!compute_binding_allowed(binding, ShaderRegisterClass::shader_resource) ||
            metal_texture == nullptr || !has_usage(texture.usage(), TextureUsage::sampled)) {
            return false;
        }
        upsert_compute_bound(MetalBoundResource{
            .key = binding,
            .kind = MetalBoundKind::texture,
            .texture = metal_texture,
        });
        return true;
    }

    bool set_compute_storage_texture(
        const ShaderBindingKey& binding,
        Texture& texture
    ) override {
        auto* metal_texture = dynamic_cast<MetalTexture*>(&texture);
        if (!compute_binding_allowed(binding, ShaderRegisterClass::unordered_access) ||
            metal_texture == nullptr || !has_usage(texture.usage(), TextureUsage::storage)) {
            return false;
        }
        upsert_compute_bound(MetalBoundResource{
            .key = binding,
            .kind = MetalBoundKind::storage_texture,
            .texture = metal_texture,
        });
        return true;
    }

    bool set_compute_sampler(const ShaderBindingKey& binding, Sampler& sampler) override {
        auto* metal_sampler = dynamic_cast<MetalSampler*>(&sampler);
        if (!compute_binding_allowed(binding, ShaderRegisterClass::sampler) ||
            metal_sampler == nullptr) {
            return false;
        }
        upsert_compute_bound(MetalBoundResource{
            .key = binding,
            .kind = MetalBoundKind::sampler,
            .sampler = metal_sampler,
        });
        return true;
    }

    bool dispatch(const ComputeDispatchDesc& dispatch_desc) override {
        @autoreleasepool {
            if (!valid() || render_encoder_ != nil || !compute_pipeline_bound_ ||
                active_compute_pipeline_ == nullptr || !is_valid(dispatch_desc)) {
                return false;
            }
            id<MTLComputeCommandEncoder> encoder;
            if (profile_.enabled()) {
                auto* pass = [MTLComputePassDescriptor computePassDescriptor];
                profile_.begin_encoder(pass, active_compute_pipeline_->label());
                encoder = [command_buffer_ computeCommandEncoderWithDescriptor:pass];
            } else {
                encoder = [command_buffer_ computeCommandEncoder];
            }
            encoder.label = active_compute_pipeline_->label();
            if (encoder == nil) {
                return false;
            }
            [encoder setComputePipelineState:active_compute_pipeline_->native()];
            if (!prepare_compute_resources(encoder)) {
                [encoder endEncoding];
                return false;
            }
            const ComputeThreadGroupSize group_size = active_compute_pipeline_->thread_group_size();
            [encoder dispatchThreadgroups:MTLSizeMake(
                    static_cast<NSUInteger>(dispatch_desc.group_count_x),
                    static_cast<NSUInteger>(dispatch_desc.group_count_y),
                    static_cast<NSUInteger>(dispatch_desc.group_count_z))
                  threadsPerThreadgroup:MTLSizeMake(
                    static_cast<NSUInteger>(group_size.x),
                    static_cast<NSUInteger>(group_size.y),
                    static_cast<NSUInteger>(group_size.z))];
            [encoder endEncoding];
            return true;
        }
    }

    bool draw(
        const std::uint32_t vertex_count,
        const std::uint32_t instance_count,
        const std::uint32_t first_vertex,
        const std::uint32_t first_instance
    ) override {
        @autoreleasepool {
            if (render_encoder_ == nil || !pipeline_bound_ || active_pipeline_ == nullptr ||
                vertex_count == 0 || instance_count == 0 ||
                !vertex_streams_cover_draw(vertex_count, instance_count, first_vertex, first_instance)) {
                return false;
            }
            if (!prepare_draw_resources()) {
                return false;
            }
            [render_encoder_ drawPrimitives:MTLPrimitiveTypeTriangle
                                vertexStart:first_vertex
                                vertexCount:vertex_count
                              instanceCount:instance_count
                               baseInstance:first_instance];
            profile_.draw(vertex_count, instance_count);
            return true;
        }
    }

    bool draw_indexed(
        const std::uint32_t index_count,
        const std::uint32_t instance_count,
        const std::uint32_t first_index,
        const std::int32_t vertex_offset,
        const std::uint32_t first_instance
    ) override {
        @autoreleasepool {
            if (render_encoder_ == nil || !pipeline_bound_ || active_pipeline_ == nullptr ||
                !index_buffer_bound_ || index_buffer_ == nullptr || index_buffer_->native() == nil ||
                index_count == 0U || instance_count == 0U ||
                first_index > index_capacity_ || index_count > index_capacity_ - first_index ||
                !vertex_streams_cover_instances(instance_count, first_instance)) {
                return false;
            }
            if (!prepare_draw_resources()) {
                return false;
            }
            const std::uint64_t byte_offset = index_offset_ +
                static_cast<std::uint64_t>(first_index) * index_format_size(index_format_);
            if (byte_offset > static_cast<std::uint64_t>(std::numeric_limits<NSUInteger>::max())) {
                return false;
            }
            [render_encoder_ drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                        indexCount:index_count
                                         indexType:index_type(index_format_)
                                       indexBuffer:index_buffer_->native()
                                 indexBufferOffset:static_cast<NSUInteger>(byte_offset)
                                     instanceCount:instance_count
                                        baseVertex:vertex_offset
                                      baseInstance:first_instance];
            profile_.draw(index_count, instance_count);
            return true;
        }
    }

    bool draw_indexed_indirect(
        Buffer& arguments,
        const std::uint64_t offset
    ) override {
        @autoreleasepool {
            auto* metal_arguments = dynamic_cast<MetalBuffer*>(&arguments);
            if (render_encoder_ == nil || !pipeline_bound_ || active_pipeline_ == nullptr ||
                !index_buffer_bound_ || index_buffer_ == nullptr || index_buffer_->native() == nil ||
                metal_arguments == nullptr || metal_arguments->native() == nil ||
                !has_usage(arguments.usage(), BufferUsage::indirect) ||
                offset % alignof(std::uint32_t) != 0U || offset > arguments.size() ||
                sizeof(IndexedIndirectDrawArguments) > arguments.size() - offset ||
                offset > static_cast<std::uint64_t>(std::numeric_limits<NSUInteger>::max()) ||
                index_offset_ > static_cast<std::uint64_t>(std::numeric_limits<NSUInteger>::max())) {
                return false;
            }
            if (!prepare_draw_resources()) {
                return false;
            }
            [render_encoder_ drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                         indexType:index_type(index_format_)
                                       indexBuffer:index_buffer_->native()
                                 indexBufferOffset:static_cast<NSUInteger>(index_offset_)
                                    indirectBuffer:metal_arguments->native()
                              indirectBufferOffset:static_cast<NSUInteger>(offset)];
            profile_.indirect(metal_arguments->native(), static_cast<NSUInteger>(offset));
            return true;
        }
    }

    bool end_render_pass() override {
        @autoreleasepool {
            if (render_encoder_ == nil) {
                return false;
            }
            [render_encoder_ endEncoding];
            profile_.end_render(command_buffer_);
            render_encoder_ = nil;
            active_pipeline_ = nullptr;
            active_color_texture_ = nullptr;
            active_depth_texture_ = nullptr;
            bound_resources_.clear();
            reset_mesh_state();
            pipeline_bound_ = false;
            return true;
        }
    }


    bool build_acceleration_structure(
        AccelerationStructure& destination,
        const AccelerationStructureBuildDesc& desc,
        AccelerationStructure* source
    ) override {
        @autoreleasepool {
            if (render_encoder_ != nil || command_buffer_ == nil || present_scheduled_ ||
                !is_valid(desc)) {
                return false;
            }
            auto* destination_native = dynamic_cast<MetalAccelerationStructure*>(&destination);
            auto* source_native = source != nullptr
                ? dynamic_cast<MetalAccelerationStructure*>(source)
                : nullptr;
            if (destination_native == nullptr || destination_native->type() != desc.type ||
                (source != nullptr && source_native == nullptr) ||
                (source != nullptr && !has_flag(
                    destination_native->resources().flags,
                    AccelerationStructureBuildFlags::allow_update
                ))) {
                return false;
            }

            auto plan = metal::build_acceleration_structure_plan(
                device_,
                desc,
                resolve_metal_buffer_binding,
                resolve_metal_acceleration_structure
            );
            if (!plan) {
                if (!plan.diagnostics.empty()) {
                    core::log(core::LogLevel::error, plan.diagnostics);
        }
            return false;
        }

        std::string diagnostics;
        const bool refit = source_native != nullptr;
        NSString* label = desc.type == AccelerationStructureType::top_level
            ? (refit ? @"TLAS refit" : @"TLAS build") : (refit ? @"BLAS refit" : @"BLAS build");
        MTLAccelerationStructurePassDescriptor* pass = nil;
        if (profile_.enabled()) {
            pass = [MTLAccelerationStructurePassDescriptor accelerationStructurePassDescriptor];
            profile_.begin_encoder(pass, label);
        }
        const bool encoded = metal::encode_acceleration_structure_build(
            command_buffer_,
            plan,
            destination_native->resources(),
            refit,
            refit ? &source_native->resources() : nullptr,
            &diagnostics,
            pass,
            label
        );
        if (!encoded && !diagnostics.empty()) {
            core::log(core::LogLevel::error, diagnostics);
        }
        return encoded;
            }
    }

    bool present(Swapchain& swapchain) override {
        @autoreleasepool {
            auto* metal_swapchain = dynamic_cast<MetalSwapchain*>(&swapchain);
            if (render_encoder_ != nil || drawable_ == nil || metal_swapchain == nullptr ||
                metal_swapchain != active_swapchain_ || present_scheduled_) {
                return false;
            }
            [command_buffer_ presentDrawable:drawable_];
            present_scheduled_ = true;
            return true;
        }
    }

    [[nodiscard]] id<MTLCommandBuffer> native() const noexcept { return command_buffer_; }
    bool end_active_encoder() {
        if (render_encoder_ != nil) {
            return end_render_pass();
        }
        return command_buffer_ != nil;
    }
    void begin_profile() { profile_.sample_start(); }
    void report_profile(std::uint64_t submission) const { profile_.report(submission); }

private:
    [[nodiscard]] bool binding_allowed(
        const ShaderBindingKey& binding,
        const ShaderRegisterClass expected_class,
        const ShaderResourceKind expected_kind = ShaderResourceKind::generic
    ) const noexcept {
        return render_encoder_ != nil && pipeline_bound_ && active_pipeline_ != nullptr &&
            active_pipeline_->has_binding(binding, expected_class, expected_kind);
    }

    [[nodiscard]] bool compute_binding_allowed(
        const ShaderBindingKey& binding,
        const ShaderRegisterClass expected_class,
        const ShaderResourceKind expected_kind = ShaderResourceKind::generic
    ) const noexcept {
        return render_encoder_ == nil && compute_pipeline_bound_ &&
            active_compute_pipeline_ != nullptr &&
            active_compute_pipeline_->has_binding(binding, expected_class, expected_kind);
    }

    [[nodiscard]] bool all_vertex_buffers_bound() const noexcept {
        if (active_pipeline_ == nullptr) {
            return false;
        }
        for (std::size_t slot = 0; slot < active_pipeline_->vertex_stream_count(); ++slot) {
            if (!vertex_buffers_bound_[slot]) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] bool vertex_streams_cover_instances(
        const std::uint32_t instance_count,
        const std::uint32_t first_instance
    ) const noexcept {
        if (!all_vertex_buffers_bound() || active_pipeline_ == nullptr || instance_count == 0U) {
            return false;
        }
        const std::uint64_t last_instance =
            static_cast<std::uint64_t>(first_instance) + instance_count - 1U;
        for (std::size_t slot = 0; slot < active_pipeline_->vertex_stream_count(); ++slot) {
            const auto* stream = active_pipeline_->vertex_stream(static_cast<std::uint32_t>(slot));
            if (stream == nullptr || stream->step_mode != VertexStepMode::per_instance) {
                continue;
            }
            const std::uint64_t required_element = last_instance / stream->step_rate;
            if (required_element >= vertex_capacities_[slot]) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] bool vertex_streams_cover_draw(
        const std::uint32_t vertex_count,
        const std::uint32_t instance_count,
        const std::uint32_t first_vertex,
        const std::uint32_t first_instance
    ) const noexcept {
        if (!vertex_streams_cover_instances(instance_count, first_instance) || active_pipeline_ == nullptr) {
            return false;
        }
        const std::uint64_t vertex_end = static_cast<std::uint64_t>(first_vertex) + vertex_count;
        for (std::size_t slot = 0; slot < active_pipeline_->vertex_stream_count(); ++slot) {
            const auto* stream = active_pipeline_->vertex_stream(static_cast<std::uint32_t>(slot));
            if (stream != nullptr && stream->step_mode == VertexStepMode::per_vertex &&
                vertex_end > vertex_capacities_[slot]) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] static bool resolve_buffer_view(
        const Buffer& buffer,
        const BufferViewDesc& view,
        std::uint64_t& offset,
        std::uint64_t& size
    ) noexcept {
        if (!is_valid(view) || view.offset > buffer.size()) {
            return false;
        }
        offset = view.offset;
        size = view.size == 0U ? buffer.size() - view.offset : view.size;
        if (size == 0U || size > buffer.size() - view.offset) {
            return false;
        }
        if (view.structure_stride == 0U) {
            return offset % 4U == 0U && size % 4U == 0U;
        }
        return offset % view.structure_stride == 0U && size % view.structure_stride == 0U;
    }

    struct BindingHash {
        std::size_t operator()(const ShaderBindingKey& key) const noexcept {
            std::size_t hash = static_cast<std::size_t>(key.array_element);
            for (const auto field : {key.binding, key.space, static_cast<std::uint32_t>(key.register_class)}) {
                hash ^= static_cast<std::size_t>(field) + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
            }
            return hash;
        }
    };

    struct BindingEqual {
        bool operator()(const ShaderBindingKey& left, const ShaderBindingKey& right) const noexcept {
            return same_binding(left, right);
        }
    };

    void upsert_bound(MetalBoundResource resource) {
        // Rebinding the same resource and range does not change an installed
        // argument buffer or its cached descriptor tables.
        if (const auto* current = bound_resource(resource.key);
            current != nullptr && current->references_same_range(resource)) {
            return;
        }
        // The other stage's argument buffer is still installed on this encoder.
        // A vertex-only instance range can change for every indirect draw.
        const auto& layout = active_pipeline_->layout().resources;
        const auto logical = std::find_if(layout.begin(), layout.end(), [&](const auto& binding) {
            return binding.register_class == resource.key.register_class &&
                binding.binding == resource.key.binding && binding.space == resource.key.space;
        });
        if (logical == layout.end()) {
            encoded_graphics_arguments_.fill(false);
        } else {
            if (has_stage(logical->stages, stage_mask(ShaderStage::vertex))) {
                encoded_graphics_arguments_[0] = false;
            }
            if (has_stage(logical->stages, stage_mask(ShaderStage::fragment))) {
                encoded_graphics_arguments_[1] = false;
            }
        }
        std::erase_if(graphics_descriptor_tables_, [&](const auto& table) {
            return table.register_class == resource.key.register_class &&
                table.binding == resource.key.binding && table.space == resource.key.space;
        });
        const auto key = resource.key;
        if (bound_resources_.insert_or_assign(key, std::move(resource)).second)
            graphics_resources_validated_ = false;
    }

    [[nodiscard]] const MetalBoundResource* bound_resource(
        const ShaderBindingKey& key
    ) const noexcept {
        const auto found = bound_resources_.find(key);
        return found == bound_resources_.end() ? nullptr : &found->second;
    }

    [[nodiscard]] const PipelineResourceBinding* logical_binding(
        const MetalShaderResourceLocationDesc& location
    ) const noexcept {
        if (active_pipeline_ == nullptr) {
            return nullptr;
        }
        const auto& resources = active_pipeline_->layout().resources;
        const auto found = std::find_if(
            resources.begin(),
            resources.end(),
            [&](const PipelineResourceBinding& resource) {
                return resource.register_class == location.register_class &&
                    resource.binding == location.binding && resource.space == location.space;
            }
        );
        return found == resources.end() ? nullptr : &*found;
    }

    [[nodiscard]] std::uint32_t bound_prefix_count(
        const PipelineResourceBinding& resource
    ) const noexcept {
        std::uint32_t count = 0U;
        for (const auto& [key, bound] : bound_resources_) {
            if (key.register_class != resource.register_class ||
                key.binding != resource.binding || key.space != resource.space) {
                continue;
            }
            if (key.array_element == std::numeric_limits<std::uint32_t>::max()) return 0U;
            count = std::max(count, key.array_element + 1U);
        }
        if (count == 0U) return 0U;
        for (std::uint32_t element = 0U; element < count; ++element) {
            const ShaderBindingKey key{
                .register_class = resource.register_class,
                .binding = resource.binding,
                .space = resource.space,
                .array_element = element,
            };
            if (bound_resource(key) == nullptr) return 0U;
        }
        return count;
    }

    [[nodiscard]] bool all_required_resources_bound() const noexcept {
        if (active_pipeline_ == nullptr) {
            return false;
        }
        for (const auto& resource : active_pipeline_->layout().resources) {
            if (resource.unbounded) {
                if (bound_prefix_count(resource) == 0U) return false;
                continue;
            }
            for (std::uint32_t element = 0; element < resource.count; ++element) {
                const ShaderBindingKey key{
                    .register_class = resource.register_class,
                    .binding = resource.binding,
                    .space = resource.space,
                    .array_element = element,
                };
                if (bound_resource(key) == nullptr) {
                    return false;
                }
            }
        }
        return true;
    }

    [[nodiscard]] bool prepare_draw_resources() {
        if (!graphics_resources_validated_ && !all_required_resources_bound()) {
            if (active_pipeline_ != nullptr && !active_pipeline_->layout().resources.empty()) {
                core::log(core::LogLevel::error, "Metal draw is missing a reflected shader resource.");
                return false;
            }
        }
        graphics_resources_validated_ = true;
        return bind_stage_resources(ShaderStage::vertex) &&
            bind_stage_resources(ShaderStage::fragment);
    }

    [[nodiscard]] bool bind_stage_resources(const ShaderStage stage) {
        if (active_pipeline_ == nullptr || render_encoder_ == nil) {
            return false;
        }
        if (!active_pipeline_->locations(stage).empty()) {
            return encode_stage_argument_buffer(stage);
        }
        return bind_stage_direct(stage);
    }

    [[nodiscard]] bool bind_stage_direct(const ShaderStage stage) {
        if (active_pipeline_ == nullptr || render_encoder_ == nil) {
            return false;
        }
        const ShaderStageMask mask = stage_mask(stage);
        for (const auto& logical : active_pipeline_->layout().resources) {
            if (!has_stage(logical.stages, mask)) {
                continue;
            }
            if (logical.unbounded || logical.space != 0U) {
                core::log(
                    core::LogLevel::error,
                    "Metal development source shaders require bounded resources in register space 0."
                );
                return false;
            }
            for (std::uint32_t element = 0; element < logical.count; ++element) {
                const std::uint64_t native_index =
                    static_cast<std::uint64_t>(logical.binding) + element;
                if (native_index >= 31U) {
                    return false;
                }
                const ShaderBindingKey key{
                    .register_class = logical.register_class,
                    .binding = logical.binding,
                    .space = logical.space,
                    .array_element = element,
                };
                const MetalBoundResource* bound = bound_resource(key);
                if (bound == nullptr || !bind_direct_resource(stage, static_cast<NSUInteger>(native_index), *bound)) {
                    return false;
                }
            }
        }
        return true;
    }

    [[nodiscard]] bool bind_direct_resource(
        const ShaderStage stage,
        const NSUInteger index,
        const MetalBoundResource& bound
    ) {
        const MTLRenderStages render_stage = stage == ShaderStage::vertex
            ? MTLRenderStageVertex
            : MTLRenderStageFragment;

        switch (bound.kind) {
        case MetalBoundKind::constant_buffer:
        case MetalBoundKind::read_buffer:
        case MetalBoundKind::write_buffer: {
            if (bound.buffer == nullptr || bound.buffer->native() == nil ||
                bound.offset > static_cast<std::uint64_t>(std::numeric_limits<NSUInteger>::max())) {
                return false;
            }
            if (stage == ShaderStage::vertex) {
                if (index >= metal_shader_converter_vertex_buffer_base) {
                    core::log(
                        core::LogLevel::error,
                        "Metal source shader buffer binding collides with the VICE vertex-buffer namespace."
                    );
                    return false;
                }
                [render_encoder_ setVertexBuffer:bound.buffer->native()
                                          offset:static_cast<NSUInteger>(bound.offset)
                                         atIndex:index];
            } else {
                [render_encoder_ setFragmentBuffer:bound.buffer->native()
                                            offset:static_cast<NSUInteger>(bound.offset)
                                           atIndex:index];
            }
            const MTLResourceUsage usage = bound.kind == MetalBoundKind::write_buffer
                ? static_cast<MTLResourceUsage>(MTLResourceUsageRead | MTLResourceUsageWrite)
                : MTLResourceUsageRead;
            [render_encoder_ useResource:bound.buffer->native() usage:usage stages:render_stage];
            return true;
        }
        case MetalBoundKind::texture:
        case MetalBoundKind::storage_texture: {
            if (bound.texture == nullptr || bound.texture->native() == nil) {
                return false;
            }
            if (stage == ShaderStage::vertex) {
                [render_encoder_ setVertexTexture:bound.texture->native() atIndex:index];
            } else {
                [render_encoder_ setFragmentTexture:bound.texture->native() atIndex:index];
            }
            const MTLResourceUsage usage = bound.kind == MetalBoundKind::storage_texture
                ? static_cast<MTLResourceUsage>(MTLResourceUsageRead | MTLResourceUsageWrite)
                : MTLResourceUsageRead;
            [render_encoder_ useResource:bound.texture->native() usage:usage stages:render_stage];
            return true;
        }
        case MetalBoundKind::sampler:
            if (bound.sampler == nullptr || bound.sampler->native() == nil) {
                return false;
            }
            if (stage == ShaderStage::vertex) {
                [render_encoder_ setVertexSamplerState:bound.sampler->native() atIndex:index];
            } else {
                [render_encoder_ setFragmentSamplerState:bound.sampler->native() atIndex:index];
            }
            [retained_samplers_ addObject:bound.sampler->native()];
            return true;
        }
        return false;
    }

    struct ArgumentSlice {
        id<MTLBuffer> buffer = nil;
        std::byte* bytes = nullptr;
        NSUInteger offset = 0U;
        NSUInteger retained_index = 0U;
    };

    [[nodiscard]] ArgumentSlice allocate_argument_bytes(const std::uint64_t size) {
        constexpr NSUInteger alignment = 256U;
        constexpr NSUInteger block_size = 1024U * 1024U;
        if (size == 0U || size > std::numeric_limits<NSUInteger>::max() - alignment) return {};
        const auto aligned = (static_cast<NSUInteger>(size) + alignment - 1U) / alignment * alignment;
        if (argument_arena_ == nil || argument_arena_offset_ > argument_arena_.length ||
            aligned > argument_arena_.length - argument_arena_offset_) {
            argument_arena_ = [device_ newBufferWithLength:std::max(block_size, aligned)
                                                 options:MTLResourceStorageModeShared];
            if (argument_arena_ == nil || argument_arena_.contents == nullptr) return {};
            argument_arena_offset_ = 0U;
            argument_arena_index_ = retained_argument_buffers_.count;
            [retained_argument_buffers_ addObject:argument_arena_];
        }
        auto* bytes = static_cast<std::byte*>(argument_arena_.contents) + argument_arena_offset_;
        const ArgumentSlice result{argument_arena_, bytes, argument_arena_offset_, argument_arena_index_};
        std::memset(bytes, 0, static_cast<std::size_t>(size));
        argument_arena_offset_ += aligned;
        return result;
    }

    [[nodiscard]] bool encode_stage_argument_buffer(const ShaderStage stage) {
        if (active_pipeline_ == nullptr || device_ == nil || render_encoder_ == nil) {
            return false;
        }
        const std::size_t stage_index = stage == ShaderStage::vertex ? 0U : 1U;
        if (encoded_graphics_arguments_[stage_index]) return true;
        const auto locations = active_pipeline_->locations(stage);
        if (locations.empty()) {
            return true;
        }

        std::uint64_t argument_buffer_size = 0;
        for (const auto& location : locations) {
            const std::uint64_t end =
                static_cast<std::uint64_t>(location.argument_buffer_offset) + location.size;
            argument_buffer_size = std::max(argument_buffer_size, end);
        }
        if (argument_buffer_size == 0U ||
            argument_buffer_size > static_cast<std::uint64_t>(std::numeric_limits<NSUInteger>::max())) {
            return false;
        }

        const auto arguments = allocate_argument_bytes(argument_buffer_size);
        id<MTLBuffer> argument_buffer = arguments.buffer;
        if (argument_buffer == nil || argument_buffer.contents == nullptr) {
            core::log(core::LogLevel::error, "Metal could not allocate the converted shader argument buffer.");
            return false;
        }
        auto* bytes = arguments.bytes;

        const MTLRenderStages render_stage = stage == ShaderStage::vertex
            ? MTLRenderStageVertex
            : MTLRenderStageFragment;

        for (const auto& location : locations) {
            const PipelineResourceBinding* logical = logical_binding(location);
            if (logical == nullptr) return false;

            if (location.model == MetalShaderResourceBindingModel::descriptor_table) {
                const auto cached = std::find_if(graphics_descriptor_tables_.begin(), graphics_descriptor_tables_.end(), [&](const auto& table) {
                    return table.stage == stage && table.register_class == logical->register_class &&
                        table.binding == logical->binding && table.space == logical->space;
                });
                if (cached != graphics_descriptor_tables_.end()) {
                    if (static_cast<std::uint64_t>(location.argument_buffer_offset) + sizeof(std::uint64_t) > argument_buffer_size) return false;
                    id<MTLBuffer> table = retained_argument_buffers_[cached->retained_index];
                    const std::uint64_t address = table.gpuAddress + cached->offset;
                    std::memcpy(bytes + static_cast<std::size_t>(location.argument_buffer_offset), &address, sizeof(address));
                    continue;
                }
                const std::uint32_t descriptor_count = logical->unbounded
                    ? bound_prefix_count(*logical)
                    : logical->count;
                if (descriptor_count == 0U ||
                    static_cast<std::uint64_t>(descriptor_count) >
                        std::numeric_limits<NSUInteger>::max() / metal_descriptor_entry_size ||
                    static_cast<std::uint64_t>(location.argument_buffer_offset) + sizeof(std::uint64_t) >
                        argument_buffer_size) {
                    return false;
                }
                const std::uint64_t table_size =
                    static_cast<std::uint64_t>(descriptor_count) * metal_descriptor_entry_size;
                const auto table_slice = allocate_argument_bytes(table_size);
                id<MTLBuffer> descriptor_table = table_slice.buffer;
                if (descriptor_table == nil || table_slice.bytes == nullptr) return false;
                auto* table_entries = reinterpret_cast<MetalDescriptorTableEntry*>(table_slice.bytes);
                for (std::uint32_t element = 0U; element < descriptor_count; ++element) {
                    const ShaderBindingKey key{
                        .register_class = logical->register_class,
                        .binding = logical->binding,
                        .space = logical->space,
                        .array_element = element,
                    };
                    const MetalBoundResource* bound = bound_resource(key);
                    if (bound == nullptr ||
                        !encode_descriptor(table_entries[element], *bound, render_stage)) {
                        return false;
                    }
                }
                const std::uint64_t table_address = descriptor_table.gpuAddress + table_slice.offset;
                std::memcpy(
                    bytes + static_cast<std::size_t>(location.argument_buffer_offset),
                    &table_address,
                    sizeof(table_address)
                );
                [render_encoder_ useResource:descriptor_table
                                       usage:MTLResourceUsageRead
                                      stages:render_stage];
                graphics_descriptor_tables_.push_back(CachedGraphicsDescriptorTable{
                    .stage = stage,
                    .register_class = logical->register_class,
                    .binding = logical->binding,
                    .space = logical->space,
                    .retained_index = table_slice.retained_index,
                    .offset = table_slice.offset,
                });
                continue;
            }

            if (logical->unbounded) return false;
            const std::uint64_t required =
                static_cast<std::uint64_t>(logical->count) * metal_descriptor_entry_size;
            if (required > location.size) return false;
            for (std::uint32_t element = 0; element < logical->count; ++element) {
                const ShaderBindingKey key{
                    .register_class = logical->register_class,
                    .binding = logical->binding,
                    .space = logical->space,
                    .array_element = element,
                };
                const MetalBoundResource* bound = bound_resource(key);
                if (bound == nullptr) return false;
                const std::uint64_t descriptor_offset =
                    static_cast<std::uint64_t>(location.argument_buffer_offset) +
                    static_cast<std::uint64_t>(element) * metal_descriptor_entry_size;
                if (descriptor_offset + metal_descriptor_entry_size > argument_buffer_size) return false;
                auto* entry = reinterpret_cast<MetalDescriptorTableEntry*>(
                    bytes + static_cast<std::size_t>(descriptor_offset)
                );
                if (!encode_descriptor(*entry, *bound, render_stage)) return false;
            }
        }

        if (stage == ShaderStage::vertex) {
            [render_encoder_ setVertexBuffer:argument_buffer
                                      offset:arguments.offset
                                     atIndex:metal_shader_converter_argument_buffer_bind_point];
        } else {
            [render_encoder_ setFragmentBuffer:argument_buffer
                                        offset:arguments.offset
                                       atIndex:metal_shader_converter_argument_buffer_bind_point];
        }
        // Vertex/index stream changes do not change shader resource bindings.
        // Keep this table bound across a meshlet batch rather than allocating
        // and retaining identical descriptor arrays for every indirect draw.
        encoded_graphics_arguments_[stage_index] = true;
        return true;
    }

    [[nodiscard]] bool encode_descriptor(
        MetalDescriptorTableEntry& entry,
        const MetalBoundResource& bound,
        const MTLRenderStages stage
    ) {
        entry = {};
        switch (bound.kind) {
        case MetalBoundKind::constant_buffer:
        case MetalBoundKind::read_buffer:
        case MetalBoundKind::write_buffer: {
            if (bound.buffer == nullptr || bound.buffer->native() == nil ||
                bound.size == 0U || bound.size > std::numeric_limits<std::uint32_t>::max()) {
                return false;
            }
            const std::uint64_t gpu_address = bound.buffer->native().gpuAddress;
            if (bound.offset > std::numeric_limits<std::uint64_t>::max() - gpu_address) {
                return false;
            }
            entry.gpu_address = gpu_address + bound.offset;
            entry.metadata = static_cast<std::uint32_t>(bound.size);
            const MTLResourceUsage usage = bound.kind == MetalBoundKind::write_buffer
                ? static_cast<MTLResourceUsage>(MTLResourceUsageRead | MTLResourceUsageWrite)
                : MTLResourceUsageRead;
            [render_encoder_ useResource:bound.buffer->native() usage:usage stages:stage];
            return true;
        }
        case MetalBoundKind::texture:
        case MetalBoundKind::storage_texture: {
            if (bound.texture == nullptr || bound.texture->native() == nil) {
                return false;
            }
            entry.texture_view_id = bound.texture->native().gpuResourceID._impl;
            const MTLResourceUsage usage = bound.kind == MetalBoundKind::storage_texture
                ? static_cast<MTLResourceUsage>(MTLResourceUsageRead | MTLResourceUsageWrite)
                : MTLResourceUsageRead;
            [render_encoder_ useResource:bound.texture->native() usage:usage stages:stage];
            return true;
        }
        case MetalBoundKind::sampler:
            if (bound.sampler == nullptr || bound.sampler->native() == nil) {
                return false;
            }
            entry.gpu_address = bound.sampler->native().gpuResourceID._impl;
            [retained_samplers_ addObject:bound.sampler->native()];
            return true;
        }
        return false;
    }

    void upsert_compute_bound(MetalBoundResource resource) {
        const auto found = std::find_if(
            bound_compute_resources_.begin(),
            bound_compute_resources_.end(),
            [&](const MetalBoundResource& existing) {
                return same_binding(existing.key, resource.key);
            }
        );
        if (found == bound_compute_resources_.end()) {
            bound_compute_resources_.push_back(std::move(resource));
        } else {
            *found = std::move(resource);
        }
    }

    [[nodiscard]] const MetalBoundResource* compute_bound_resource(
        const ShaderBindingKey& key
    ) const noexcept {
        const auto found = std::find_if(
            bound_compute_resources_.begin(),
            bound_compute_resources_.end(),
            [&](const MetalBoundResource& resource) {
                return same_binding(resource.key, key);
            }
        );
        return found == bound_compute_resources_.end() ? nullptr : &*found;
    }

    [[nodiscard]] const PipelineResourceBinding* compute_logical_binding(
        const MetalShaderResourceLocationDesc& location
    ) const noexcept {
        if (active_compute_pipeline_ == nullptr) {
            return nullptr;
        }
        const auto& resources = active_compute_pipeline_->layout().resources;
        const auto found = std::find_if(
            resources.begin(),
            resources.end(),
            [&](const PipelineResourceBinding& resource) {
                return resource.register_class == location.register_class &&
                    resource.binding == location.binding && resource.space == location.space;
            }
        );
        return found == resources.end() ? nullptr : &*found;
    }

    [[nodiscard]] std::uint32_t compute_bound_prefix_count(
        const PipelineResourceBinding& resource
    ) const noexcept {
        std::uint32_t count = 0U;
        for (const auto& bound : bound_compute_resources_) {
            if (bound.key.register_class != resource.register_class ||
                bound.key.binding != resource.binding || bound.key.space != resource.space) {
                continue;
            }
            if (bound.key.array_element == std::numeric_limits<std::uint32_t>::max()) return 0U;
            count = std::max(count, bound.key.array_element + 1U);
        }
        if (count == 0U) return 0U;
        for (std::uint32_t element = 0U; element < count; ++element) {
            const ShaderBindingKey key{
                .register_class = resource.register_class,
                .binding = resource.binding,
                .space = resource.space,
                .array_element = element,
            };
            if (compute_bound_resource(key) == nullptr) return 0U;
        }
        return count;
    }

    [[nodiscard]] bool all_required_compute_resources_bound() const noexcept {
        if (active_compute_pipeline_ == nullptr) {
            return false;
        }
        for (const auto& resource : active_compute_pipeline_->layout().resources) {
            if (resource.unbounded) {
                if (compute_bound_prefix_count(resource) == 0U) return false;
                continue;
            }
            for (std::uint32_t element = 0; element < resource.count; ++element) {
                const ShaderBindingKey key{
                    .register_class = resource.register_class,
                    .binding = resource.binding,
                    .space = resource.space,
                    .array_element = element,
                };
                if (compute_bound_resource(key) == nullptr) {
                    return false;
                }
            }
        }
        return true;
    }

    [[nodiscard]] bool prepare_compute_resources(id<MTLComputeCommandEncoder> encoder) {
        if (active_compute_pipeline_ == nullptr || encoder == nil) {
            return false;
        }
        if (!all_required_compute_resources_bound()) {
            if (!active_compute_pipeline_->layout().resources.empty()) {
                core::log(
                    core::LogLevel::error,
                    "Metal dispatch is missing a reflected shader resource."
                );
                return false;
            }
        }
        if (!active_compute_pipeline_->locations().empty()) {
            return encode_compute_argument_buffer(encoder);
        }
        return bind_compute_direct(encoder);
    }

    [[nodiscard]] bool bind_compute_direct(id<MTLComputeCommandEncoder> encoder) {
        if (active_compute_pipeline_ == nullptr || encoder == nil) {
            return false;
        }
        for (const auto& logical : active_compute_pipeline_->layout().resources) {
            if (logical.unbounded || logical.space != 0U) {
                core::log(
                    core::LogLevel::error,
                    "Metal source compute shaders require bounded resources in register space 0."
                );
                return false;
            }
            for (std::uint32_t element = 0; element < logical.count; ++element) {
                const std::uint64_t native_index =
                    static_cast<std::uint64_t>(logical.binding) + element;
                if (native_index >= 31U) {
                    return false;
                }
                const ShaderBindingKey key{
                    .register_class = logical.register_class,
                    .binding = logical.binding,
                    .space = logical.space,
                    .array_element = element,
                };
                const MetalBoundResource* bound = compute_bound_resource(key);
                if (bound == nullptr ||
                    !bind_direct_compute_resource(
                        encoder,
                        static_cast<NSUInteger>(native_index),
                        *bound
                    )) {
                    return false;
                }
            }
        }
        return true;
    }

    [[nodiscard]] bool bind_direct_compute_resource(
        id<MTLComputeCommandEncoder> encoder,
        const NSUInteger index,
        const MetalBoundResource& bound
    ) {
        switch (bound.kind) {
        case MetalBoundKind::constant_buffer:
        case MetalBoundKind::read_buffer:
        case MetalBoundKind::write_buffer: {
            if (bound.buffer == nullptr || bound.buffer->native() == nil ||
                bound.offset > static_cast<std::uint64_t>(std::numeric_limits<NSUInteger>::max())) {
                return false;
            }
            [encoder setBuffer:bound.buffer->native()
                        offset:static_cast<NSUInteger>(bound.offset)
                       atIndex:index];
            const MTLResourceUsage usage = bound.kind == MetalBoundKind::write_buffer
                ? static_cast<MTLResourceUsage>(MTLResourceUsageRead | MTLResourceUsageWrite)
                : MTLResourceUsageRead;
            [encoder useResource:bound.buffer->native() usage:usage];
            return true;
        }
        case MetalBoundKind::texture:
        case MetalBoundKind::storage_texture: {
            if (bound.texture == nullptr || bound.texture->native() == nil) {
                return false;
            }
            [encoder setTexture:bound.texture->native() atIndex:index];
            const MTLResourceUsage usage = bound.kind == MetalBoundKind::storage_texture
                ? static_cast<MTLResourceUsage>(MTLResourceUsageRead | MTLResourceUsageWrite)
                : MTLResourceUsageRead;
            [encoder useResource:bound.texture->native() usage:usage];
            return true;
        }
        case MetalBoundKind::sampler:
            if (bound.sampler == nullptr || bound.sampler->native() == nil) {
                return false;
            }
            [encoder setSamplerState:bound.sampler->native() atIndex:index];
            [retained_samplers_ addObject:bound.sampler->native()];
            return true;
        case MetalBoundKind::acceleration_structure:
            if (bound.acceleration_structure == nullptr ||
                bound.acceleration_structure->type() != AccelerationStructureType::top_level ||
                bound.acceleration_structure->native() == nil) {
                return false;
            }
            if (@available(macOS 11.0, *)) {
                [encoder setAccelerationStructure:bound.acceleration_structure->native()
                                    atBufferIndex:index];
                declare_compute_acceleration_structure_reads(encoder, *bound.acceleration_structure);
                return true;
            }
            return false;
        }
        return false;
    }

    [[nodiscard]] bool encode_compute_argument_buffer(
        id<MTLComputeCommandEncoder> encoder
    ) {
        if (active_compute_pipeline_ == nullptr || device_ == nil || encoder == nil) {
            return false;
        }
        const auto locations = active_compute_pipeline_->locations();
        if (locations.empty()) return true;

        std::uint64_t argument_buffer_size = 0U;
        for (const auto& location : locations) {
            const std::uint64_t end =
                static_cast<std::uint64_t>(location.argument_buffer_offset) + location.size;
            argument_buffer_size = std::max(argument_buffer_size, end);
        }
        if (argument_buffer_size == 0U ||
            argument_buffer_size > static_cast<std::uint64_t>(std::numeric_limits<NSUInteger>::max())) {
            return false;
        }

        const auto arguments = allocate_argument_bytes(argument_buffer_size);
        id<MTLBuffer> argument_buffer = arguments.buffer;
        if (argument_buffer == nil || argument_buffer.contents == nullptr) {
            core::log(
                core::LogLevel::error,
                "Metal could not allocate the converted compute shader argument buffer."
            );
            return false;
        }
        auto* bytes = arguments.bytes;

        for (const auto& location : locations) {
            const PipelineResourceBinding* logical = compute_logical_binding(location);
            if (logical == nullptr) return false;

            if (location.model == MetalShaderResourceBindingModel::descriptor_table) {
                const std::uint32_t descriptor_count = logical->unbounded
                    ? compute_bound_prefix_count(*logical)
                    : logical->count;
                if (descriptor_count == 0U ||
                    static_cast<std::uint64_t>(descriptor_count) >
                        std::numeric_limits<NSUInteger>::max() / metal_descriptor_entry_size ||
                    static_cast<std::uint64_t>(location.argument_buffer_offset) + sizeof(std::uint64_t) >
                        argument_buffer_size) {
                    return false;
                }
                const std::uint64_t table_size =
                    static_cast<std::uint64_t>(descriptor_count) * metal_descriptor_entry_size;
                const auto table_slice = allocate_argument_bytes(table_size);
                id<MTLBuffer> descriptor_table = table_slice.buffer;
                if (descriptor_table == nil || table_slice.bytes == nullptr) return false;
                auto* table_entries = reinterpret_cast<MetalDescriptorTableEntry*>(table_slice.bytes);
                for (std::uint32_t element = 0U; element < descriptor_count; ++element) {
                    const ShaderBindingKey key{
                        .register_class = logical->register_class,
                        .binding = logical->binding,
                        .space = logical->space,
                        .array_element = element,
                    };
                    const MetalBoundResource* bound = compute_bound_resource(key);
                    if (bound == nullptr ||
                        !encode_compute_descriptor(encoder, table_entries[element], *bound)) {
                        return false;
                    }
                }
                const std::uint64_t table_address = descriptor_table.gpuAddress + table_slice.offset;
                std::memcpy(
                    bytes + static_cast<std::size_t>(location.argument_buffer_offset),
                    &table_address,
                    sizeof(table_address)
                );
                [encoder useResource:descriptor_table usage:MTLResourceUsageRead];
                continue;
            }

            if (logical->unbounded) return false;
            const std::uint64_t required =
                static_cast<std::uint64_t>(logical->count) * metal_descriptor_entry_size;
            if (required > location.size) return false;
            for (std::uint32_t element = 0; element < logical->count; ++element) {
                const ShaderBindingKey key{
                    .register_class = logical->register_class,
                    .binding = logical->binding,
                    .space = logical->space,
                    .array_element = element,
                };
                const MetalBoundResource* bound = compute_bound_resource(key);
                if (bound == nullptr) return false;
                const std::uint64_t descriptor_offset =
                    static_cast<std::uint64_t>(location.argument_buffer_offset) +
                    static_cast<std::uint64_t>(element) * metal_descriptor_entry_size;
                if (descriptor_offset + metal_descriptor_entry_size > argument_buffer_size) return false;
                auto* entry = reinterpret_cast<MetalDescriptorTableEntry*>(
                    bytes + static_cast<std::size_t>(descriptor_offset)
                );
                if (!encode_compute_descriptor(encoder, *entry, *bound)) return false;
            }
        }

        [encoder setBuffer:argument_buffer
                    offset:arguments.offset
                   atIndex:metal_shader_converter_argument_buffer_bind_point];
        [encoder useResource:argument_buffer usage:MTLResourceUsageRead];
        return true;
    }

    [[nodiscard]] bool encode_compute_descriptor(
        id<MTLComputeCommandEncoder> encoder,
        MetalDescriptorTableEntry& entry,
        const MetalBoundResource& bound
    ) {
        entry = {};
        switch (bound.kind) {
        case MetalBoundKind::constant_buffer:
        case MetalBoundKind::read_buffer:
        case MetalBoundKind::write_buffer: {
            if (bound.buffer == nullptr || bound.buffer->native() == nil ||
                bound.size == 0U || bound.size > std::numeric_limits<std::uint32_t>::max()) {
                return false;
            }
            const std::uint64_t gpu_address = bound.buffer->native().gpuAddress;
            if (bound.offset > std::numeric_limits<std::uint64_t>::max() - gpu_address) {
                return false;
            }
            entry.gpu_address = gpu_address + bound.offset;
            entry.metadata = static_cast<std::uint32_t>(bound.size);
            const MTLResourceUsage usage = bound.kind == MetalBoundKind::write_buffer
                ? static_cast<MTLResourceUsage>(MTLResourceUsageRead | MTLResourceUsageWrite)
                : MTLResourceUsageRead;
            [encoder useResource:bound.buffer->native() usage:usage];
            return true;
        }
        case MetalBoundKind::texture:
        case MetalBoundKind::storage_texture: {
            if (bound.texture == nullptr || bound.texture->native() == nil) {
                return false;
            }
            entry.texture_view_id = bound.texture->native().gpuResourceID._impl;
            const MTLResourceUsage usage = bound.kind == MetalBoundKind::storage_texture
                ? static_cast<MTLResourceUsage>(MTLResourceUsageRead | MTLResourceUsageWrite)
                : MTLResourceUsageRead;
            [encoder useResource:bound.texture->native() usage:usage];
            return true;
        }
        case MetalBoundKind::sampler:
            if (bound.sampler == nullptr || bound.sampler->native() == nil) {
                return false;
            }
            entry.gpu_address = bound.sampler->native().gpuResourceID._impl;
            [retained_samplers_ addObject:bound.sampler->native()];
            return true;
        case MetalBoundKind::acceleration_structure:
            if (bound.acceleration_structure == nullptr ||
                bound.acceleration_structure->type() != AccelerationStructureType::top_level ||
                bound.acceleration_structure->native() == nil) {
                return false;
            }
            {
                const auto &resources=bound.acceleration_structure->resources();
                if(resources.converter_header==nil || resources.instance_contributions==nil) return false;
                entry.gpu_address=resources.converter_header.gpuAddress;
                [encoder useResource:resources.converter_header usage:MTLResourceUsageRead];
                [encoder useResource:resources.instance_contributions usage:MTLResourceUsageRead];
            }
            declare_compute_acceleration_structure_reads(encoder, *bound.acceleration_structure);
            return true;
        }
        return false;
    }

    static void declare_compute_acceleration_structure_reads(
        id<MTLComputeCommandEncoder> encoder,
        const MetalAccelerationStructure& structure
    ) {
        [encoder useResource:structure.native() usage:MTLResourceUsageRead];
        // Metal requires each encoder to declare the primitives referenced by a TLAS.
        for (id<MTLAccelerationStructure> primitive in structure.resources().primitive_structures) {
            [encoder useResource:primitive usage:MTLResourceUsageRead];
        }
    }

    void reset_mesh_state() noexcept {
        encoded_graphics_arguments_.fill(false);
        graphics_resources_validated_ = false;
        graphics_descriptor_tables_.clear();
        vertex_buffers_bound_.fill(false);
        vertex_capacities_.fill(0U);
        index_buffer_ = nullptr;
        index_format_ = IndexFormat::uint16;
        index_offset_ = 0U;
        index_capacity_ = 0U;
        index_buffer_bound_ = false;
    }

    id<MTLDevice> device_ = nil;
    id<MTLCommandBuffer> command_buffer_ = nil;
    id<MTLRenderCommandEncoder> render_encoder_ = nil;
    id<CAMetalDrawable> drawable_ = nil;
    MetalGraphicsPipeline* active_pipeline_ = nullptr;
    MetalComputePipeline* active_compute_pipeline_ = nullptr;
    MetalSwapchain* active_swapchain_ = nullptr;
    MetalTexture* active_color_texture_ = nullptr;
    MetalTexture* active_depth_texture_ = nullptr;
    // Valid only for the current encoder/pipeline and unchanged bindings.
    struct CachedGraphicsDescriptorTable {
        ShaderStage stage{};
        ShaderRegisterClass register_class{};
        std::uint32_t binding = 0U;
        std::uint32_t space = 0U;
        NSUInteger retained_index = 0U;
        NSUInteger offset = 0U;
    };
    std::vector<CachedGraphicsDescriptorTable> graphics_descriptor_tables_;
    std::array<bool, 2U> encoded_graphics_arguments_{};
    bool graphics_resources_validated_ = false;
    // Large bindless material arrays need keyed lookups when both updating and
    // encoding descriptors, including when validating a sparse prefix.
    metal::PassProfile profile_;
    std::unordered_map<ShaderBindingKey, MetalBoundResource, BindingHash, BindingEqual> bound_resources_;
    std::vector<MetalBoundResource> bound_compute_resources_;
    std::array<bool, max_vertex_buffers> vertex_buffers_bound_{};
    std::array<std::uint64_t, max_vertex_buffers> vertex_capacities_{};
    MetalBuffer* index_buffer_ = nullptr;
    IndexFormat index_format_ = IndexFormat::uint16;
    std::uint64_t index_offset_ = 0U;
    std::uint64_t index_capacity_ = 0U;
    id<MTLBuffer> argument_arena_ = nil;
    NSUInteger argument_arena_offset_ = 0U;
    NSUInteger argument_arena_index_ = 0U;
    NSMutableArray<id<MTLBuffer>>* retained_argument_buffers_ = nil;
    NSMutableArray<id<MTLSamplerState>>* retained_samplers_ = nil;
    bool index_buffer_bound_ = false;
    bool pipeline_bound_ = false;
    bool compute_pipeline_bound_ = false;
    bool present_scheduled_ = false;
};

class MetalDevice final : public Device, public RayTracingDevice {
public:
    MetalDevice() : device_{MTLCreateSystemDefaultDevice()} {
        if (device_ == nil) {
            return;
        }
        command_queue_ = [device_ newCommandQueue];
        if (command_queue_ == nil) {
            return;
        }
        capabilities_.max_texture_dimension_1d = 16'384;
        capabilities_.max_texture_dimension_2d = 16'384;
        capabilities_.max_texture_dimension_3d = 2'048;
        capabilities_.max_texture_array_layers = 2'048;
        if (@available(macOS 10.15, *)) {
            capabilities_.unified_memory = [device_ hasUnifiedMemory];
        }
        capabilities_.ray_tracing = metal::supports_ray_tracing(device_);
        capabilities_.hardware_ray_tracing = metal::supports_hardware_ray_tracing(device_);
        capabilities_.recommended_frames_in_flight = 3U;
    }

    ~MetalDevice() override {
        (void)wait_idle();
    }

    [[nodiscard]] bool valid() const noexcept { return device_ != nil && command_queue_ != nil; }
    [[nodiscard]] id<MTLDevice> native_device() const noexcept { return device_; }
    [[nodiscard]] Backend backend() const noexcept override { return Backend::metal; }
    [[nodiscard]] std::uint64_t allocated_memory_bytes() const noexcept override {
        return device_.currentAllocatedSize;
    }

    [[nodiscard]] DeviceCapabilities capabilities() const noexcept override { return capabilities_; }

    [[nodiscard]] std::unique_ptr<Buffer> create_buffer(const BufferDesc& desc) override {
        if (!is_valid(desc)) {
            core::log(core::LogLevel::error, "VICE rejected an invalid buffer description.");
            return nullptr;
        }
        id<MTLBuffer> buffer = [device_ newBufferWithLength:static_cast<NSUInteger>(desc.size)
                                                   options:resource_options(desc.memory)];
        if (buffer == nil) {
            core::log(core::LogLevel::error, "Metal could not create a VICE buffer.");
            return nullptr;
        }
        if (NSString* label = make_label(desc.debug_name)) {
            [buffer setLabel:label];
        }
        return std::make_unique<MetalBuffer>(desc, buffer);
    }

    [[nodiscard]] std::unique_ptr<Texture> create_texture(const TextureDesc& desc) override {
        if (!is_valid(desc)) {
            core::log(core::LogLevel::error, "VICE rejected an invalid texture description.");
            return nullptr;
        }
        if (has_usage(desc.usage, TextureUsage::depth_attachment) &&
            (desc.dimension != TextureDimension::d2 || desc.array_layers != 1U || desc.sample_count != 1U)) {
            core::log(core::LogLevel::error, "Metal depth attachments currently require one non-MSAA 2D layer.");
            return nullptr;
        }
        if (has_usage(desc.usage, TextureUsage::color_attachment) &&
            (desc.dimension != TextureDimension::d2 || desc.array_layers != 1U ||
                desc.mip_levels != 1U || desc.sample_count != 1U)) {
            core::log(core::LogLevel::error, "Metal color attachments currently require one non-MSAA 2D mip and layer.");
            return nullptr;
        }
        const bool size_supported =
            (desc.dimension == TextureDimension::d1 &&
                desc.width <= capabilities_.max_texture_dimension_1d) ||
            (desc.dimension == TextureDimension::d2 &&
                desc.width <= capabilities_.max_texture_dimension_2d &&
                desc.height <= capabilities_.max_texture_dimension_2d &&
                desc.array_layers <= capabilities_.max_texture_array_layers) ||
            (desc.dimension == TextureDimension::d3 &&
                desc.width <= capabilities_.max_texture_dimension_3d &&
                desc.height <= capabilities_.max_texture_dimension_3d &&
                desc.depth <= capabilities_.max_texture_dimension_3d);
        if (!size_supported) {
            core::log(core::LogLevel::error, "VICE texture dimensions exceed the Metal backend limits.");
            return nullptr;
        }
        MTLTextureDescriptor* native_desc = [[MTLTextureDescriptor alloc] init];
        native_desc.textureType = texture_type(desc);
        native_desc.pixelFormat = pixel_format(desc.format);
        native_desc.width = desc.width;
        native_desc.height = desc.height;
        native_desc.depth = desc.depth;
        native_desc.mipmapLevelCount = desc.mip_levels;
        native_desc.arrayLength = desc.array_layers;
        native_desc.sampleCount = desc.sample_count;
        native_desc.storageMode = MTLStorageModePrivate;
        native_desc.usage = texture_usage(desc.usage);
        id<MTLTexture> texture = [device_ newTextureWithDescriptor:native_desc];
        if (texture == nil) {
            core::log(core::LogLevel::error, "Metal could not create a VICE texture.");
            return nullptr;
        }
        if (NSString* label = make_label(desc.debug_name)) {
            [texture setLabel:label];
        }
        return std::make_unique<MetalTexture>(desc, device_, command_queue_, texture);
    }

    [[nodiscard]] std::unique_ptr<Sampler> create_sampler(const SamplerDesc& desc) override {
        if (!is_valid(desc)) {
            core::log(core::LogLevel::error, "VICE rejected an invalid sampler description.");
            return nullptr;
        }
        MTLSamplerDescriptor* native_desc = [[MTLSamplerDescriptor alloc] init];
        native_desc.minFilter = min_mag_filter(desc.min_filter);
        native_desc.magFilter = min_mag_filter(desc.mag_filter);
        native_desc.mipFilter = mip_filter(desc.mip_filter);
        native_desc.sAddressMode = address_mode(desc.address_u);
        native_desc.tAddressMode = address_mode(desc.address_v);
        native_desc.rAddressMode = address_mode(desc.address_w);
        native_desc.maxAnisotropy = desc.max_anisotropy;
        native_desc.supportArgumentBuffers = YES;
        if (NSString* label = make_label(desc.debug_name)) {
            native_desc.label = label;
        }
        id<MTLSamplerState> sampler = [device_ newSamplerStateWithDescriptor:native_desc];
        if (sampler == nil) {
            core::log(core::LogLevel::error, "Metal could not create a VICE sampler.");
            return nullptr;
        }
        return std::make_unique<MetalSampler>(sampler);
    }

    [[nodiscard]] std::unique_ptr<ShaderModule> create_shader_module(
        const ShaderModuleDesc& desc
    ) override {
        if (!is_valid(desc) || desc.language != ShaderSourceLanguage::metal) {
            core::log(core::LogLevel::error, "Metal requires a valid MSL source shader in development mode.");
            return nullptr;
        }
        NSString* source = make_label(desc.source);
        NSString* entry = make_label(desc.entry_point);
        if (source == nil || entry == nil) {
            return nullptr;
        }
        NSError* error = nil;
        MTLCompileOptions* options = [[MTLCompileOptions alloc] init];
        id<MTLLibrary> library = [device_ newLibraryWithSource:source options:options error:&error];
        if (library == nil) {
            log_error("Metal shader compilation failed.", error);
            return nullptr;
        }
        id<MTLFunction> function = [library newFunctionWithName:entry];
        if (function == nil) {
            core::log(core::LogLevel::error, "Metal could not find the requested shader entry point.");
            return nullptr;
        }
        if (NSString* label = make_label(desc.debug_name)) {
            function.label = label;
        }
        return std::make_unique<MetalShaderModule>(
            desc.stage,
            library,
            function,
            std::vector<ShaderResourceBindingDesc>{desc.resources.begin(), desc.resources.end()}
        );
    }

    [[nodiscard]] std::unique_ptr<ShaderModule> create_shader_module(
        const ShaderBinaryDesc& desc
    ) override {
        if (!is_valid(desc) || desc.format != ShaderBinaryFormat::metallib) {
            core::log(core::LogLevel::error, "Metal requires a valid metallib shader binary.");
            return nullptr;
        }
        std::string layout_diagnostics;
        if (!validate_metal_shader_layout(
                desc.resources,
                desc.metal_resource_locations,
                layout_diagnostics
            )) {
            core::log(
                core::LogLevel::error,
                "Metal rejected cooked resource locations. " + layout_diagnostics
            );
            return nullptr;
        }

        NSString* entry = make_label(desc.entry_point);
        if (entry == nil) {
            return nullptr;
        }

        dispatch_data_t data = dispatch_data_create(
            desc.binary.data(),
            desc.binary.size(),
            nullptr,
            DISPATCH_DATA_DESTRUCTOR_DEFAULT
        );
        if (data == nullptr) {
            core::log(core::LogLevel::error, "Metal could not copy the cooked shader binary.");
            return nullptr;
        }

        NSError* error = nil;
        id<MTLLibrary> library = [device_ newLibraryWithData:data error:&error];
        if (library == nil) {
            log_error("Metal could not load the cooked metallib.", error);
            return nullptr;
        }

        id<MTLFunction> function = [library newFunctionWithName:entry];
        if (function == nil) {
            core::log(core::LogLevel::error, "Metal could not find the requested cooked shader entry point.");
            return nullptr;
        }
        if (NSString* label = make_label(desc.debug_name)) {
            function.label = label;
        }
        return std::make_unique<MetalShaderModule>(
            desc.stage,
            library,
            function,
            std::vector<ShaderResourceBindingDesc>{desc.resources.begin(), desc.resources.end()},
            std::vector<MetalShaderResourceLocationDesc>{
                desc.metal_resource_locations.begin(),
                desc.metal_resource_locations.end()
            }
        );
    }

    [[nodiscard]] std::unique_ptr<ComputePipeline> create_compute_pipeline(
        const ComputePipelineDesc& desc
    ) override {
        if (!is_valid(desc)) {
            core::log(core::LogLevel::error, "VICE rejected an invalid compute pipeline description.");
            return nullptr;
        }
        auto* compute = dynamic_cast<MetalShaderModule*>(desc.compute_shader);
        if (compute == nullptr || compute->stage() != ShaderStage::compute) {
            core::log(
                core::LogLevel::error,
                "Metal compute pipelines require a Metal compute shader."
            );
            return nullptr;
        }
        auto built = metal_detail::build_compute_pipeline(
            device_,
            compute->function(),
            compute->resources(),
            compute->locations(),
            desc.thread_group_size
        );
        if (!built.success) {
            core::log(
                core::LogLevel::error,
                built.diagnostics.empty()
                    ? "Metal could not create the VICE compute pipeline."
                    : built.diagnostics
            );
            return nullptr;
        }
        return std::make_unique<MetalComputePipeline>(
            built.pipeline_state,
            make_label(desc.debug_name) ?: compute->function().name,
            std::move(built.layout),
            std::move(built.locations),
            built.thread_group_size
        );
    }

    [[nodiscard]] std::unique_ptr<GraphicsPipeline> create_graphics_pipeline(
        const GraphicsPipelineDesc& desc
    ) override {
        if (!is_valid(desc) || desc.vertex_shader->stage() != ShaderStage::vertex ||
            (desc.fragment_shader != nullptr &&
                desc.fragment_shader->stage() != ShaderStage::fragment)) {
            core::log(core::LogLevel::error, "VICE rejected an invalid graphics pipeline description.");
            return nullptr;
        }
        auto* vertex = dynamic_cast<MetalShaderModule*>(desc.vertex_shader);
        auto* fragment = desc.fragment_shader != nullptr
            ? dynamic_cast<MetalShaderModule*>(desc.fragment_shader)
            : nullptr;
        if (vertex == nullptr || (desc.fragment_shader != nullptr && fragment == nullptr)) {
            return nullptr;
        }
        const std::span<const ShaderResourceBindingDesc> fragment_resources = fragment != nullptr
            ? fragment->resources()
            : std::span<const ShaderResourceBindingDesc>{};

        PipelineLayout layout = compile_graphics_pipeline_layout(
            vertex->resources(),
            fragment_resources
        );
        if (!layout.valid) {
            core::log(
                core::LogLevel::error,
                "VICE rejected the graphics pipeline resource layout. " + layout.diagnostics
            );
            return nullptr;
        }
        MTLVertexDescriptor* vertex_descriptor = nil;
        std::vector<MetalVertexStreamInfo> vertex_streams;
        vertex_streams.reserve(desc.vertex_buffers.size());
        if (!desc.vertex_buffers.empty()) {
            vertex_descriptor = [[MTLVertexDescriptor alloc] init];
            for (std::size_t slot = 0; slot < desc.vertex_buffers.size(); ++slot) {
                const auto& stream = desc.vertex_buffers[slot];
                const NSUInteger buffer_index = metal_shader_converter_vertex_buffer_base + slot;
                if (buffer_index >= 31U) {
                    return nullptr;
                }
                auto* native_layout = vertex_descriptor.layouts[buffer_index];
                native_layout.stride = stream.stride;
                native_layout.stepFunction = stream.step_mode == VertexStepMode::per_instance
                    ? MTLVertexStepFunctionPerInstance
                    : MTLVertexStepFunctionPerVertex;
                native_layout.stepRate = stream.step_rate;
                vertex_streams.push_back(MetalVertexStreamInfo{
                    .stride = stream.stride,
                    .step_mode = stream.step_mode,
                    .step_rate = stream.step_rate,
                });

                for (const auto& attribute : stream.attributes) {
                    const NSUInteger attribute_index =
                        metal_shader_converter_vertex_attribute_base + attribute.shader_location;
                    const MTLVertexFormat format = vertex_format(attribute.format);
                    if (attribute_index >= 31U || format == MTLVertexFormatInvalid) {
                        return nullptr;
                    }
                    auto* native_attribute = vertex_descriptor.attributes[attribute_index];
                    native_attribute.format = format;
                    native_attribute.offset = attribute.offset;
                    native_attribute.bufferIndex = buffer_index;
                }
            }
        }

        MTLRenderPipelineDescriptor* native_desc = [[MTLRenderPipelineDescriptor alloc] init];
        native_desc.vertexFunction = vertex->function();
        native_desc.fragmentFunction = fragment != nullptr ? fragment->function() : nil;
        native_desc.vertexDescriptor = vertex_descriptor;
        if (desc.color_format != TextureFormat::undefined) {
            auto* color_attachment = native_desc.colorAttachments[0];
            color_attachment.pixelFormat = pixel_format(desc.color_format);
            if (!desc.write_alpha) {
                color_attachment.writeMask = MTLColorWriteMaskRed |
                    MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
            }
            if (desc.blend != BlendMode::opaque) {
                const bool transmission = desc.blend == BlendMode::colored_transmission;
                color_attachment.blendingEnabled = YES;
                color_attachment.sourceRGBBlendFactor = transmission
                    ? MTLBlendFactorOne : MTLBlendFactorSourceAlpha;
                color_attachment.destinationRGBBlendFactor = transmission
                    ? MTLBlendFactorSource1Color : MTLBlendFactorOneMinusSourceAlpha;
                color_attachment.rgbBlendOperation = MTLBlendOperationAdd;
                color_attachment.sourceAlphaBlendFactor = MTLBlendFactorOne;
                color_attachment.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
                color_attachment.alphaBlendOperation = MTLBlendOperationAdd;
            }
        }
        native_desc.depthAttachmentPixelFormat = pixel_format(desc.depth.format);
        if (NSString* label = make_label(desc.debug_name)) {
            native_desc.label = label;
        }
        NSError* error = nil;
        id<MTLRenderPipelineState> state = [device_ newRenderPipelineStateWithDescriptor:native_desc error:&error];
        if (state == nil) {
            log_error("Metal graphics pipeline creation failed.", error);
            return nullptr;
        }

        id<MTLDepthStencilState> depth_state = nil;
        if (desc.depth.format != TextureFormat::undefined) {
            MTLDepthStencilDescriptor* depth_desc = [[MTLDepthStencilDescriptor alloc] init];
            depth_desc.depthCompareFunction = desc.depth.test_enabled
                ? comparison_func(desc.depth.compare)
                : MTLCompareFunctionAlways;
            depth_desc.depthWriteEnabled = desc.depth.write_enabled;
            depth_state = [device_ newDepthStencilStateWithDescriptor:depth_desc];
            if (depth_state == nil) {
                core::log(core::LogLevel::error, "Metal could not create the VICE depth-stencil state.");
                return nullptr;
            }
        }

        return std::make_unique<MetalGraphicsPipeline>(
            state,
            depth_state,
            desc.topology,
            desc.cull_mode,
            desc.front_face,
            desc.color_format,
            desc.depth,
            std::move(layout),
            std::vector<MetalShaderResourceLocationDesc>{
                vertex->locations().begin(),
                vertex->locations().end()
            },
            fragment != nullptr
                ? std::vector<MetalShaderResourceLocationDesc>{
                    fragment->locations().begin(),
                    fragment->locations().end()
                }
                : std::vector<MetalShaderResourceLocationDesc>{},
            std::move(vertex_streams)
        );
    }


    bool query_acceleration_structure_build_sizes(
        const AccelerationStructureBuildDesc& desc,
        AccelerationStructureBuildSizes& sizes
    ) override {
        @autoreleasepool {
            sizes = {};
            if (!capabilities_.ray_tracing || !is_valid(desc)) {
                return false;
            }
            auto plan = metal::build_acceleration_structure_plan(
                device_,
                desc,
                resolve_metal_buffer_binding,
                resolve_metal_acceleration_structure
            );
            if (!plan) {
                if (!plan.diagnostics.empty()) {
                    core::log(core::LogLevel::error, plan.diagnostics);
        }
            return false;
        }
        auto result = metal::query_acceleration_structure_build_sizes(device_, plan);
        if (!result) {
            if (!result.diagnostics.empty()) {
                core::log(core::LogLevel::error, result.diagnostics);
            }
            return false;
        }
        sizes = result.sizes;
        return true;
            }
    }

    [[nodiscard]] std::unique_ptr<AccelerationStructure> create_acceleration_structure(
        const AccelerationStructureBuildDesc& desc,
        const AccelerationStructureBuildSizes& sizes
    ) override {
        @autoreleasepool {
            if (!capabilities_.ray_tracing || !is_valid(desc) || !is_valid(sizes)) {
                return nullptr;
            }
            auto plan = metal::build_acceleration_structure_plan(
                device_,
                desc,
                resolve_metal_buffer_binding,
                resolve_metal_acceleration_structure
            );
            if (!plan) {
                if (!plan.diagnostics.empty()) {
                    core::log(core::LogLevel::error, plan.diagnostics);
        }
            return nullptr;
        }
        auto resources = metal::allocate_acceleration_structure_resources(
            device_,
            plan,
            sizes
        );
        if (!resources) {
            if (!resources.diagnostics.empty()) {
                core::log(core::LogLevel::error, resources.diagnostics);
            }
            return nullptr;
        }
        return std::make_unique<MetalAccelerationStructure>(std::move(resources));
            }
    }

    [[nodiscard]] std::unique_ptr<CommandList> create_command_list() override {
        @autoreleasepool {
            id<MTLCommandBuffer> command_buffer = [command_queue_ commandBuffer];
            if (command_buffer == nil) {
                core::log(core::LogLevel::error, "Metal could not create a VICE command buffer.");
                return nullptr;
            }
            return std::make_unique<MetalCommandList>(device_, command_buffer);
        }
    }

    SubmissionId submit(std::unique_ptr<CommandList> command_list) override {
        @autoreleasepool {
            auto* metal_commands = dynamic_cast<MetalCommandList*>(command_list.get());
            if (metal_commands == nullptr || !metal_commands->valid()) {
                return invalid_submission;
            }
            if (!throttle_in_flight()) {
                return invalid_submission;
            }
            id<MTLCommandBuffer> command_buffer = metal_commands->native();
            metal_commands->begin_profile();
            [command_buffer commit];
            const SubmissionId submission = ++submitted_submission_;
            {
                std::lock_guard lock{submission_mutex_};
                in_flight_.push_back(InFlightSubmission{
                    .id = submission,
                    .command_buffer = (__bridge void*)command_buffer,
                    .commands = std::move(command_list),
                });
            }
            retire_completed_locked();
            return submission;
        }
    }

    [[nodiscard]] double submitted_gpu_seconds() const noexcept override {
        retire_completed_locked();
        std::lock_guard lock{submission_mutex_};
        return submitted_gpu_seconds_;
    }

    [[nodiscard]] std::optional<double> completed_gpu_seconds(SubmissionId id) const noexcept override {
        retire_completed_locked();
        std::lock_guard lock{submission_mutex_};
        return submission_timings_.seconds(id);
    }

    [[nodiscard]] SubmissionId completed_submission() const noexcept override {
        retire_completed_locked();
        return completed_submission_.load(std::memory_order_acquire);
    }

    bool wait_for_submission(const SubmissionId submission) override {
        if (submission == invalid_submission) {
            return false;
        }
        id<MTLCommandBuffer> command_buffer = nil;
        {
            std::lock_guard lock{submission_mutex_};
            if (submission <= completed_submission_.load(std::memory_order_relaxed)) {
                return !failed_submission(submission);
            }
            for (const auto& in_flight : in_flight_) {
                if (in_flight.id == submission) {
                    command_buffer = (__bridge id<MTLCommandBuffer>)in_flight.command_buffer;
                    break;
                }
            }
        }
        if (command_buffer == nil) {
            return submission <= completed_submission_.load(std::memory_order_acquire);
        }
        [command_buffer waitUntilCompleted];
        retire_completed_locked();
        return submission <= completed_submission_.load(std::memory_order_acquire) &&
            !failed_submission(submission);
    }

    bool wait_idle() override {
        SubmissionId latest = invalid_submission;
        {
            std::lock_guard lock{submission_mutex_};
            latest = submitted_submission_;
        }
        if (latest != invalid_submission && !wait_for_submission(latest)) {
            return false;
        }
        @autoreleasepool {
            id<MTLCommandBuffer> command_buffer = [command_queue_ commandBuffer];
            if (command_buffer == nil) {
                return false;
            }
            [command_buffer commit];
            [command_buffer waitUntilCompleted];
            retire_completed_locked();
            return [command_buffer status] == MTLCommandBufferStatusCompleted;
        }
    }

    [[nodiscard]] std::unique_ptr<Swapchain> create_swapchain(platform::Window& window) override {
        auto swapchain = std::make_unique<MetalSwapchain>(window, device_, command_queue_);
        if (!swapchain->valid()) {
            core::log(core::LogLevel::error, "Metal could not create a VICE swapchain.");
            return nullptr;
        }
        return swapchain;
    }

private:
    struct InFlightSubmission {
        SubmissionId id = invalid_submission;
        void* command_buffer = nullptr;
        std::unique_ptr<CommandList> commands;
    };

    [[nodiscard]] bool failed_submission(const SubmissionId submission) const noexcept {
        return failed_submission_ != invalid_submission && submission >= failed_submission_;
    }

    bool throttle_in_flight() {
        const auto limit = std::max(1U, capabilities_.recommended_frames_in_flight);
        while (true) {
            SubmissionId oldest = invalid_submission;
            {
                std::lock_guard lock{submission_mutex_};
                if (in_flight_.size() < limit) {
                    return true;
                }
                oldest = in_flight_.front().id;
            }
            if (!wait_for_submission(oldest)) {
                return false;
            }
        }
    }

    void retire_completed_locked() const {
        std::lock_guard lock{submission_mutex_};
        while (!in_flight_.empty()) {
            auto& front = in_flight_.front();
            id<MTLCommandBuffer> command_buffer =
                (__bridge id<MTLCommandBuffer>)front.command_buffer;
            const auto status = command_buffer.status;
            if (status != MTLCommandBufferStatusCompleted &&
                status != MTLCommandBufferStatusError) {
                break;
            }
            if (status == MTLCommandBufferStatusError) {
                core::log(core::LogLevel::error, "Metal command submission failed.");
                if (failed_submission_ == invalid_submission) {
                    failed_submission_ = front.id;
                }
            } else {
                const auto start = command_buffer.GPUStartTime;
                const auto end = command_buffer.GPUEndTime;
                submission_timings_.record(front.id, start, end);
                submitted_gpu_seconds_ += submission_timings_.seconds(front.id).value_or(0.0);
                if (auto* metal_commands = dynamic_cast<MetalCommandList*>(front.commands.get())) {
                    metal_commands->report_profile(front.id);
                }
            }
            completed_submission_.store(front.id, std::memory_order_release);
            in_flight_.pop_front();
        }
    }

    id<MTLDevice> device_ = nil;
    id<MTLCommandQueue> command_queue_ = nil;
    DeviceCapabilities capabilities_{};
    mutable std::mutex submission_mutex_;
    mutable std::deque<InFlightSubmission> in_flight_;
    mutable SubmissionTimings submission_timings_;
    mutable double submitted_gpu_seconds_ = 0.0;
    SubmissionId submitted_submission_ = invalid_submission;
    mutable std::atomic<SubmissionId> completed_submission_{invalid_submission};
    mutable SubmissionId failed_submission_ = invalid_submission;
};

} // namespace

namespace metal_detail {

id<MTLDevice> native_device(Device& device) noexcept {
    auto* metal = dynamic_cast<MetalDevice*>(&device);
    return metal != nullptr ? metal->native_device() : nil;
}

id<MTLCommandBuffer> native_command_buffer(CommandList& commands) noexcept {
    auto* metal = dynamic_cast<MetalCommandList*>(&commands);
    return metal != nullptr ? metal->native() : nil;
}

id<MTLTexture> native_texture(Texture& texture) noexcept {
    auto* metal = dynamic_cast<MetalTexture*>(&texture);
    return metal != nullptr ? metal->native() : nil;
}

bool end_encoders(CommandList& commands) noexcept {
    auto* metal = dynamic_cast<MetalCommandList*>(&commands);
    return metal != nullptr && metal->end_active_encoder();
}

} // namespace metal_detail

std::unique_ptr<Device> Device::create() {
    @autoreleasepool {
        auto device = std::make_unique<MetalDevice>();
        if (!device->valid()) {
            core::log(core::LogLevel::error, "VICE could not create a Metal device.");
            return nullptr;
        }
        return device;
    }
}

} // namespace vice::render
