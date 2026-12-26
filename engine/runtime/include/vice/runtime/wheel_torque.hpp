#pragma once
// Optional authored crank torque -> actual force-actuator mapping for
// force-driven vehicle simulation. No brand, sound, or vehicle data defaults.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace vice::runtime::module::gameplay::vehicles {
struct TorqueKnot {float rpm=0, newton_metres=0;};
struct WheelTorqueTune {
    std::array<TorqueKnot,12> curve{};
    unsigned count=0;
    // Must equal the actual authored Vehicle.drive_force; caller verifies
    // exact World resource admission. It is the actuator normalization cap.
    float actuator_force_n=0,efficiency=0,converter_peak_multiplier=0;
    float pedal_rise_per_second=0, pedal_fall_per_second=0;
    float maximum_forward_mps=0,maximum_reverse_mps=0;
};
inline bool valid(const WheelTorqueTune& p,float idle,float limit) noexcept {
    if(p.count<2||p.count>p.curve.size()||!std::isfinite(p.actuator_force_n)||p.actuator_force_n<=0||p.actuator_force_n>1e7F||
       !(p.efficiency>0&&p.efficiency<=1)||!(p.converter_peak_multiplier>=1&&p.converter_peak_multiplier<=3)||
       !(p.pedal_rise_per_second>0&&p.pedal_rise_per_second<=120)||!(p.pedal_fall_per_second>0&&p.pedal_fall_per_second<=120)||
       !(p.maximum_forward_mps>1&&p.maximum_forward_mps<=200)||!(p.maximum_reverse_mps>.5F&&p.maximum_reverse_mps<=50))return false;
    if(p.curve[0].rpm>idle||p.curve[p.count-1].rpm<limit)return false;
    float previous=-1;
    for(unsigned i=0;i<p.count;++i){
        const auto k=p.curve[i];
        if(!std::isfinite(k.rpm)||k.rpm<=previous||k.rpm<0||k.rpm>30000||
           !std::isfinite(k.newton_metres)||k.newton_metres<0||k.newton_metres>20000)return false;
        previous=k.rpm;
    }
    return true;
}
namespace detail {
inline float crank_torque(const WheelTorqueTune& p,float rpm) noexcept {
    if(rpm<=p.curve.front().rpm)return p.curve.front().newton_metres;
    for(unsigned i=1;i<p.count;++i){
        const auto a=p.curve[i-1],b=p.curve[i];
        if(rpm<=b.rpm)return std::lerp(a.newton_metres,b.newton_metres,(rpm-a.rpm)/(b.rpm-a.rpm));
    }
    return p.curve[p.count-1].newton_metres;
}
// Only called from a valid, admitted drive profile. Uses the very same
// simulated gear/RPM that drives the authored motor bank. Four contact rays
// still determine actual grip, acceleration and realized force independently.
inline float actuator_force(const WheelTorqueTune& p,float rpm,float shaft_rpm,
                            float ratio,float final_ratio,float radius,float pedal,
                            bool cut,float measured_speed) noexcept {
    if(pedal==0||ratio<=0)return 0;
    const float slip=std::clamp((rpm-shaft_rpm*ratio)/std::max(rpm,1.F),0.F,1.F);
    const float converter=std::lerp(1.F,p.converter_peak_multiplier,slip);
    const float cap=pedal>0?p.maximum_forward_mps:p.maximum_reverse_mps;
    const float speed_fraction=std::clamp((std::abs(measured_speed)-.95F*cap)/(.05F*cap),0.F,1.F);
    const float taper=1.F-speed_fraction*speed_fraction*(3.F-2.F*speed_fraction);
    const float torque=crank_torque(p,rpm)*ratio*final_ratio*p.efficiency*converter/radius;
    const float force=torque*pedal*(cut?.16F:1.F)*taper;
    return std::clamp(force,-p.actuator_force_n,p.actuator_force_n);
}
} // namespace detail
} // namespace vice::runtime::module::gameplay::vehicles
