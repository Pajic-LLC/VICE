#pragma once
#include <vice/runtime/motor_drivetrain.hpp>
#include <vice/runtime/standard_gameplay_controls.hpp>

namespace vice::runtime::module::gameplay::vehicles {
// The two triggers are independent. A low speed brake stand requires
// explicit overlap and an authored front brake bias, never an ignition bypass.
struct DrivingPad {
    Stick move{}, look{};
    float gas=0, brake=0;
    bool hand=false, rear=false, horn=false, camera=false, lights=false;
};
inline DrivingPad driving_pad(const GamepadSnapshot& p,bool modal) noexcept {
    if(p.size<sizeof(p)||!p.connected||!p.armed||!p.focused)return {};
    using B=GamepadButton;
    auto held=[&](B b){return (p.buttons&gamepad_mask(b))!=0;};
    auto tap=[&](B b){return !modal && (p.pressed&gamepad_mask(b))!=0;};
    return {shape_stick(p.left_x,p.left_y),modal?Stick{}:shape_stick(p.right_x,p.right_y),
            shape_trigger(p.right_trigger),shape_trigger(p.left_trigger),
            held(B::right_shoulder),!modal&&held(B::right_thumb),!modal&&held(B::left_thumb),
            tap(B::view),tap(B::dpad_right)};
}
struct RoadFeedback {
    float driven_spin=0, scrub=0, radio=0;
    void observe(const TireMotion& motion,float front_drive,float dt) noexcept {
        const float front=.5F*(motion.spin_mps[0]+motion.spin_mps[1]);
        const float rear=.5F*(motion.spin_mps[2]+motion.spin_mps[3]);
        driven_spin=std::lerp(rear,front,std::clamp(front_drive,0.F,1.F));
        float peak=0;
        for(int i=0;i<4;++i)peak=std::max(peak,std::hypot(motion.spin_mps[i],motion.side_mps[i]));
        const float target=std::clamp((peak-1.5F)/9.F,0.F,1.F);
        scrub+=(target-scrub)*-std::expm1(-dt*(target>scrub?33.F:8.F));
    }
    // Use rolling speed for automatic gear selection. Wheel overspeed
    // raises crank pitch and hits the rev limiter before road speed does.
    void couple(LinkedDrive& d,const MotorTune& t,float speed) const noexcept {
        if(!d.valid||!d.force_authorized||d.estimated_gear<1||d.estimated_gear>int(t.gears)||
           d.neutral_rev||driven_spin<=0||speed<-.25F)return;
        const float ratio=t.ratios[static_cast<unsigned>(d.estimated_gear-1)]*t.final_drive;
        const float rpm=(speed+driven_spin)*ratio*30.F/(pi*t.radius);
        d.rpm=std::min(t.limit,std::max(d.rpm,rpm));
        const float limiter=std::clamp((1.025F-rpm/t.limit)*20.F,0.F,1.F);
        d.throttle*=limiter;
        d.requested_force_n*=limiter;
    }
    // Unit gain at rest. Sidechain the receiver from load rather than
    // ducking the engine on every musical transient.
    float receiver(float load,float depth,float dt) noexcept {
        const float target=1-std::clamp(load,0.F,1.F)*std::clamp(depth,0.F,1.F);
        radio+=(target-radio)*-std::expm1(-dt*(target<radio?12.F:3.F));
        return radio;
    }
};
} // namespace vice::runtime::module::gameplay::vehicles
