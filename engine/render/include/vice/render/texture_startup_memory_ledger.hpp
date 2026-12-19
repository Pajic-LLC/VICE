#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>

namespace vice::render {

struct TextureStartupMemorySnapshot {
    std::uint64_t textures_committed = 0U;
    std::uint64_t encoded_file_bytes_committed = 0U; // Logical input volume, not memory.
    std::uint64_t peak_encoded_vector_capacity_bytes = 0U;
    std::uint64_t retained_texel_capacity_bytes = 0U;
    std::uint64_t retained_descriptor_capacity_bytes = 0U;
    std::uint64_t peak_catalog_and_decode_capacity_bytes = 0U;
    std::uint64_t upload_samples = 0U; // successful native staging observations
    std::uint64_t conversion_samples = 0U; // successful conventional CPU-side mip writes
    std::uint64_t peak_cpu_upload_conversion_capacity_bytes = 0U;
    std::uint64_t peak_backend_upload_staging_requested_bytes = 0U;
    std::optional<std::uint64_t> backend_allocated_before_catalog;
    std::optional<std::uint64_t> backend_allocated_after_catalog;
    std::optional<std::uint64_t> backend_allocated_after_first_residency;
    std::optional<std::uint64_t> peak_backend_allocated_at_upload_sample;
    bool counter_saturated = false;
};

// The opt-in caller owns this accumulator for one startup and leaves it out
// of the normal path. Capacity counters omit allocator overhead, filesystem
// cache, and unobserved transient allocations. Backend/staging counters can
// overlap with one another and with process physical-footprint measurements.
class TextureStartupMemoryLedger final {
public:
    void before_catalog(std::optional<std::uint64_t> allocated) noexcept {
        snapshot_.backend_allocated_before_catalog = allocated;
    }

    void after_catalog(std::optional<std::uint64_t> allocated) noexcept {
        snapshot_.backend_allocated_after_catalog = allocated;
    }

    void after_first_residency(std::optional<std::uint64_t> allocated) noexcept {
        snapshot_.backend_allocated_after_first_residency = allocated;
    }

    // Each simultaneously live allocation is supplied once. For a moved
    // backing allocation, the encoded and decoded ownership roles must not
    // overlap at one checkpoint.
    void observe_decode(
        std::uint64_t encoded_capacity,
        std::uint64_t distinct_decoded_texel_capacity,
        std::uint64_t decoded_descriptor_capacity
    ) noexcept {
        snapshot_.peak_encoded_vector_capacity_bytes =
            std::max(snapshot_.peak_encoded_vector_capacity_bytes, encoded_capacity);
        const auto catalog = add(snapshot_.retained_texel_capacity_bytes,
                                 snapshot_.retained_descriptor_capacity_bytes);
        const auto decode = add(add(encoded_capacity, distinct_decoded_texel_capacity),
                                decoded_descriptor_capacity);
        snapshot_.peak_catalog_and_decode_capacity_bytes =
            std::max(snapshot_.peak_catalog_and_decode_capacity_bytes, add(catalog, decode));
    }

    // Once per successful catalog insertion, after temporary owners are gone.
    void commit_texture(
        std::uint64_t encoded_file_bytes,
        std::uint64_t retained_texel_capacity,
        std::uint64_t retained_descriptor_capacity
    ) noexcept {
        observe_decode(0U, retained_texel_capacity, retained_descriptor_capacity);
        snapshot_.textures_committed = add(snapshot_.textures_committed, 1U);
        snapshot_.encoded_file_bytes_committed = add(snapshot_.encoded_file_bytes_committed, encoded_file_bytes);
        snapshot_.retained_texel_capacity_bytes = add(snapshot_.retained_texel_capacity_bytes, retained_texel_capacity);
        snapshot_.retained_descriptor_capacity_bytes =
            add(snapshot_.retained_descriptor_capacity_bytes, retained_descriptor_capacity);
    }

    // A runtime conversion sample isn't proof of native staging allocation.
    void observe_conversion(std::uint64_t capacity) noexcept {
        snapshot_.conversion_samples = add(snapshot_.conversion_samples, 1U);
        snapshot_.peak_cpu_upload_conversion_capacity_bytes =
            std::max(snapshot_.peak_cpu_upload_conversion_capacity_bytes, capacity);
    }

