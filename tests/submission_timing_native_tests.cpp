#include <vice/render/telemetry.hpp>

#include <array>
#include <cmath>

#define CHECK(cond) do { if (!(cond)) return __LINE__; } while (false)

int main() {
    using namespace vice::render;
    auto gpu = instrument_device(Device::create());
    CHECK(gpu && gpu->valid());
    constexpr std::uint64_t n = 65536;
    auto source = gpu->create_buffer({.size=n, .usage=BufferUsage::copy_source, .memory=MemoryLocation::cpu_to_gpu});
    auto dest = gpu->create_buffer({.size=n, .usage=BufferUsage::copy_destination, .memory=MemoryLocation::gpu_to_cpu});
    CHECK(source && dest);
    CHECK(!gpu->completed_gpu_seconds(invalid_submission));
    const auto baseline = gpu->submitted_gpu_seconds();
    std::array<SubmissionId,3> ids{};
    for (auto& id : ids) {
        auto commands = gpu->create_command_list();
        CHECK(commands && commands->copy_buffer(*source, 0, *dest, 0, n));
        id = gpu->submit(std::move(commands));
        CHECK(id != invalid_submission);
    }
    CHECK(ids[0] < ids[1] && ids[1] < ids[2]);
    CHECK(gpu->wait_for_submission(ids.back()));
    double total = 0;
    for (auto id : ids) {
        const auto seconds = gpu->completed_gpu_seconds(id);
        if (gpu->backend() == Backend::metal) {
            CHECK(seconds && std::isfinite(*seconds) && *seconds >= 0.0);
            total += *seconds;
        } else {
            // The current D3D12 backend does not provide queue timestamp queries.
            CHECK(!seconds);
        }
    }
    CHECK(std::abs((gpu->submitted_gpu_seconds()-baseline) - total) < 1e-9);
    CHECK(!gpu->completed_gpu_seconds(ids.back()+1U));
    return 0;
}
