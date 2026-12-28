#include <vice/render/rhi.hpp>

#include <cassert>
#include <memory>
#include <vector>

int main() {
    using namespace vice::render;

    auto device = Device::create();
    assert(device != nullptr);

    const auto capabilities = device->capabilities();
    assert(capabilities.recommended_frames_in_flight >= 2U);
    if (capabilities.hardware_ray_tracing) {
        assert(capabilities.ray_tracing);
    }

    constexpr std::uint32_t frames = 3U;
    std::vector<SubmissionId> submissions;
    submissions.reserve(frames);
    for (std::uint32_t index = 0; index < frames; ++index) {
        auto commands = device->create_command_list();
        assert(commands != nullptr);
        const auto submission = device->submit(std::move(commands));
        assert(submission != invalid_submission);
        submissions.push_back(submission);
    }

    for (const auto submission : submissions) {
        assert(device->wait_for_submission(submission));
        assert(device->completed_submission() >= submission);
    }
    assert(device->wait_idle());
    assert(device->completed_submission() >= submissions.back());
    return 0;
}
