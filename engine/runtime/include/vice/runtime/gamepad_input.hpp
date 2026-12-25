#pragma once
#include <vice/core/time.hpp>
#include <vice/platform/gamepad.hpp>
#include <vice/runtime/module_api.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace vice::runtime {
// Keep the standalone C++ module SDK free of platform dependencies. Assert
// every duplicated bit position at the boundary that transports it.
#define VICE_PAD_ASSERT(name) static_assert(platform::gamepad_mask(platform::GamepadButton::name)==module::gamepad_mask(module::GamepadButton::name))
VICE_PAD_ASSERT(face_south);VICE_PAD_ASSERT(face_east);VICE_PAD_ASSERT(face_west);VICE_PAD_ASSERT(face_north);
VICE_PAD_ASSERT(left_shoulder);VICE_PAD_ASSERT(right_shoulder);VICE_PAD_ASSERT(dpad_up);VICE_PAD_ASSERT(dpad_down);
VICE_PAD_ASSERT(dpad_left);VICE_PAD_ASSERT(dpad_right);VICE_PAD_ASSERT(view);VICE_PAD_ASSERT(menu);
VICE_PAD_ASSERT(left_thumb);VICE_PAD_ASSERT(right_thumb);
#undef VICE_PAD_ASSERT

// Samples captured on the native host thread enter the same wall-clock
// boundaries as queued keyboard input. Edge bits accumulate until an accepted
// game update, and are never exposed again in frame/event callbacks.
class GamepadInput final {
public:
    static constexpr std::size_t capacity=128;
    void set_focus(bool focused) noexcept {
        if (focused==focused_) return;
        focused_=focused;
        reset();
    }
    [[nodiscard]] bool focused() const noexcept {return focused_;}
    [[nodiscard]] bool push(core::TimePoint time, platform::RawGamepad raw) noexcept {
        if (!focused_) return false;
        if (count_==capacity || (last_time_ && time<*last_time_)) {
            // A lost/ambiguous input sequence cancels, not invents a release.
            reset();
            return false;
        }
        last_time_=time;
        queue_[(head_+count_)%capacity]={time,raw};
        ++count_;
        return true;
    }
    void deliver_through(core::TimePoint end) noexcept {
        while (count_ && queue_[head_].time<=end) {
            consume(queue_[head_].raw);
            head_=(head_+1)%capacity;
            --count_;
        }
    }
    [[nodiscard]] module::GamepadSnapshot take_for_update() noexcept {
        if (sequence_!=std::numeric_limits<std::uint64_t>::max()) ++sequence_;
        state_.sequence=sequence_;
        const auto out=state_;
        state_.pressed=state_.released=0;
        // Expose at least one cancelled/unarmed update before a replacement
        // can rearm, even if a disconnect and its neutral replacement were
        // both observed while offline focus skipped solver updates.
        cancel_pending_=false;
        return out;
    }
    [[nodiscard]] module::GamepadSnapshot held_only() const noexcept {
        auto out=state_;
        out.pressed=out.released=0;
        return out;
    }
private:
    struct Sample {core::TimePoint time{};platform::RawGamepad raw{};};
    static constexpr std::uint32_t buttons_mask=(1U<<14U)-1U;
    void clear(bool connected) noexcept {
        state_={};
        state_.focused=focused_?1U:0U;
        state_.connected=connected?1U:0U;
        state_.sequence=sequence_;
    }
    void cancel() noexcept {
        cancel_pending_ |= state_.connected || state_.armed;
        clear(false);
    }
    void reset() noexcept {
        head_=count_=0;
        last_time_.reset();
        cancel();
    }
    void consume(platform::RawGamepad p) noexcept {
        if (!focused_ || !p.connected || !std::isfinite(p.left_x) || !std::isfinite(p.left_y) ||
            !std::isfinite(p.right_x) || !std::isfinite(p.right_y) || !std::isfinite(p.left_trigger) ||
            !std::isfinite(p.right_trigger)) {
            cancel();
            return;
        }
        p.buttons&=buttons_mask;
        p.left_x=std::clamp(p.left_x,-1.F,1.F);p.left_y=std::clamp(p.left_y,-1.F,1.F);
        p.right_x=std::clamp(p.right_x,-1.F,1.F);p.right_y=std::clamp(p.right_y,-1.F,1.F);
        p.left_trigger=std::clamp(p.left_trigger,0.F,1.F);p.right_trigger=std::clamp(p.right_trigger,0.F,1.F);
        if (!state_.armed) {
            clear(true);
            const bool neutral=p.buttons==0 &&
                std::hypot(p.left_x,p.left_y)<=.15F && std::hypot(p.right_x,p.right_y)<=.15F &&
                p.left_trigger<=.045F && p.right_trigger<=.045F;
            if (neutral && !cancel_pending_) state_.armed=1;
            return; // Never act on the connection/initial neutral sample.
        }
        state_.pressed|=p.buttons&~state_.buttons;
        state_.released|=state_.buttons&~p.buttons;
        state_.buttons=p.buttons;
        state_.left_x=p.left_x;state_.left_y=p.left_y;
        state_.right_x=p.right_x;state_.right_y=p.right_y;
        state_.left_trigger=p.left_trigger;state_.right_trigger=p.right_trigger;
    }
    std::array<Sample,capacity> queue_{};
    std::size_t head_=0,count_=0;
    std::optional<core::TimePoint> last_time_;
    module::GamepadSnapshot state_{};
    std::uint64_t sequence_=0;
    bool focused_=false,cancel_pending_=false;
};
} // namespace vice::runtime
