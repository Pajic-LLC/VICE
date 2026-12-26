#pragma once
// Optional ignition policy for authored vehicles; the caller owns authoritative
// driver admission and existing gameplay controls. No input mapping, sound
// resources, physics writes or radio transport is inferred here.
#include <vice/runtime/module_api.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>

namespace vice::runtime::module::gameplay::vehicles::ignition {
enum class Powertrain : std::uint8_t { combustion, electric };
enum class Driver : std::uint8_t { none, player, npc };
enum class Mode : std::uint8_t { off, starting, ready };

// All timings and thresholds are explicitly authored in authoritative 120-Hz
// simulation ticks. Combustion and EV profiles do not share an implicit delay.
struct Profile {
    Powertrain powertrain=Powertrain::combustion;
    unsigned startup_ticks=0;
    float parked_speed=0, press_threshold=0, release_threshold=0;
    float starter_gain_floor=0; // optional existing combustion voice ramp
};
inline bool valid(Profile p) noexcept {
    return (p.powertrain==Powertrain::combustion||p.powertrain==Powertrain::electric)&&
        p.startup_ticks>0&&p.startup_ticks<=1200&&std::isfinite(p.parked_speed)&&p.parked_speed>0&&p.parked_speed<=2&&
        std::isfinite(p.press_threshold)&&p.press_threshold>0&&p.press_threshold<=1&&
        std::isfinite(p.release_threshold)&&p.release_threshold>=0&&p.release_threshold<p.press_threshold&&
        std::isfinite(p.starter_gain_floor)&&p.starter_gain_floor>=0&&p.starter_gain_floor<=1&&
        (p.powertrain!=Powertrain::electric||p.starter_gain_floor==0);
}
struct Input {
    Driver driver=Driver::none;
    bool observation_valid=false;
    // False for modal input ownership or missing input. A vehicle already
    // starting can continue unless the caller explicitly cancels authority.
    bool player_controls=false;
    bool cancel_start=false;
    bool manual_shutdown=false;
    float accelerator=0; // semantic propulsion request, not a pedal binding
    float forward_speed=0;
    // Separate starter eligibility from ordinary driving, e.g. a radio
    // modal may suppress a new ignition edge without braking a running car.
    bool starter_input=true;
};
struct Output {
    Mode mode=Mode::off;
    Driver driver=Driver::none;
    bool traction_allowed=false;
    bool began_start=false,became_ready=false,stopped=false,start_cancelled=false;
    float startup_progress=0;
    float combustion_voice_gain=0; // gain multiplier only; never starts a radio
};

class Lifecycle final {
    Profile profile_{};
    Mode mode_=Mode::off;
    Driver driver_=Driver::none;
    unsigned remaining_=0;
    bool configured_=false,held_=false,rearm_=false;
    void stop(Output& out) noexcept {
        out.start_cancelled|=mode_==Mode::starting;
        out.stopped|=mode_!=Mode::off;
        mode_=Mode::off;remaining_=0;
    }
    Output finish(Output out, bool usable, bool controls=true) const noexcept {
        out.mode=mode_;out.driver=driver_;
        out.traction_allowed=usable&&mode_==Mode::ready&&
            (driver_==Driver::npc||(driver_==Driver::player&&controls));
        if(mode_==Mode::ready)out.startup_progress=1;
        else if(mode_==Mode::starting)
            out.startup_progress=static_cast<float>(profile_.startup_ticks-remaining_+1)/static_cast<float>(profile_.startup_ticks);
        if(usable&&profile_.powertrain==Powertrain::combustion){
            if(mode_==Mode::ready)out.combustion_voice_gain=1;
            else if(mode_==Mode::starting)
                out.combustion_voice_gain=std::lerp(profile_.starter_gain_floor,1.F,out.startup_progress);
        }
        return out;
    }
public:
    bool configure(Profile p) noexcept {
        *this={};
        if(!valid(p))return false;
        profile_=p;configured_=true;return true;
    }
    bool configured() const noexcept{return configured_;}
    Mode mode() const noexcept{return mode_;}
    // Call once per verified 120-Hz simulation step. The engine never
    // manufactures elapsed startup time from render frames or wall clock.
    Output step(Input in) noexcept {
        Output out{};
        if(!configured_)return out;
        const bool input_valid=in.observation_valid&&
            (in.driver==Driver::none||in.driver==Driver::player||in.driver==Driver::npc)&&
            std::isfinite(in.accelerator)&&in.accelerator>=0&&in.accelerator<=1&&
            std::isfinite(in.forward_speed);
        if(!input_valid){
            if(mode_==Mode::starting)stop(out);
            // Unknown real authority never becomes a fabricated parked/NPC
            // observation. Suppress commands and audible voice until re-read.
            held_=rearm_=true;return finish(out,false,false);
        }
        const bool parked=std::abs(in.forward_speed)<=profile_.parked_speed;
        const bool now_held=in.accelerator>=profile_.press_threshold||
            (held_&&in.accelerator>profile_.release_threshold);
        const bool fresh=!held_&&now_held;
        held_=now_held;
        if(in.driver!=driver_){
            // A starter belongs to the driver who requested it; no held
            // throttle or partially elapsed starter is transferred.
            if(mode_==Mode::starting)stop(out);
            driver_=in.driver;rearm_=now_held;
        }
        if(driver_==Driver::none){
            if(parked||mode_==Mode::starting)stop(out);
            // A coasting unoccupied car is not "parked"; its energized state
            // remains until settled, but no player/NPC torque is authorized.
            rearm_=now_held;return finish(out,true,false);
        }
        if(driver_==Driver::npc){
            if(mode_!=Mode::ready){mode_=Mode::ready;remaining_=0;out.became_ready=true;}
            rearm_=now_held;return finish(out,true,true);
        }
        if(in.cancel_start){
            if(mode_==Mode::starting)stop(out);
            rearm_=now_held;return finish(out,false,false);
        }
        if(in.manual_shutdown&&parked){
            stop(out);rearm_=now_held;return finish(out,true,false);
        }
        if(!in.player_controls||!in.starter_input){
            // Radio/modal ownership suppresses new ignition input, not an
            // already valid physical starter or a running engine.
            rearm_=now_held;
        } else if(!now_held){
            rearm_=false;
        }
        if(mode_==Mode::starting){
            if(remaining_>0)--remaining_;
            if(remaining_==0){mode_=Mode::ready;out.became_ready=true;}
        } else if(mode_==Mode::off&&in.player_controls&&in.starter_input&&!rearm_&&fresh){
            // First fresh admitted propulsion request starts the vehicle;
            // this tick cannot authorize torque.
            mode_=Mode::starting;remaining_=profile_.startup_ticks;out.began_start=true;
        }
        return finish(out,true,in.player_controls);
    }
};

inline constexpr std::size_t max_vehicles=16;
struct Binding {EntityId carrier{};Profile profile{};};
inline bool equal(EntityId a,EntityId b) noexcept {
    return std::equal(std::begin(a.bytes),std::end(a.bytes),std::begin(b.bytes));
}
inline bool present(EntityId a) noexcept {
    return std::any_of(std::begin(a.bytes),std::end(a.bytes),[](std::uint8_t b){return b!=0;});
}
class Fleet final {
    struct Entry {EntityId carrier{};Lifecycle life{};};
    std::array<Entry,max_vehicles> entries_{};
    std::size_t size_=0;
public:
    void reset() noexcept {*this={};}
    bool configure(std::span<const Binding> bindings) noexcept {
        reset();
        if(bindings.empty()||bindings.size()>entries_.size())return false;
        for(std::size_t i=0;i<bindings.size();++i){
            const auto& b=bindings[i];
            if(!present(b.carrier)){reset();return false;}
            for(std::size_t j=0;j<i;++j)if(equal(b.carrier,bindings[j].carrier)){reset();return false;}
            if(!entries_[i].life.configure(b.profile)){reset();return false;}
            entries_[i].carrier=b.carrier;
        }
        size_=bindings.size();return true;
    }
    Lifecycle* find(EntityId carrier) noexcept {
        for(std::size_t i=0;i<size_;++i)if(equal(entries_[i].carrier,carrier))return &entries_[i].life;
        return nullptr;
    }
    const Lifecycle* find(EntityId carrier) const noexcept {
        for(std::size_t i=0;i<size_;++i)if(equal(entries_[i].carrier,carrier))return &entries_[i].life;
        return nullptr;
    }
    std::size_t size() const noexcept{return size_;}
};
} // namespace vice::runtime::module::gameplay::vehicles::ignition
