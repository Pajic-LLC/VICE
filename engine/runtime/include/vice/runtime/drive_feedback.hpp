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
// Opt-in 120 Hz service brake. Keep parking, interlocks and stationary
// holds separate. Brake force is the chassis full-pedal force in newtons.
struct BrakeResponse {
    float pressure = 0, front_share = 0, grip_use = 0;
};

class ServiceBrake {
public:
    static constexpr float ticks_per_second = 120.F;
private:
    float hydraulic_ = 0;
    BrakePedalSettings pedal_{};

public:
    bool configure(const BrakePedalSettings& settings) noexcept {
        if (!valid(settings)) return false;
        pedal_ = settings;
        return true;
    }
    const BrakePedalSettings& settings() const noexcept { return pedal_; }
    BrakeResponse step(const VehicleSnapshot& v, float pedal, float force_n,
                       float friction, float front_bias) noexcept {
        if (!std::isfinite(pedal) || !std::isfinite(v.forward_speed) ||
            !(force_n > 0 && std::isfinite(force_n) && friction > 0 && friction <= 10 &&
              front_bias >= 0 && front_bias <= 1)) {
            hydraulic_ = 0;
            return {};
        }
        pedal = std::clamp(pedal, 0.F, 1.F);
        // Early bite at light travel, with exact zero and full-pedal endpoints.
        const float target = brake_pedal_curve(pedal, pedal_);
        const float rate = target > hydraulic_ ? pedal_.attack_rate_per_s : pedal_.release_rate_per_s;
        const float change = rate / ticks_per_second;
        hydraulic_ += std::clamp(target - hydraulic_, -change, change);

        float normal = 0, front = 0, used = 0, room = 0;
        for (unsigned i = 0; i < 4; ++i) {
            const auto& w = v.wheels[i];
            if (!w.grounded || !(w.normal_force > 0 && std::isfinite(w.normal_force)) ||
                !std::isfinite(w.longitudinal_force) || !std::isfinite(w.lateral_force)) continue;
            normal += w.normal_force;
            if (i < 2) front += w.normal_force;
            const float capacity = w.normal_force * friction;
            const float side = std::min(1.F, std::abs(w.lateral_force) / capacity);
            room += capacity * std::sqrt(1.F - side * side);
            used += std::min(capacity, std::hypot(w.longitudinal_force, w.lateral_force));
        }
        if (!(normal * friction > 0 && std::isfinite(normal * friction)))
            return {0, front_bias, 0};
        // Follow longitudinal load transfer while retaining the authored
        // bias. Ease the final metres to reduce rebound at standstill.
        const float bias = std::lerp(front_bias, front / normal, .65F);
        const float travel = std::clamp(std::abs(v.forward_speed) / 3.F, 0.F, 1.F);
        const float effort = hydraulic_ * std::lerp(.42F, 1.F, travel);
        return {std::min(effort, room / force_n), bias,
                std::clamp(used / (normal * friction), 0.F, 1.F)};
    }
};

// 120 Hz contact feedback. Tread and airflow continue off throttle.
// Use rear breakaway to blend authored sliding grip, never to impose yaw.
struct RoadTexture {
    float tread = 0, air = 0, breakaway = 0;
    void step(const VehicleSnapshot& v, const TireMotion& motion) noexcept {
        if (!std::isfinite(v.forward_speed)) {
            *this = {};
            return;
        }
        float contact = 0, slip = 0;
        for (unsigned i = 0; i < 4; ++i) {
            if (!v.wheels[i].grounded || !(v.wheels[i].normal_force > 0)) continue;
            contact += .25F;
            if (i >= 2 && std::isfinite(motion.spin_mps[i]) && std::isfinite(motion.side_mps[i])) {
                const float speed = std::hypot(motion.spin_mps[i], motion.side_mps[i]);
                slip += .5F * std::clamp((speed - 1.5F) / 7.F, 0.F, 1.F);
            }
        }
        const float speed = std::abs(v.forward_speed);
        const float roll = contact * std::sqrt(std::clamp((speed - .35F) / 32.F, 0.F, 1.F));
        const float wind = std::clamp(speed / 52.F, 0.F, 1.F);
        tread += (roll - tread) * (roll > tread ? .063F : .16F);
        air += (wind * wind - air) * .042F;
        breakaway += (slip - breakaway) * (slip > breakaway ? .105F : .044F);
        if (tread < .00001F) tread = 0;
        if (air < .00001F) air = 0;
        if (breakaway < .00001F) breakaway = 0;
    }
};

