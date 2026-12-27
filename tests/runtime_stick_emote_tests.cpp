#ifdef NDEBUG
#undef NDEBUG // These checks must also execute in Release CI.
#endif
#include <initializer_list>
#include <vice/runtime/gesture_emote.hpp>
#include <cassert>
#include <cstdint>
using namespace vice::runtime::module;

namespace {
constexpr auto L=left_stick_click,R=right_stick_click,B=stick_click_mask;
struct Feed {
    StickChord chord;
    GamepadSnapshot state;
    std::uint64_t at=0;
    explicit Feed(StickChordTiming timing=StickChordTiming::strict): chord(timing){state.connected=state.focused=state.armed=1;}
    StickChordIntent sample(std::uint32_t buttons,std::uint64_t elapsed=8333,bool interrupted=false,bool allow_chord=true) {
        state.pressed=buttons&~state.buttons;state.released=state.buttons&~buttons;
        state.buttons=buttons;++state.sequence;at+=elapsed;
        return chord.step(state,at,interrupted,allow_chord);
    }
};
void neutral_and_chord(){
    Feed f;
    auto x=f.sample(B);assert(x.owns_sticks&&!x.chord_started&&!x.ordinary_pressed);
    (void)f.sample(0);
    x=f.sample(L);assert(x.owns_sticks&&!x.chord_started&&!x.ordinary_pressed);
    x=f.sample(B,79'999);assert(x.chord_started&&x.chord_held&&x.owns_sticks&&!x.ordinary_pressed);
    for(int n=0;n<240;++n){x=f.sample(B);assert(!x.chord_started&&x.chord_held&&!x.ordinary_pressed&&!x.ordinary_held);}
    x=f.sample(R);assert(x.chord_released&&x.owns_sticks&&!x.ordinary_released);
    x=f.sample(R);assert(!x.chord_released&&x.owns_sticks&&!x.ordinary_held);
    (void)f.sample(0);
    x=f.sample(R);assert(x.owns_sticks);
    x=f.sample(0);assert(x.ordinary_pressed==R&&x.ordinary_released==R&&!x.chord_started);
}
void lone_and_late(){
    Feed f;(void)f.sample(0);
    assert(f.sample(L).owns_sticks);
    auto x=f.sample(L,80'001);
    assert(x.ordinary_pressed==L&&x.ordinary_held==L&&!x.chord_started);
    x=f.sample(B);assert(x.ordinary_pressed==R&&x.ordinary_held==B&&!x.chord_started);
    x=f.sample(B);assert(!x.ordinary_pressed&&x.ordinary_held==B);
    x=f.sample(0);assert(x.ordinary_released==B);
    assert(f.sample(B).chord_started);
    Feed exact;(void)exact.sample(0);(void)exact.sample(R);
    assert(exact.sample(B,80'000).chord_started);
    Feed late;(void)late.sample(0);(void)late.sample(R);
    x=late.sample(B,80'001);
    assert(x.ordinary_pressed==B&&!x.chord_started);
    Feed sparse;(void)sparse.sample(0);
    x=sparse.sample(B,80'001);
    assert(x.cancelled&&!x.chord_started&&!x.ordinary_pressed);
    (void)sparse.sample(0);
    x=sparse.sample(L,80'001);
    assert(x.ordinary_pressed==L&&x.ordinary_held==L&&!x.chord_started);
    x=sparse.sample(B);
    assert(x.ordinary_pressed==R&&!x.chord_started);
    Feed ambiguous;(void)ambiguous.sample(0);
    ambiguous.state.sequence++;ambiguous.at+=8333;
    ambiguous.state.pressed=B;ambiguous.state.released=B;
    x=ambiguous.chord.step(ambiguous.state,ambiguous.at);
    assert(x.cancelled&&!x.chord_started&&!x.ordinary_pressed&&!x.ordinary_released);
}
void cosmetic_slow_frames(){
    constexpr auto cosmetic=StickChordTiming::cosmetic;
    // Slow outer frames can place two clean transitions on one observed sample.
    // Test boundaries, normal rates and measured slow-frame intervals.
    for(auto dt:{8'333ULL,16'667ULL,80'001ULL,100'000ULL,146'940ULL,250'000ULL}){
        Feed f(cosmetic);(void)f.sample(0);
        auto x=f.sample(B,dt);assert(x.chord_started&&x.chord_held&&x.owns_sticks);
        assert(!x.ordinary_pressed);
        x=f.sample(0,dt);assert(x.chord_released&&!x.ordinary_released);
        (void)f.sample(0);assert(f.sample(B,dt).chord_started);
    }
    for(const auto first:{L,R}){
        for(auto stagger:{8'333ULL,80'001ULL,133'000ULL,160'000ULL}){
            Feed f(cosmetic);(void)f.sample(0);
            auto x=f.sample(first,150'000);assert(x.owns_sticks&&!x.chord_started);
            x=f.sample(B,stagger);assert(x.chord_started&&x.chord_held);
            for(int i=0;i<100;++i){x=f.sample(B);assert(x.chord_held&&!x.chord_started);}
            x=f.sample(first);assert(x.chord_released);
            x=f.sample(B);assert(!x.chord_started&&!x.chord_held); // no release/repress double-fire
            (void)f.sample(0);assert(f.sample(B).chord_started);
        }
        Feed late(cosmetic);(void)late.sample(0);(void)late.sample(first);
        auto x=late.sample(B,160'001);assert(x.ordinary_pressed==B&&!x.chord_started);
        Feed ordinary(cosmetic);(void)ordinary.sample(0);(void)ordinary.sample(first);
        x=ordinary.sample(0);assert(x.ordinary_pressed==first&&x.ordinary_released==first);
    }
    Feed f(cosmetic);(void)f.sample(0);
    auto x=f.sample(B,250'001);assert(x.cancelled&&!x.chord_started);
    (void)f.sample(0);x=f.sample(B);assert(x.chord_started);
    f.state.focused=0;x=f.sample(B);assert(x.cancelled&&!x.chord_released);
    f.state.focused=1;x=f.sample(B);assert(!x.chord_started);
    (void)f.sample(0);f.state.sequence+=1;x=f.sample(B);assert(x.cancelled&&!x.chord_started);
    (void)f.sample(0);x=f.sample(B,16'667,false,false);assert(!x.chord_started&&x.ordinary_pressed==B);
    f.chord.reset_input_session();assert(!f.sample(B).chord_started);
    (void)f.sample(0);x=f.sample(B);assert(x.chord_started); // same policy after focus reset
    Feed ambiguity(cosmetic);(void)ambiguity.sample(0);
    ambiguity.state.buttons=0;ambiguity.state.released=ambiguity.state.pressed=B;ambiguity.at+=150'000;++ambiguity.state.sequence;
    x=ambiguity.chord.step(ambiguity.state,ambiguity.at);assert(x.cancelled&&!x.chord_started&&!x.chord_released);
}
void unavailable_chord_is_ordinary(){
    Feed f;(void)f.sample(0,8333,false,false);
    auto x=f.sample(L,8333,false,false);
    assert(x.ordinary_pressed==L&&x.ordinary_held==L&&!x.owns_sticks&&!x.chord_started);
    x=f.sample(B,8333,false,true);assert(x.ordinary_pressed==R&&!x.chord_started);
    x=f.sample(0,8333,false,true);assert(x.ordinary_released==B);
    assert(f.sample(B).chord_started);
    x=f.sample(B,8333,false,false);assert(x.cancelled&&!x.chord_released);
    assert(!f.sample(B,8333,false,false).chord_started);(void)f.sample(0,8333,false,false);
    x=f.sample(B,8333,false,false);
    assert(!x.owns_sticks&&!x.chord_started&&x.ordinary_pressed==B);
}
void loss_and_duplicate(){
    Feed f;(void)f.sample(0);assert(f.sample(B).chord_started);
    auto duplicate=f.chord.step(f.state,f.at);
    assert(!duplicate.accepted_update&&!duplicate.chord_started&&!duplicate.chord_released);
    f.state.focused=0;
    auto x=f.chord.step(f.state,f.at);
    assert(x.cancelled&&!x.accepted_update&&!x.chord_released);
    f.state.focused=1;
    assert(!f.sample(B).chord_started);(void)f.sample(0);
    assert(f.sample(B).chord_started);
    f.state.connected=0;x=f.sample(0);
    assert(x.cancelled&&!x.chord_released&&!x.ordinary_released);
    f.state.connected=1;assert(!f.sample(B).chord_started);
    (void)f.sample(0);assert(f.sample(B).chord_started);
    x=f.sample(B,8333,true);assert(x.cancelled&&!x.chord_released);
    assert(!f.sample(B).chord_started);(void)f.sample(0);
    f.state.sequence+=2;f.at+=8333;f.state.buttons=B;f.state.pressed=B;f.state.released=0;
    x=f.chord.step(f.state,f.at);assert(x.cancelled&&!x.accepted_update&&!x.chord_started);
    assert(!f.sample(B).chord_started);(void)f.sample(0);
    assert(f.sample(B).chord_started);
    // Actual held-state disappearance without a release edge is not release.
    f.state.buttons=0;f.state.pressed=f.state.released=0;++f.state.sequence;f.at+=8333;
    x=f.chord.step(f.state,f.at);assert(x.cancelled&&!x.chord_released);
}
constexpr GestureTiming timing{24,48,36,true};
void tap_exact(){
    Feed f;GestureEmote emote(timing);
    auto x=emote.step(f.sample(0),true);assert(!x.active());
    x=emote.step(f.sample(B),true);assert(x.phase==GesturePhase::intro&&x.enter_phase);
    unsigned intro=1,recover=0,entries=1;
    x=emote.step(f.sample(0),true);assert(x.phase==GesturePhase::intro);
    ++intro;
    for(unsigned n=0;n<80&&x.active();++n){
        x=emote.step(f.sample(0),true);
        if(x.phase==GesturePhase::intro)++intro;
        if(x.phase==GesturePhase::recover){++recover;assert(!x.recover_from_loop);}
        if(x.enter_phase)++entries;
        assert(x.phase!=GesturePhase::loop);
    }
    assert(intro==24&&recover==36&&entries==2&&x.stop&&!x.active());
    assert(!emote.step(f.sample(0),true).stop);
}
void indefinite_loop_and_release(){
    Feed f;GestureEmote emote(timing);
    (void)emote.step(f.sample(0),true);
    auto x=emote.step(f.sample(B),true);assert(x.enter_phase);
    unsigned loop_entries=0;
    for(unsigned n=0;n<12000;++n){
        x=emote.step(f.sample(B),true);
        if(x.phase==GesturePhase::loop&&x.enter_phase)++loop_entries;
    }
    assert(loop_entries==1&&x.phase==GesturePhase::loop&&x.phase_tick<48);
    const auto released_tick=x.phase_tick;
    auto stale=emote.step(f.chord.step(f.state,f.at),true);
    assert(stale.phase==GesturePhase::loop&&!stale.enter_phase&&stale.phase_tick==released_tick);
    x=emote.step(f.sample(0),true);
    assert(x.phase==GesturePhase::recover&&x.enter_phase&&x.recover_from_loop&&x.release_loop_tick==released_tick);
    unsigned recover=1;
    while(x.active()){x=emote.step(f.sample(0),true);if(x.active())++recover;}
    assert(recover==36&&x.stop);
}
void ordinary_cancel_wins(){
    Feed f;GestureEmote emote(timing);
    (void)emote.step(f.sample(0),false);
    assert(!emote.step(f.sample(B),false).active()); // chord consumed while unavailable
    assert(!emote.step(f.sample(B),true).active()); // no auto-emote on later eligibility
    (void)emote.step(f.sample(0),true);
    (void)emote.step(f.sample(0),true);
    assert(emote.step(f.sample(B),true).active());
    auto x=emote.step(f.sample(B,8333,true),false,true);
    assert(x.stop&&!x.active()&&!x.enter_phase);
    assert(!emote.step(f.sample(B),true).active());
    (void)emote.step(f.sample(0),true);
    assert(emote.step(f.sample(B),true).active());
    f.state.focused=0;
    assert(emote.step(f.sample(0),false).stop);
    GestureEmote unavailable({24,48,36,false});
    assert(!unavailable.available()&&!unavailable.step({.accepted_update=true,.chord_started=true,.chord_held=true},true).active());
    assert((!GestureTiming{24,0,36,true}.valid()));
}
}
int main(){cosmetic_slow_frames();neutral_and_chord();lone_and_late();unavailable_chord_is_ordinary();loss_and_duplicate();tap_exact();indefinite_loop_and_release();ordinary_cancel_wins();}
