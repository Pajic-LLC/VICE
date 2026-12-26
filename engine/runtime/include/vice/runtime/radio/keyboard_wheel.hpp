#pragma once
#include <vice/runtime/module_api.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace vice::runtime::radio_ui {
// A transient input adapter for the original eight-slot wheel, never a
// receiver or audio source. T hold/release, mouse aim, arrows cycle, X direct Off, 0 Off on release,
// Escape cancel. D-pad/face/axis actions remain the caller's semantic pad.
enum class KeyboardWheelAction { aim,cycle,off,off_now };
struct KeyboardWheelCommand {
    KeyboardWheelAction action=KeyboardWheelAction::aim;
    float x=0,y=0;
    int cycle=0;
};
struct KeyboardWheelIntent {
    bool open=false,commit=false,cancel=false,owns_input=false;
    std::array<KeyboardWheelCommand,32> commands{};
    std::size_t count=0;
};

class KeyboardWheel {
    bool active_=false,held_=false,focused_=true,x_held_=false;
    KeyboardWheelIntent pending_{};
    float mx_=0,my_=0;
    void abort() noexcept {
        if(active_||pending_.open||pending_.commit||pending_.count){
            pending_={};pending_.cancel=true;pending_.owns_input=true;
        }
        active_=false;mx_=my_=0;
    }
    void command(KeyboardWheelCommand c) noexcept {
        if(pending_.count==pending_.commands.size()){abort();return;}
        pending_.commands[pending_.count++]=c;
    }
public:
    [[nodiscard]] bool owns_input() const noexcept {return active_||pending_.owns_input;}
    void reset() noexcept {abort();held_=x_held_=false;}
    // Only an authoritative admitted cabin may open the keyboard wheel. A
    // controller-owned wheel cannot be stolen. Consume arrow downs while
    // open, let key-up clear existing driving keys, as in the original.
    bool event(const module::Event& e,bool seated,bool pad_owns) noexcept {
        using E=module::EventKind;using K=module::Key;
        if(e.kind==E::window_focus_changed){focused_=(e.flags&1U)!=0;reset();return false;}
        if(!focused_)return false;
        if(!seated||pad_owns){if(active_)abort();}
        if(e.kind==E::mouse_move&&active_){
            if(std::isfinite(e.delta_x)&&std::isfinite(e.delta_y)){
                mx_=std::clamp(mx_+static_cast<float>(std::clamp(e.delta_x,-140.,140.)),-140.F,140.F);
                my_=std::clamp(my_-static_cast<float>(std::clamp(e.delta_y,-140.,140.)),-140.F,140.F);
                command({KeyboardWheelAction::aim,mx_/25.F,my_/25.F,0});
            }
            return true;
        }
        if(e.kind!=E::key)return false;
        const auto key=static_cast<K>(e.code);const bool down=(e.flags&1U)!=0;
        const bool fresh=down&&(e.flags&2U)==0;
        if(key==K::t){
            if(fresh&&!held_&&seated&&!pad_owns&&!active_){
                active_=true;mx_=my_=0;pending_={};pending_.open=true;pending_.owns_input=true;
            }
            held_=down;
            if(!down&&active_){
                // Complete press/release between updates has no visible
                // selector interval; cancel rather than fabricate a choice.
                if(pending_.open||!seated||pad_owns)abort();
                else{active_=false;pending_.commit=true;pending_.owns_input=true;}
            }
            return true;
        }
        if(key==K::x){
            const bool press=fresh&&!x_held_;x_held_=down;
            // A key held before opening never becomes consent. X from the
            // non-owning keyboard is consumed during a pad-owned wheel but
            // cannot steal or retune that wheel.
            if(active_){if(press)command({KeyboardWheelAction::off_now,0,0,0});return true;}
            return pad_owns;
        }
        if(!active_)return false;
        if(key==K::escape){if(fresh)abort();return true;}
        if(key==K::digit_0){if(fresh)command({KeyboardWheelAction::off,0,0,0});return true;}
        if(key==K::left||key==K::up||key==K::right||key==K::down){
            if(fresh)command({KeyboardWheelAction::cycle,0,0,(key==K::left||key==K::up)?-1:1});
            return down;
        }
        return false;
    }
    KeyboardWheelIntent take(bool seated,bool pad_owns=false) noexcept {
        if(!seated||!focused_||pad_owns)abort();
        auto out=pending_;out.owns_input=out.owns_input||active_;
        pending_={};return out;
    }
};

// Original local standalone focus effect, only after a real native wheel
// presentation has succeeded. Never request invisible/headless slowdown.
inline void request_focus(module::Frame& frame,bool presented) noexcept {
    if(frame.size<offsetof(module::Frame,background_blur_pixels)+sizeof(frame.background_blur_pixels))return;
    const bool active=presented&&frame.offline_focus_available==1;
    frame.offline_focus_held=active?1U:0U;
    frame.background_blur_pixels=active?3.25F:0.F;
}
}
