#include <vice/runtime/gameplay_input.hpp>
#include <vice/runtime/gameplay_clock.hpp>
#include <vice/runtime/profile.hpp>

#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>

namespace {

void require(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "VICE runtime profile test failed: " << message << '\n';
    std::exit(1);
}

} // namespace

int main() {
    using namespace vice::runtime;

    using namespace std::chrono_literals;
    GameplayClock clock;
    require(clock.consume(212ms) == 25, "slow frame advances full physics and control interval");
    require(clock.consume(38ms) == 5, "fractional time survives frame boundaries");
    require(clock.consume(800ms) == 30, "pause catch-up is bounded");
    require(clock.consume(-1ms) == 0, "negative interval ignored");
    unsigned ticks = 0;
    for (int i = 0; i < 1000; ++i) ticks += clock.consume(1ms);
    require(ticks == 120, "fast cadence does not overstep or lose time");

    // A 50 ms movement inside one slow render must survive as six ticks.
    // Also replay with fractional, high-refresh and irregular poll intervals.
    const auto held_ticks = [](std::initializer_list<std::chrono::milliseconds> polls) {
        GameplayClock stepper;
        GameplayInput input;
        vice::core::TimePoint now{};
        bool down = false;
        unsigned held = 0;
        for (const auto duration : polls) {
            const auto end = now + duration;
            for (const auto time : {53ms, 103ms}) {
                const auto at = vice::core::TimePoint{} + time;
                if (now < at && at <= end)
                    input.push(vice::platform::Event{vice::platform::KeyEvent{
                        .key = vice::platform::Key::w, .pressed = time == 53ms}, at});
            }
            const unsigned steps = stepper.consume(duration);
            for (unsigned step = 0; step < steps; ++step) {
                const auto age = stepper.tick_age(steps - step - 1);
                input.deliver_through(end - std::chrono::duration_cast<vice::core::TimeDuration>(age),
                    [&](const auto& event) { down = std::get<vice::platform::KeyEvent>(event.payload).pressed; });
                held += down ? 1U : 0U;
            }
            now = end;
        }
        return held;
    };
    require(held_ticks({200ms}) == 6, "press and release during one slow frame");
    require(held_ticks({50ms, 3ms, 2ms, 45ms, 3ms, 97ms}) == 6, "events survive zero-tick frames");
    require(held_ticks({17ms, 20ms, 24ms, 72ms, 67ms}) == 6, "irregular input cadence");
    require(held_ticks({800ms}) == 0, "expired tap does not move after a pause");

    RuntimeProfileHistory history;
    require(history.size() == 0U, "new history empty");
    require(history.snapshot().count == 0U, "empty snapshot");

    for (std::uint64_t frame = 1U; frame <= 125U; ++frame) {
        history.push(RuntimeFrameProfileSample{
            .frame_index = frame,
            .frame_seconds = static_cast<double>(frame) / 1000.0,
            .update_seconds = static_cast<double>(frame) / 2000.0,
            .render_seconds = static_cast<double>(frame) / 4000.0,
        });
    }

    require(history.size() == runtime_profile_frame_capacity, "history is bounded");
    const auto window = history.snapshot();
    require(window.count == runtime_profile_frame_capacity, "snapshot is bounded");
    require(window.frames[0].frame_index == 6U, "oldest frame evicted");
    require(window.frames[window.count - 1U].frame_index == 125U, "newest frame retained");
    require(window.frames[0].frame_seconds == 0.006, "frame seconds retained");
    require(window.frames[0].update_seconds == 0.003, "update seconds retained");
    require(window.frames[0].render_seconds == 0.0015, "render seconds retained");

    history.push(RuntimeFrameProfileSample{
        .frame_index = 126U,
        .frame_seconds = -1.0,
        .update_seconds = std::numeric_limits<double>::infinity(),
        .render_seconds = std::numeric_limits<double>::quiet_NaN(),
    });
    const auto sanitized = history.snapshot();
    const auto& last = sanitized.frames[sanitized.count - 1U];
    require(last.frame_index == 126U, "sanitized frame retained");
    require(last.frame_seconds == 0.0, "negative timing sanitized");
    require(last.update_seconds == 0.0, "infinite timing sanitized");
    require(last.render_seconds == 0.0, "NaN timing sanitized");

    history.clear();
    require(history.size() == 0U, "clear history");
    require(history.snapshot().count == 0U, "clear snapshot");
    require(measure_cadence(history.snapshot()).frames_per_second == 0, "empty cadence");
    for (unsigned i = 0; i < 18; ++i) history.push({i, 0.015625});
    history.push({19, 0.5});
    history.push({20, 1.0});
    const auto cadence = measure_cadence(history.snapshot());
    require(cadence.p95_seconds == 0.5, "nearest rank includes unclamped stalls");
    require(cadence.frames_per_second == 20.0 / (18 * 0.015625 + 1.5), "elapsed time weighted");
    return 0;
}
