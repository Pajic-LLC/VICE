#include "../engine/runtime/src/tone_map_frame_constants.hpp"
#include <vice/render/constant_ring.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <iterator>
#include <memory>
#include <span>
#include <vector>

namespace {
using namespace vice;
using namespace vice::render;
using runtime::detail::ToneMapConstants;
using runtime::detail::upload_tone_map_frame_constants;

class CpuBuffer final : public Buffer {
public:
    explicit CpuBuffer(const BufferDesc& desc) : desc_(desc), bytes_(desc.size) {}
    std::uint64_t size() const noexcept override { return desc_.size; }
    BufferUsage usage() const noexcept override { return desc_.usage; }
    MemoryLocation memory_location() const noexcept override { return desc_.memory; }
    bool write(std::uint64_t offset, std::span<const std::byte> data) override {
        if (offset > bytes_.size() || data.size() > bytes_.size() - offset) return false;
        std::memcpy(bytes_.data() + offset, data.data(), data.size());
        return true;
    }
    bool read(std::uint64_t offset, std::span<std::byte> data) override {
        if (offset > bytes_.size() || data.size() > bytes_.size() - offset) return false;
        std::memcpy(data.data(), bytes_.data() + offset, data.size());
        return true;
    }
private:
    BufferDesc desc_;
    std::vector<std::byte> bytes_;
};

class CpuDevice final : public Device {
public:
    Backend backend() const noexcept override { return Backend::direct3d12; }
    DeviceCapabilities capabilities() const noexcept override { return {}; }
    std::unique_ptr<Buffer> create_buffer(const BufferDesc& desc) override {
        return std::make_unique<CpuBuffer>(desc);
    }
    std::unique_ptr<Texture> create_texture(const TextureDesc&) override { return {}; }
    std::unique_ptr<Sampler> create_sampler(const SamplerDesc&) override { return {}; }
    std::unique_ptr<ShaderModule> create_shader_module(const ShaderModuleDesc&) override { return {}; }
    std::unique_ptr<ShaderModule> create_shader_module(const ShaderBinaryDesc&) override { return {}; }
    std::unique_ptr<GraphicsPipeline> create_graphics_pipeline(const GraphicsPipelineDesc&) override { return {}; }
    std::unique_ptr<CommandList> create_command_list() override { return {}; }
    SubmissionId submit(std::unique_ptr<CommandList>) override { return invalid_submission; }
    SubmissionId completed_submission() const noexcept override { return invalid_submission; }
    bool wait_for_submission(SubmissionId) override { return false; }
    bool wait_idle() override { return false; }
    std::unique_ptr<Swapchain> create_swapchain(platform::Window&) override { return {}; }
};

ToneMapConstants read_constants(Buffer& slot) {
    ToneMapConstants values{};
    assert(slot.read(0U, std::as_writable_bytes(std::span{&values, 1})));
    return values;
}

bool equal(const ToneMapConstants& a, const ToneMapConstants& b) {
    return a.exposure == b.exposure && a.vignette_intensity == b.vignette_intensity &&
        a.vignette_inner == b.vignette_inner && a.vignette_outer == b.vignette_outer &&
        a.background_blur_pixels == b.background_blur_pixels &&
        std::equal(std::begin(a.blur_padding), std::end(a.blur_padding), std::begin(b.blur_padding)) &&
        a.contrast == b.contrast && a.saturation == b.saturation &&
        a.temperature == b.temperature && a.tint == b.tint &&
        std::equal(std::begin(a.lift), std::end(a.lift), std::begin(b.lift)) &&
        std::equal(std::begin(a.gamma), std::end(a.gamma), std::begin(b.gamma)) &&
        std::equal(std::begin(a.gain), std::end(a.gain), std::begin(b.gain));
}

} // namespace

int main() {
    static_assert(sizeof(ToneMapConstants) == 96U);
    CpuDevice device;
    auto ring = create_frame_buffered_uniform(device, sizeof(ToneMapConstants), "tone-map test");
    assert(ring);
    constexpr auto n = max_frames_in_flight;
    static_assert(n == 3U);

    // Reproduce the old live path: initialization writes just the current
    // slot, and no blur change means no subsequent upload. HDR * exposure
    // yields zero on the other two fresh allocations.
    const ToneMapConstants initial{};
    set_frame_upload_slot(0U);
    assert(upload_tone_map_frame_constants(*ring, initial));
    for (std::uint64_t i = 1; i < n; ++i) {
        set_frame_upload_slot(frame_upload_slot_for_index(i));
        assert(read_constants(ring->binding_buffer()).exposure == 0.0F);
    }

    // Use the actual production ring and production per-frame writer. Scene
    // resize preserves these buffers; frame slots rotate independently of
    // whether output extent/blur changed. Verify all slots across startup,
    // unchanged frames, changed exposure/vignette/blur/grade, and resize-like
    // continuation with unchanged parameters. Other slots remain untouched.
    ring = create_frame_buffered_uniform(device, sizeof(ToneMapConstants), "tone-map test");
    assert(ring);
    std::array<Buffer*, n> slots{};
    for (std::uint32_t i = 0; i < n; ++i) {
        set_frame_upload_slot(i);
        slots[i] = &ring->binding_buffer();
        for (std::uint32_t j = 0; j < i; ++j) assert(slots[j] != slots[i]);
    }
    ToneMapConstants requested{};
    for (std::uint64_t frame = 0; frame < 12; ++frame) {
        const auto slot = frame_upload_slot_for_index(frame);
        std::array<ToneMapConstants, n> before{};
        for (std::uint32_t i = 0; i < n; ++i) before[i] = read_constants(*slots[i]);
        if (frame == 4) {
            requested.exposure = 1.5F;
            requested.vignette_intensity = .25F;
            requested.background_blur_pixels = 4.0F;
            requested.contrast = 1.12F;
            requested.saturation = 0.88F;
            requested.temperature = 0.05F;
            requested.tint = -0.02F;
            requested.lift[0] = 0.01F;
            requested.gamma[1] = 0.95F;
            requested.gain[2] = 1.04F;
        } else if (frame == 8) {
            // A resize does not invalidate tone-map state, even if the next
            // frame has no change in settings. Setting changes afterwards
            // must propagate through every subsequent live slot again.
            assert(requested.exposure == 1.5F);
            assert(requested.contrast == 1.12F);
        } else if (frame == 9) {
            requested.background_blur_pixels = 0.0F;
            requested.exposure = 0.8F;
            requested.contrast = 1.06F;
            requested.saturation = 0.94F;
            requested.temperature = 0.035F;
            requested.tint = 0.0F;
            requested.lift[0] = 0.0F;
            requested.gamma[1] = 1.0F;
            requested.gain[2] = 1.0F;
        }
        set_frame_upload_slot(slot);
        assert(upload_tone_map_frame_constants(*ring, requested));
        assert(&ring->binding_buffer() == slots[slot]);
        assert(equal(read_constants(ring->binding_buffer()), requested));
        assert(read_constants(ring->binding_buffer()).exposure > 0.0F);
        for (std::uint32_t i = 0; i < n; ++i) {
            if (i != slot) assert(equal(read_constants(*slots[i]), before[i]));
        }
    }
    for (auto* slot : slots) assert(equal(read_constants(*slot), requested));
    set_frame_upload_slot(0U);
    return 0;
}