    // The native backend reports its actual staging request, after pitch
    // padding; a whole-device allocation sample isn't a staging-only number.
    void observe_upload(
        std::uint64_t conversion_capacity,
        std::uint64_t backend_staging_request_bytes,
        std::optional<std::uint64_t> backend_allocated
    ) noexcept {
        snapshot_.upload_samples = add(snapshot_.upload_samples, 1U);
        snapshot_.peak_cpu_upload_conversion_capacity_bytes =
            std::max(snapshot_.peak_cpu_upload_conversion_capacity_bytes, conversion_capacity);
        snapshot_.peak_backend_upload_staging_requested_bytes =
            std::max(snapshot_.peak_backend_upload_staging_requested_bytes, backend_staging_request_bytes);
        auto& peak = snapshot_.peak_backend_allocated_at_upload_sample;
        if (backend_allocated && (!peak || *backend_allocated > *peak)) peak = backend_allocated;
    }

    [[nodiscard]] const TextureStartupMemorySnapshot& snapshot() const noexcept { return snapshot_; }

private:
    [[nodiscard]] std::uint64_t add(std::uint64_t left, std::uint64_t right) noexcept {
        constexpr auto limit = std::numeric_limits<std::uint64_t>::max();
        if (right > limit - left) {
            snapshot_.counter_saturated = true;
            return limit;
        }
        return left + right;
    }

    TextureStartupMemorySnapshot snapshot_;
};

// Synchronous opt-in observation for one conventional CPU->GPU mip write.
// Texture identity is only a lifetime-bound in-thread discriminator. It is
// never reported. No scope is created for ordinary uploads.
class ScopedTextureStartupUploadObservation final {
public:
    ScopedTextureStartupUploadObservation(
        const void* const texture,
        const std::uint32_t mip_level,
        TextureStartupMemoryLedger& ledger,
        const std::uint64_t cpu_conversion_capacity
    ) noexcept
        : previous_{current_}, texture_{texture}, mip_level_{mip_level},
          ledger_{ledger}, cpu_conversion_capacity_{cpu_conversion_capacity} {
        current_ = this;
    }

    ~ScopedTextureStartupUploadObservation() { current_ = previous_; }
    ScopedTextureStartupUploadObservation(const ScopedTextureStartupUploadObservation&) = delete;
    ScopedTextureStartupUploadObservation& operator=(const ScopedTextureStartupUploadObservation&) = delete;

    [[nodiscard]] static ScopedTextureStartupUploadObservation* current_for(
        const void* const texture, const std::uint32_t mip_level
    ) noexcept {
        auto* const scope = current_;
        return scope && !scope->finished_ && texture && scope->texture_ == texture &&
                scope->mip_level_ == mip_level ? scope : nullptr;
    }

    // Called only when a native staging allocation and its CPU view exist.
    // A second event under the same scope is ambiguous: do not claim a
    // one-buffer request maximum for a different/changed upload contract.
    void note_native_staging_request(
        const std::uint64_t requested_bytes,
        const std::optional<std::uint64_t> device_allocated
    ) noexcept {
        if (finished_ || requested_bytes == 0U) return;
        if (staging_request_) {
            ambiguous_ = true;
            return;
        }
        staging_request_ = requested_bytes;
        device_sample_ = device_allocated;
    }

    void finish(const bool completed_synchronous_write) noexcept {
        if (finished_) return;
        finished_ = true;
        if (!completed_synchronous_write) return;
        ledger_.observe_conversion(cpu_conversion_capacity_);
        if (!ambiguous_ && staging_request_) {
            ledger_.observe_upload(cpu_conversion_capacity_, *staging_request_, device_sample_);
        }
    }

private:
    static inline thread_local ScopedTextureStartupUploadObservation* current_ = nullptr;
    ScopedTextureStartupUploadObservation* previous_;
    const void* texture_;
    std::uint32_t mip_level_;
    TextureStartupMemoryLedger& ledger_;
    std::uint64_t cpu_conversion_capacity_;
    std::optional<std::uint64_t> staging_request_;
    std::optional<std::uint64_t> device_sample_;
    bool ambiguous_ = false;
    bool finished_ = false;
};

} // namespace vice::render