// Optional sound control after wheel overspeed coupling. Ease the audible
// crank into a moving target on a powered upshift. Both combustion and
// induction should read the result. Physics and the shift cut are unchanged.
class ShiftShaft {
    float last_ = 0, start_ = 0, elapsed_ = 0;
    int gear_ = 0;
public:
    float step(const LinkedDrive& d, float duration, float dt) noexcept {
        if (!d.valid || !d.force_authorized || d.neutral_rev || d.estimated_gear < 1 ||
            !(d.rpm >= 100 && d.rpm <= 30000 && dt > 0 && dt <= 1 &&
              duration >= .04F && duration <= 2)) {
            *this = {};
            return d.rpm;
        }
        if (!d.shift_cut || gear_ != d.estimated_gear) {
            start_ = d.shift_cut && gear_ > 0 && d.estimated_gear > gear_ && last_ > d.rpm ? last_ : 0;
            elapsed_ = 0;
        }
        gear_ = d.estimated_gear;
        last_ = d.rpm;
        if (start_ > 0) {
            elapsed_ += dt;
            const float u = std::clamp(elapsed_ / duration, 0.F, 1.F);
            last_ = std::lerp(start_, d.rpm, u * u * (3.F - 2.F * u));
            if (u >= 1) start_ = 0;
        }
        return last_;
    }
};

// Continuous control for independent rolling-contact recordings. Tune the
// pitch from slip speed and soften heated rubber. Two relaxation times keep
// a sustained skid moving without a periodic oscillator or sample restart.
class SlipVoice {
    std::uint32_t seed_;
    float drift_ = 0, chatter_ = 0;
    float noise() noexcept {
        seed_ = seed_ * 1664525U + 1013904223U;
        return float(seed_ >> 8) * 0x1p-23F - 1.F;
    }
public:
    float pitch = 1, gain = 0;
    explicit SlipVoice(std::uint32_t seed = 1) noexcept : seed_(seed) {}
    void step(float slip, float load, float heat, float dt) noexcept {
        if (!(dt > 0 && dt <= .25F && std::isfinite(slip) && load >= 0 && load <= 1 &&
              heat >= 0 && heat <= 1)) {
            gain = drift_ = chatter_ = 0;
            pitch = 1;
            return;
        }
        drift_ += (noise() - drift_) * -std::expm1(-dt * 6.F);
        chatter_ += (noise() - chatter_) * -std::expm1(-dt * 39.F);
        const float speed = std::abs(slip);
        const float level = std::clamp((speed - 1.5F) / 10.F, 0.F, 1.F) * load;
        const float target = level * (.85F + .15F * std::tanh(4.F * drift_ + chatter_));
        gain += (target - gain) * -std::expm1(-dt * (target > gain ? 35.F : 11.F));
        if (!level && gain < .0001F) gain = 0;
        const float ratio = .82F + .38F * (speed / (speed + 12.F)) - .084F * heat
                            + .11F * drift_ + .045F * chatter_;
        pitch += (ratio - pitch) * -std::expm1(-dt * 22.F);
    }
};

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
    // Admit only a bounded fraction of wheel overspeed to the shift
    // governor. A stationary burnout cannot run through all gears.
    VehicleSnapshot governor(VehicleSnapshot v,float fraction) const noexcept {
        if(v.forward_speed>0 && driven_spin>0 && fraction>0 && fraction<=.25F)
            v.forward_speed+=std::min(v.forward_speed*fraction,driven_spin);
        return v;
    }
    // Wheel overspeed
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
// Fixed-capacity, world-space wake for authored transparent mesh instances.
// Tick in simulation time. Render the returned positions after physics.
template<std::size_t N> struct VehicleWake {
    static_assert(N>0);
    struct Puff {
        std::array<double,3> point{};
        Vector3 velocity{};
        float remaining=0;
    };
    std::array<Puff,N> particles{};
    std::size_t next=0;
    void emit(std::array<double,3> point,Vector3 velocity,float lifetime) noexcept {
        if(!(lifetime>0 && lifetime<=10) || !std::isfinite(std::hypot(velocity.x,velocity.y,velocity.z)))return;
        for(double p:point)if(!std::isfinite(p))return;
        particles[next]={point,velocity,lifetime};
        next=(next+1)%N;
    }
    void advance(float dt,float drag,float rise) noexcept {
        if(!(dt>0 && dt<=.25F && drag>=0 && drag<=100 && std::abs(rise)<=100))return;
        const float decay=std::exp(-drag*dt);
        for(auto& p:particles)if(p.remaining>0){
            p.remaining=std::max(0.F,p.remaining-dt);
            p.point[0]+=p.velocity.x*dt;
            p.point[1]+=p.velocity.y*dt;
            p.point[2]+=p.velocity.z*dt;
            p.velocity={p.velocity.x*decay,p.velocity.y*decay+rise*dt,p.velocity.z*decay};
        }
    }
};
} // namespace vice::runtime::module::gameplay::vehicles
