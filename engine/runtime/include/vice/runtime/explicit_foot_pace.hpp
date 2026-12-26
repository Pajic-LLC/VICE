#pragma once
#include <algorithm>
#include <cstdint>

// Optional fixed-120Hz on-foot control policy. A game must explicitly route
// an unmodified, non-modal action here; no device enums, actions or engine IDs.
namespace vice::runtime::module::gameplay {
enum class FootPace : std::uint8_t { walk,jog,sprint };
struct PaceButton {bool held=false,pressed=false,released=false;};
class RepeatedPressPace {
    static constexpr unsigned tap_hold_limit=36,tap_gap_limit=48,sprint_timeout=54;
    unsigned held_ticks_=0,age_since_tap_=tap_gap_limit+1,sprint_left_=0;
    bool previous_held_=false,blocked_=false,press_admitted_=false;
    void forget() noexcept {held_ticks_=0;age_since_tap_=tap_gap_limit+1;sprint_left_=0;press_admitted_=false;}
public:
    void reset() noexcept {forget();previous_held_=blocked_=false;}
    // Explicitly cancel modal/context/device switches; held A must physically
    // release before it can be consumed by ordinary on-foot pace again.
    FootPace step(PaceButton in,bool eligible,bool moving) noexcept {
        if(!eligible){forget();previous_held_=in.held;blocked_=in.held;return FootPace::walk;}
        if(blocked_){if(!in.held){blocked_=false;previous_held_=false;}return FootPace::walk;}
        bool consistent=(in.pressed&&in.released&&!in.held&&!previous_held_)||
            (!in.pressed&&!in.released&&in.held==previous_held_)||
            (in.pressed&&!in.released&&in.held&&!previous_held_)||
            (in.released&&!in.pressed&&!in.held&&previous_held_);
        if(!consistent){forget();previous_held_=in.held;blocked_=in.held;return FootPace::walk;}
        if(age_since_tap_<=tap_gap_limit)++age_since_tap_;
        if(sprint_left_)--sprint_left_;
        if(!moving){age_since_tap_=tap_gap_limit+1;sprint_left_=0;}
        if(in.pressed){
            held_ticks_=0;press_admitted_=moving;
            if(moving&&age_since_tap_<=tap_gap_limit)sprint_left_=sprint_timeout;
        }
        if(in.held)held_ticks_=std::min(held_ticks_+1,tap_hold_limit+1);
        if(in.released){
            if(moving&&press_admitted_&&held_ticks_<=tap_hold_limit)age_since_tap_=0;
            else age_since_tap_=tap_gap_limit+1;
            press_admitted_=false;held_ticks_=0;
        }
        previous_held_=in.held;
        if(moving&&sprint_left_)return FootPace::sprint;
        return in.held?FootPace::jog:FootPace::walk;
    }
};
} // namespace vice::runtime::module::gameplay
