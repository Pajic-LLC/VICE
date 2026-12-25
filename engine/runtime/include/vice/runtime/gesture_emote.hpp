#pragma once
#include <vice/runtime/stick_chord.hpp>
#include <cstdint>

namespace vice::runtime::module {
// Game-neutral fixed-120-Hz visual gesture intent. Actual original authored
// intro/tap-return, seamless loop and recovery durations must be inspected by
// the consumer. No hardcoded rig ID, playback command, physics or audio.
enum class GesturePhase : std::uint8_t {idle,intro,loop,recover};
struct GestureTiming {
    std::uint32_t intro_ticks=0,loop_ticks=0,recover_ticks=0;
    bool reviewed_clips=false;
    [[nodiscard]] constexpr bool valid() const noexcept {
        return reviewed_clips&&intro_ticks>=1&&intro_ticks<=71&&recover_ticks>=1&&recover_ticks<=71&&
            intro_ticks+recover_ticks>=48&&intro_ticks+recover_ticks<=72&&loop_ticks>=1&&loop_ticks<=600;
    }
};
struct GestureIntent {
    GesturePhase phase=GesturePhase::idle;
    bool enter_phase=false,stop=false; // one-shot; never restart every update
    std::uint32_t phase_tick=0;
    // Recovery after a held loop needs the actual sampled source pose at
    // release; reported modulo tick is advisory to a reviewed authored blend.
    bool recover_from_loop=false;
    std::uint32_t release_loop_tick=0;
    [[nodiscard]] bool active() const noexcept{return phase!=GesturePhase::idle;}
};
class GestureEmote final {
    const GestureTiming timing_;
    GesturePhase phase_=GesturePhase::idle;
    std::uint32_t elapsed_=0,release_loop_tick_=0;
    bool tap_released_=false,recover_from_loop_=false;

    [[nodiscard]] GestureIntent current(bool enter=false,bool stop=false) const noexcept {
        return {phase_,enter,stop,elapsed_?elapsed_-1:0,recover_from_loop_,release_loop_tick_};
    }
    [[nodiscard]] GestureIntent enter(GesturePhase next) noexcept {phase_=next;elapsed_=1;return current(true);}
    [[nodiscard]] GestureIntent end() noexcept{
        const bool had=active();phase_=GesturePhase::idle;elapsed_=release_loop_tick_=0;
        tap_released_=recover_from_loop_=false;return current(false,had);
    }
public:
    explicit GestureEmote(GestureTiming timing={}) noexcept:timing_(timing){}
    [[nodiscard]] bool active() const noexcept{return phase_!=GesturePhase::idle;}
    [[nodiscard]] bool available() const noexcept{return timing_.valid();}
    // Call only on observed accepted game update. Rendering/duplicate reads
    // don't advance presentation. Ordinary movement/modal cancellation is
    // always allowed to immediately yield; graceful recovery is for genuine
    // chord release while the action remains eligible.
    [[nodiscard]] GestureIntent step(StickChordIntent c,bool eligible,bool interrupt=false) noexcept{
        if(!available()||!eligible||interrupt||c.cancelled)return end();
        if(!c.accepted_update)return current();
        switch(phase_){
            case GesturePhase::idle:
                if(c.chord_started&&c.chord_held)return enter(GesturePhase::intro);
                return current();
            case GesturePhase::intro:
                if(c.chord_released)tap_released_=true;
                if(!tap_released_&&!c.chord_held)return end(); // ambiguous loss
                if(elapsed_>=timing_.intro_ticks)return enter(tap_released_?GesturePhase::recover:GesturePhase::loop);
                ++elapsed_;return current();
            case GesturePhase::loop:
                if(c.chord_released){
                    recover_from_loop_=true;release_loop_tick_=elapsed_-1;
                    return enter(GesturePhase::recover);
                }
                if(!c.chord_held)return end();
                // Keep one loop cue across arbitrary hold length. Modulo
                // tick indicates phase only, never another start command.
                elapsed_=(elapsed_%timing_.loop_ticks)+1;
                return current();
            case GesturePhase::recover:
                if(elapsed_>=timing_.recover_ticks)return end();
                ++elapsed_;return current();
        }
        return end();
    }
};
} // namespace vice::runtime::module
