#include <vice/render/submission_timings.hpp>
#include "../engine/runtime/src/frame_timing_queue.hpp"

#include <limits>
#include <vector>

#define CHECK(cond) do { if (!(cond)) return __LINE__; } while (false)

int main() {
    using namespace vice::render;
    SubmissionTimings timings;
    timings.record(2, 1.0, 1.5);
    timings.record(3, 2.0, 2.0625);
    timings.record(4, 3.0, 3.03125);
    CHECK(timings.seconds(2) == 0.5 && timings.seconds(3) == 0.0625);
    CHECK(!timings.seconds(0) && !timings.seconds(1) && !timings.seconds(5));
    timings.record(5, 4.0, 4.0);
    CHECK(timings.seconds(5) == 0.0); // A genuine zero differs from no sample.
    timings.record(6, 2.0, 1.0);
    CHECK(!timings.seconds(6));
    timings.record(7, 1.0, std::numeric_limits<double>::infinity());
    CHECK(!timings.seconds(7));
    struct Row { SubmissionId submission{}; unsigned frame{}; };
    vice::runtime::detail::FrameTimingQueue<Row> queue;
    std::vector<unsigned> output;
    std::vector<std::optional<double>> measured;
    const auto emit = [&](const Row& r, std::optional<double> seconds) {
        output.push_back(r.frame); measured.push_back(seconds);
    };
    const auto get = [&](SubmissionId id) { return timings.seconds(id); };
    queue.push({2,1}, emit);
    queue.push({3,2}, emit);
    queue.poll(1, get, emit);
    CHECK(output.empty()); // No premature zero in the current CPU row.
    queue.push({4,3}, emit);
    queue.poll(3, get, emit); // Two retirements together; no sum/difference.
    CHECK((output == std::vector<unsigned>{1,2}));
    CHECK(measured[0] == 0.5 && measured[1] == 0.0625);
    queue.push({5,4}, emit);
    queue.push({6,5}, emit);
    queue.poll(6, get, emit, true);
    CHECK(output.size() == 5 && measured[2] == 0.03125 && measured[3] == 0.0 && !measured[4]);
    timings.record(2 + SubmissionTimings::capacity, 3, 3.25);
    CHECK(!timings.seconds(2) && timings.seconds(2 + SubmissionTimings::capacity) == 0.25);
    for (unsigned i = 0; i <= queue.capacity; ++i) queue.push({200U+i, 10U+i}, emit);
    CHECK(output.size() == 6 && output.back() == 10 && !measured.back());
    queue.poll(6, get, emit, true); // Existing shutdown synchronization failed: missing, never invented.
    CHECK(output.size() == 6U+queue.capacity && output.back() == 10U+queue.capacity && !measured.back());
    return 0;
}
