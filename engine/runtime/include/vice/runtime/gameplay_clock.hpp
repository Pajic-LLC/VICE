#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <vice/core/time.hpp>

namespace vice::runtime {
// Call once after first presentation. Cold rendering and device setup
// predate the playback timeline. Leave queued input and tick phase intact.
inline void align_playback_clock(core::FrameClock& clock, bool synchronize,
                                 bool started, core::TimePoint ready) noexcept {
    if (synchronize && started) clock.reset(ready);
}

// Fractional ticks in billionths, so repeated slow frames retain their remainder.
class GameplayClock {
public:
    static constexpr double seconds_per_tick = 1.0 / 120.0;
    static constexpr auto max_frame = std::chrono::milliseconds{250};

    constexpr unsigned consume(std::chrono::nanoseconds elapsed) noexcept {
        const auto admitted = std::clamp(elapsed, std::chrono::nanoseconds::zero(),
            std::chrono::duration_cast<std::chrono::nanoseconds>(max_frame));
        phase_ += admitted.count() * 120;
        const auto ticks = static_cast<unsigned>(phase_ / 1000000000);
        phase_ %= 1000000000;
        return ticks;
    }

    // Distance from poll time to a completed tick boundary. This includes
    // fractional time carried into the next frame, even on a zero-tick poll.
    [[nodiscard]] constexpr std::chrono::nanoseconds tick_age(unsigned later_ticks) const noexcept {
        return std::chrono::nanoseconds{(phase_ + 1000000000LL * later_ticks) / 120};
    }

private:
    std::int64_t phase_ = 0;
};
} // namespace vice::runtime
