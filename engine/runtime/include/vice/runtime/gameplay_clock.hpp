#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>

namespace vice::runtime {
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

private:
    std::int64_t phase_ = 0;
};
} // namespace vice::runtime
