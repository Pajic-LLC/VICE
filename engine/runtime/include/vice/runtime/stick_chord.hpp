#pragma once
#include <vice/runtime/module_api.hpp>
#include <cstdint>
#include <limits>

// Game-neutral observed L3+R3 chord arbitration. No new ABI or native poller.
// Only the existing accepted-update GamepadSnapshot and a caller-supplied
// monotonic observed-update timestamp may authorize a gesture.
namespace vice::runtime::module {
inline constexpr std::uint32_t left_stick_click=gamepad_mask(GamepadButton::left_thumb);
inline constexpr std::uint32_t right_stick_click=gamepad_mask(GamepadButton::right_thumb);
inline constexpr std::uint32_t stick_click_mask=left_stick_click|right_stick_click;
inline constexpr std::uint64_t stick_chord_window_us=80'000;

// Relaxed timing is opt-in for a cosmetic gesture: a dropped render frame
// can put >80 ms between otherwise consecutive snapshot observations.
// Still require clean press edges, both held, uninterrupted focus and a
// neutral rearm. This cannot infer taps missed entirely by native polling.
enum class StickChordTiming : std::uint8_t { strict, cosmetic };

struct StickChordIntent {
    bool accepted_update=false,chord_started=false,chord_held=false,chord_released=false,cancelled=false;
    bool owns_sticks=false; // original stick actions must not consume raw edges
    std::uint32_t ordinary_pressed=0,ordinary_released=0,ordinary_held=0;
};
class StickChord final {
    enum class State : std::uint8_t {neutral,ready,pending,chord,ordinary};
    State state_=State::neutral;
    std::uint32_t first_=0;
    std::uint64_t at_=0,last_at_=0,last_sequence_=0;
    bool seen_=false;
    StickChordTiming timing_=StickChordTiming::strict;

    void disarm() noexcept {state_=State::neutral;first_=0;at_=0;}
    [[nodiscard]] StickChordIntent cancel(bool accepted) noexcept {
        disarm();return {.accepted_update=accepted,.cancelled=true,.owns_sticks=true};
    }
    [[nodiscard]] static StickChordIntent passthrough(std::uint32_t down,std::uint32_t up,std::uint32_t held) noexcept {
        return {.accepted_update=true,.ordinary_pressed=down,.ordinary_released=up,.ordinary_held=held};
    }
    [[nodiscard]] static StickChordIntent reserved() noexcept {return {.accepted_update=true,.owns_sticks=true};}
    [[nodiscard]] StickChordIntent start() noexcept {
        first_=0;state_=State::chord;
        return {.accepted_update=true,.chord_started=true,.chord_held=true,.owns_sticks=true};
    }
public:
    StickChord() noexcept = default;
    explicit StickChord(StickChordTiming timing) noexcept : timing_(timing) {}
    // Call only for explicit input-session replacement. A reconnect within a
    // session uses the neutral gate and never replays a synthetic release.
    void reset_input_session() noexcept {disarm();seen_=false;last_at_=last_sequence_=0;}
    [[nodiscard]] StickChordIntent step(const GamepadSnapshot& p,std::uint64_t observed_update_us,
        bool interrupt=false,bool allow_chord=true) noexcept {
        if(p.size<sizeof(GamepadSnapshot)||!p.sequence)return cancel(false);
        if(seen_){
            // More than one read in the same actual update cannot generate
            // another edge. Skipped snapshots and time reversal fail closed.
            if(p.sequence==last_sequence_&&observed_update_us==last_at_){
                if(interrupt||p.connected!=1||p.focused!=1||p.armed!=1)return cancel(false);
                return {};
            }
            if(p.sequence<=last_sequence_||last_sequence_==std::numeric_limits<std::uint64_t>::max()||
               p.sequence!=last_sequence_+1||observed_update_us<=last_at_){
                if(p.sequence>last_sequence_&&observed_update_us>last_at_){
                    last_sequence_=p.sequence;last_at_=observed_update_us;
                }
                return cancel(false);
            }
        }
        const auto window=timing_==StickChordTiming::cosmetic?160'000ULL:stick_chord_window_us;
        const auto max_observation=timing_==StickChordTiming::cosmetic?250'000ULL:stick_chord_window_us;
        const bool bounded_observation=seen_&&observed_update_us-last_at_<=max_observation;
        seen_=true;last_sequence_=p.sequence;last_at_=observed_update_us;
        if(interrupt||p.connected!=1||p.focused!=1||p.armed!=1)return cancel(true);
        const auto held=p.buttons&stick_click_mask,down=p.pressed&stick_click_mask,up=p.released&stick_click_mask;
        if(!allow_chord&&(state_==State::pending||state_==State::chord))return cancel(true);
        switch(state_){
            case State::neutral:
                if(!held&&!down)state_=State::ready; // ignore cancellation-release
                return reserved();
            case State::ready:
                if(!allow_chord){
                    // No reviewed/enabled gesture: immediately forward the
                    // observed ordinary clicks. Existing holds cannot later
                    // be stolen by a newly enabled chord.
                    if((held&~down)||(up&~down)||(held&up))return cancel(true);
                    if(held)state_=State::ordinary;
                    return passthrough(down,up,held);
                }
                if(!down){if(held||up)return cancel(true);return passthrough(0,0,0);}
                if(down==stick_click_mask){
                    // If both edges occurred between updates but not both
                    // remain held, temporal overlap is unobservable.
                    if(bounded_observation&&held==stick_click_mask&&!up)return start();
                    return cancel(true);
                }
                if(held==0&&up==down)return passthrough(down,up,0);
                if(held!=down||up)return cancel(true);
                if(!bounded_observation){
                    // Long unobserved interval: a single held press may
                    // remain ordinary, but cannot reserve a later chord.
                    state_=State::ordinary;return passthrough(down,0,held);
                }
                first_=down;at_=observed_update_us;state_=State::pending;
                return reserved();
            case State::pending: {
                const auto other=stick_click_mask^first_;
                if(up&first_){
                    if(!held&&!down&&up==first_){
                        const auto first=first_;first_=0;state_=State::ready;
                        return passthrough(first,up,0);
                    }
                    // Release plus another press in one accumulated sample:
                    // overlap/order cannot be inferred. No two actions.
                    return cancel(true);
                }
                if(!(held&first_)||(down&first_)||up)return cancel(true);
                if((held&other)!=(down&other))return cancel(true);
                if(observed_update_us-at_<=window){
                    if((down&other)&&held==stick_click_mask)return start();
                    return reserved();
                }
                // A lone/late press is ordinary, delayed up to the chord
                // window. Once forwarded, the chord cannot steal that hold.
                const auto ordinary=first_|down;first_=0;state_=State::ordinary;
                return passthrough(ordinary,up,held);
            }
            case State::chord:{
                if(up){disarm();return {.accepted_update=true,.chord_released=true,.owns_sticks=true};}
                if(held!=stick_click_mask||down)return cancel(true); // no fabricated release
                return {.accepted_update=true,.chord_held=true,.owns_sticks=true};
            }
            case State::ordinary:
                if(!held&&!down)state_=State::ready;
                return passthrough(down,up,held);
        }
        return cancel(true);
    }
};
} // namespace vice::runtime::module
