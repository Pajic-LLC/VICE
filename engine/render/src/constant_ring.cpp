#include <vice/render/constant_ring.hpp>

#include <algorithm>
#include <array>
#include <utility>

namespace vice::render {
namespace {

thread_local std::uint32_t current_frame_upload_slot = 0U;

} // namespace

void set_frame_upload_slot(const std::uint32_t slot) noexcept {
    current_frame_upload_slot = slot % max_frames_in_flight;
}

std::uint32_t frame_upload_slot() noexcept {
    return current_frame_upload_slot;
}

std::uint32_t frame_upload_slot_for_index(const std::uint64_t frame_index) noexcept {
    return static_cast<std::uint32_t>(frame_index % max_frames_in_flight);
}

std::unique_ptr<FrameBufferedBuffer> FrameBufferedBuffer::create(
    Device& device,
    const BufferDesc& desc,
    const std::uint32_t frames
) {
    if (!is_valid(desc) || desc.memory != MemoryLocation::cpu_to_gpu ||
        !has_usage(desc.usage, BufferUsage::uniform) || frames == 0U ||
        frames > max_frames_in_flight) {
        return nullptr;
    }

    auto ring = std::unique_ptr<FrameBufferedBuffer>(new FrameBufferedBuffer());
    ring->frames_ = frames;
    ring->size_ = desc.size;
    ring->usage_ = desc.usage;
    ring->memory_ = desc.memory;
    for (std::uint32_t index = 0; index < frames; ++index) {
        ring->slots_[index] = device.create_buffer(desc);
        if (!ring->slots_[index]) {
            return nullptr;
        }
    }
    return ring;
}

std::uint64_t FrameBufferedBuffer::size() const noexcept {
    return size_;
}

BufferUsage FrameBufferedBuffer::usage() const noexcept {
    return usage_;
}

MemoryLocation FrameBufferedBuffer::memory_location() const noexcept {
    return memory_;
}

bool FrameBufferedBuffer::write(const std::uint64_t offset, const std::span<const std::byte> data) {
    auto* buffer = slot_buffer(frame_upload_slot());
    return buffer != nullptr && buffer->write(offset, data);
}

bool FrameBufferedBuffer::read(const std::uint64_t offset, const std::span<std::byte> data) {
    auto* buffer = slot_buffer(frame_upload_slot());
    return buffer != nullptr && buffer->read(offset, data);
}

Buffer& FrameBufferedBuffer::binding_buffer() noexcept {
    auto* buffer = slot_buffer(frame_upload_slot());
    return buffer != nullptr ? *buffer : static_cast<Buffer&>(*this);
}

std::uint64_t FrameBufferedBuffer::binding_offset() const noexcept {
    return 0U;
}

Buffer* FrameBufferedBuffer::slot_buffer(const std::uint32_t slot) noexcept {
    if (frames_ == 0U) return nullptr;
    return slots_[slot % frames_].get();
}

std::unique_ptr<Buffer> create_frame_buffered_uniform(
    Device& device,
    const std::uint64_t size,
    const std::string_view debug_name
) {
    return FrameBufferedBuffer::create(
        device,
        BufferDesc{
            .size = size,
            .usage = BufferUsage::uniform,
            .memory = MemoryLocation::cpu_to_gpu,
            .debug_name = debug_name,
        }
    );
}

} // namespace vice::render
