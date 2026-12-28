#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace vice::runtime::module::gameplay::vehicles {
// Amplitude control for recorded friction layers. Update once per
// 120 Hz tick, including off-pedal ticks, to track unsigned road speed.
class BrakePressure {
    float prior_speed_ = 0, deceleration_ = 0, pressure_ = 0, contact_ = 0;

public:
    float step(float effort, float speed, float grounded_fraction) noexcept {
        if (!std::isfinite(effort) || !std::isfinite(speed) || !std::isfinite(grounded_fraction)) {
            *this = {};
            return 0;
        }
        speed = std::abs(speed);
        const float applied = std::clamp(effort, 0.F, 1.F) * std::clamp(grounded_fraction, 0.F, 1.F);
        const float slowing = std::clamp((prior_speed_ - speed) * 120.F, 0.F, 15.F);
        prior_speed_ = speed;
        deceleration_ += .081F * (slowing - deceleration_);
        pressure_ += (applied - pressure_) * (applied > pressure_ ? .073F : .114F);
        const float traction = std::clamp(deceleration_ / 10.F, 0.F, 1.F);
        const float target = pressure_ * (.24F + .76F * traction);
        contact_ += (target - contact_) * (target > contact_ ? .065F : .095F);
        return contact_ * std::clamp((speed - .25F) / 2.7F, 0.F, 1.F);
    }
};

// Gate a speed-tracked tire recording once per hard stop. Fixed 120 Hz.
// Effort is normalized hydraulic pressure, grip is solved tire utilization.
// Arm again only after release or a genuine loss of rolling contact.
struct BrakeSlip {
    float level = 0, pitch = 1;
    bool engaged = false;
    bool step(float effort, float grip, float speed, float contact) noexcept {
        if (!std::isfinite(effort) || !std::isfinite(grip) ||
            !std::isfinite(speed) || !std::isfinite(contact)) {
            *this = {};
            return false;
        }
        speed = std::abs(speed);
        const bool start = !engaged && effort >= .62F && grip >= .72F && speed > 5 && contact > .25F;
        if (start) engaged = true;
        if (effort < .32F || speed < 1 || contact <= 0) engaged = false;
        const auto ramp = [](float x) { return std::clamp(x, 0.F, 1.F); };
        const float target = engaged ? ramp((grip - .49F) / .42F) * ramp((effort - .32F) / .57F)
            * ramp((speed - 1) / 6) * ramp(contact) : 0;
        level += (target - level) * (target > level ? .067F : engaged ? .048F : .19F);
        if (level < .00001F) level = 0;
        const float desired = .74F + .32F * std::sqrt(ramp(speed / 42));
        pitch += (desired - pitch) * (start ? 1.F : .061F);
        return start;
    }
};

// One independent 48 kHz contact per wheel. Drive with actual, grounded
// brake effort, wheel peripheral speed and loaded rolling radius (SI).
class BrakeContact {
    // Unit-energy damped modes excited by asperities passing under the pad.
    struct Mode {
        float a,b,g,y=0,z=0;
        Mode(float frequency,float bandwidth) {
            constexpr float k=3.14159265F/48000;
            const float r=std::exp(-k*bandwidth);
            a=2*r*std::cos(2*k*frequency);
            b=r*r;
            g=std::sqrt((1-b)*((1+b)*(1+b)-a*a)/(1+b));
        }
        float step(float x) noexcept {
            const float next=a*y-b*z+g*x;
            z=y;y=next;
            return next;
        }
    };
    std::uint32_t seed_;
    float phase_=0,energy_=0,speed_=0;
    Mode mount_{128,57},rolling_{365,250},pad_{925,530},disc_{2330,42},edge_{3630,91};
public:
    explicit BrakeContact(std::uint32_t seed=17):seed_(seed){}
    float step(float effort,float peripheral_speed,float radius) noexcept {
        if(!std::isfinite(effort)||!std::isfinite(peripheral_speed)||
           !(radius>=.05F && radius<=5.F))return 0;
        const float v=std::min(150.F,std::abs(peripheral_speed));
        speed_+=.002F*(v-speed_);
        const float target=std::clamp(effort,0.F,1.F)*std::min(1.F,v*2);
        energy_+=(target-energy_)*(target>energy_?.0018F:.0008F);
        if(energy_<.00001F && !target){
            if(energy_>0){
                for(auto* m:{&mount_,&rolling_,&pad_,&disc_,&edge_})m->y=m->z=0;
                energy_=0;
            }
            return 0;
        }
        phase_+=speed_/(48000*radius);
        if(phase_>6.2831853F)phase_-=6.2831853F;
        seed_=seed_*1664525U+1013904223U;
        const float grit=(float(seed_>>8)*0x1p-23F-1)*1.73205F;
        const float uneven=std::sin(phase_);
        const float slow=1/(1+.036F*speed_*speed_);
        const float bite=std::min(1.F,speed_*.045F);
        const float x=grit*(1+.15F*uneven+.06F*std::sin(3*phase_));
        const float body=(.37F+.64F*slow)*mount_.step(x)+(.36F+.37F*bite)*rolling_.step(x);
        const float rub=(.13F+.25F*bite)*pad_.step(x);
        const float ring=(.038F+.21F*slow)*disc_.step(x)+.042F*edge_.step(x);
        return energy_*(.54F+.46F*bite)*std::tanh(.44F*(body+rub+ring));
    }
};
} // namespace vice::runtime::module::gameplay::vehicles
