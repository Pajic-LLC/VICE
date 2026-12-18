#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vice::runtime {
// The launcher owns the authority decision. Networked and unidentified hosts
// never honor a module's transient presentation/slow-time request.
enum class SessionAuthority { unknown, offline_local, networked };
class OfflineFocus {
public:
    explicit OfflineFocus(SessionAuthority authority) noexcept : authority_{authority} {}
    [[nodiscard]] bool available() const noexcept {
        return authority_ == SessionAuthority::offline_local && focused_;
    }
    [[nodiscard]] bool active() const noexcept { return active_; }
    [[nodiscard]] float blur_pixels() const noexcept { return blur_; }
    void window_focused(bool value) noexcept {
        focused_ = value;
        if (!value) request(false, 0);
    }
    void request(bool held, float blur) noexcept {
        const bool value = available() && held;
        if (value != active_) { quarter_ = 0; active_ = value; }
        blur_ = value && std::isfinite(blur) ? std::clamp(blur, 0.0F, 6.0F) : 0.0F;
    }
    // Consume wall ticks, never change solver step size or bank deferred time.
    bool consume_fixed_wall_tick() noexcept {
        if (!active_) return true;
        quarter_ = (quarter_ + 1U) % 4U;
        return quarter_ == 0;
    }
private:
    SessionAuthority authority_;
    bool focused_ = true, active_ = false;
    unsigned quarter_ = 0;
    float blur_ = 0;
};
} // namespace vice::runtime
