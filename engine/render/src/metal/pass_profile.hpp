#pragma once

#import <Metal/Metal.h>

#include <vice/render/rhi.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace vice::render::metal {

// Opt-in diagnostic. Readback is appended to the work already being submitted.
// Keep its timing separate from an uninstrumented benchmark.
class PassProfile {
public:
    explicit PassProfile(id<MTLDevice> device) : device_{device} {
        if (std::getenv("VICE_METAL_PASS_PROFILE") == nullptr ||
            ![device supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary]) return;
        for (id<MTLCounterSet> counter in device.counterSets) {
            if (![counter.name isEqualToString:MTLCommonCounterSetTimestamp]) continue;
            MTLCounterSampleBufferDescriptor* desc = [MTLCounterSampleBufferDescriptor new];
            desc.counterSet = counter;
            desc.storageMode = MTLStorageModeShared;
            desc.sampleCount = sample_capacity;
            samples_ = [device newCounterSampleBufferWithDescriptor:desc error:nil];
            break;
        }
    }

    [[nodiscard]] bool enabled() const { return samples_ != nil; }

    void begin_render(MTLRenderPassDescriptor* desc, NSString* label) {
        if (!add(label, 4)) return;
        auto* attachment = desc.sampleBufferAttachments[0];
        attachment.sampleBuffer = samples_;
        attachment.startOfVertexSampleIndex = next_sample_ - 4;
        attachment.endOfVertexSampleIndex = next_sample_ - 3;
        attachment.startOfFragmentSampleIndex = next_sample_ - 2;
        attachment.endOfFragmentSampleIndex = next_sample_ - 1;
    }

    void begin_encoder(MTLComputePassDescriptor* desc, NSString* label) {
        if (add(label, 2)) attach(desc.sampleBufferAttachments[0]);
    }

    void begin_encoder(MTLAccelerationStructurePassDescriptor* desc, NSString* label) {
        if (add(label, 2)) attach(desc.sampleBufferAttachments[0]);
    }

    void draw(std::uint32_t vertices, std::uint32_t instances) {
        if (!active_) return;
        auto& row = rows_.back();
        ++row.direct;
        row.instances += instances;
        row.triangles += static_cast<std::uint64_t>(vertices / 3U) * instances;
    }

    void indirect(id<MTLBuffer> arguments, NSUInteger offset) {
        if (active_) pending_.push_back({arguments, offset});
    }

    void end_render(id<MTLCommandBuffer> commands) {
        if (!active_ || pending_.empty()) return;
        auto& row = rows_.back();
        row.indirect = pending_.size();
        // Group adjacent offsets in the same source buffer into a single copy.
        // Cluster batches commonly put tens of thousands of arguments in each range.
        row.arguments = [device_ newBufferWithLength:row.indirect * sizeof(IndexedIndirectDrawArguments)
            options:MTLResourceStorageModeShared];
        id<MTLBlitCommandEncoder> encoder = row.arguments == nil ? nil : [commands blitCommandEncoder];
        if (encoder == nil) {
            row.arguments = nil;
        } else {
            for (NSUInteger first = 0; first < pending_.size();) {
                const auto& item = pending_[first];
                NSUInteger end = first + 1;
                while (end < pending_.size() && pending_[end].buffer == item.buffer &&
                       pending_[end].offset == item.offset + (end - first) * sizeof(IndexedIndirectDrawArguments)) {
                    ++end;
                }
                [encoder copyFromBuffer:item.buffer sourceOffset:item.offset toBuffer:row.arguments
                    destinationOffset:first * sizeof(IndexedIndirectDrawArguments)
                    size:(end - first) * sizeof(IndexedIndirectDrawArguments)];
                first = end;
            }
            [encoder endEncoding];
        }
        pending_.clear();
    }

    void sample_start() {
        if (samples_ == nil) return;
        MTLTimestamp cpu;
        start_ = std::chrono::steady_clock::now();
        [device_ sampleTimestamps:&cpu gpuTimestamp:&gpu_start_];
    }

    void report(std::uint64_t submission) const {
        if (samples_ == nil || rows_.empty()) return;
        MTLTimestamp cpu, gpu_end;
        [device_ sampleTimestamps:&cpu gpuTimestamp:&gpu_end];
        const double elapsed_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start_).count();
        const double ms_per_tick = gpu_end > gpu_start_
            ? elapsed_ms / static_cast<double>(gpu_end - gpu_start_) : 0.0;
        NSData* data = [samples_ resolveCounterRange:NSMakeRange(0, next_sample_)];
        if (data.length != next_sample_ * sizeof(MTLCounterResultTimestamp)) return;
        const auto* samples = static_cast<const MTLCounterResultTimestamp*>(data.bytes);
        for (const auto& row : rows_) {
            const auto interval = [&](NSUInteger start) {
                const auto first = samples[start].timestamp;
                const auto last = samples[start + 1].timestamp;
                return last >= first && first != 0 && last != MTLCounterErrorValue
                    ? static_cast<double>(last - first) * ms_per_tick : -1.0;
            };
            std::uint64_t instances = row.instances, triangles = row.triangles;
            std::uint64_t executed = 0;
            if (row.arguments != nil) {
                const auto* args = static_cast<const IndexedIndirectDrawArguments*>(row.arguments.contents);
                for (NSUInteger i = 0; i < row.indirect; ++i) {
                    executed += args[i].instance_count != 0 && args[i].index_count != 0;
                    instances += args[i].instance_count;
                    triangles += static_cast<std::uint64_t>(args[i].index_count / 3U) * args[i].instance_count;
                }
            }
            std::fprintf(stderr, "VICE_METAL_PASS\t%llu\t%s\t%.6f\t%.6f\t%llu\t%lu\t%llu\t%llu\t%llu\t%d\n",
                static_cast<unsigned long long>(submission), row.label.UTF8String,
                interval(row.first), row.count == 4 ? interval(row.first + 2) : -1.0,
                static_cast<unsigned long long>(row.direct), row.indirect,
                static_cast<unsigned long long>(executed), static_cast<unsigned long long>(instances),
                static_cast<unsigned long long>(triangles), row.indirect == 0 || row.arguments != nil);
        }
    }

private:
    struct Row {
        NSString* label;
        NSUInteger first;
        NSUInteger count;
        std::uint64_t direct = 0;
        NSUInteger indirect = 0;
        std::uint64_t instances = 0;
        std::uint64_t triangles = 0;
        id<MTLBuffer> arguments = nil;
    };
    struct Indirect {
        id<MTLBuffer> buffer;
        NSUInteger offset;
    };

    bool add(NSString* label, NSUInteger count) {
        active_ = samples_ != nil && next_sample_ + count <= sample_capacity;
        if (!active_) return false;
        rows_.push_back({label ?: @"Unlabeled", next_sample_, count});
        next_sample_ += count;
        return true;
    }

    template<typename Attachment>
    void attach(Attachment* attachment) {
        attachment.sampleBuffer = samples_;
        attachment.startOfEncoderSampleIndex = next_sample_ - 2;
        attachment.endOfEncoderSampleIndex = next_sample_ - 1;
    }

    static constexpr NSUInteger sample_capacity = 512;
    id<MTLDevice> device_;
    id<MTLCounterSampleBuffer> samples_ = nil;
    std::vector<Row> rows_;
    std::vector<Indirect> pending_;
    NSUInteger next_sample_ = 0;
    MTLTimestamp gpu_start_ = 0;
    std::chrono::steady_clock::time_point start_{};
    bool active_ = false;
};

} // namespace vice::render::metal
