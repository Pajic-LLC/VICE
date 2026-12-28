#pragma once

#include <vice/render/dynamic_resolution.hpp>
#include <vice/render/rhi.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <string_view>

namespace vice::render {

void set_frame_upload_slot(std::uint32_t slot) noexcept;
[[nodiscard]] std::uint32_t frame_upload_slot() noexcept;
[[nodiscard]] std::uint32_t frame_upload_slot_for_index(std::uint64_t frame_index) noexcept;

// CPU-written uniform storage with one backing buffer per in-flight frame.
// Writes and bindings resolve to the current upload slot so a later frame
// cannot overwrite constants still referenced by an earlier submission.
class FrameBufferedBuffer final : public Buffer {
public:
    [[nodiscard]] static std::unique_ptr<FrameBufferedBuffer> create(
        Device& device,
        const BufferDesc& desc,
        std::uint32_t frames = max_frames_in_flight
    );

    [[nodiscard]] std::uint64_t size() const noexcept override;
    [[nodiscard]] BufferUsage usage() const noexcept override;
    [[nodiscard]] MemoryLocation memory_location() const noexcept override;
    bool write(std::uint64_t offset, std::span<const std::byte> data) override;
    bool read(std::uint64_t offset, std::span<std::byte> data) override;
    [[nodiscard]] Buffer& binding_buffer() noexcept override;
    [[nodiscard]] std::uint64_t binding_offset() const noexcept override;

    [[nodiscard]] std::uint32_t frames() const noexcept { return frames_; }
    [[nodiscard]] Buffer* slot_buffer(std::uint32_t slot) noexcept;

private:
    FrameBufferedBuffer() = default;

    std::unique_ptr<Buffer> slots_[max_frames_in_flight]{};
    std::uint32_t frames_ = max_frames_in_flight;
    std::uint64_t size_ = 0;
    BufferUsage usage_ = BufferUsage::none;
    MemoryLocation memory_ = MemoryLocation::cpu_to_gpu;
};

[[nodiscard]] std::unique_ptr<Buffer> create_frame_buffered_uniform(
    Device& device,
    std::uint64_t size,
    std::string_view debug_name
);

} // namespace vice::render
