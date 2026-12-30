#pragma once
#include <vice/runtime/module_api.hpp>
#include <algorithm>
#include <array>
#include <cmath>

// VICE standard player-control policy extracted from the proven CRASHOUT
// Brickell controls. Game modules supply semantic context and authored roles;
// no native polling, game IDs, physical transforms, rig/art or private data.
namespace vice::runtime::module::gameplay {
inline constexpr float pi=3.14159265358979323846F;
inline float wrap(float angle) noexcept {return std::remainder(angle,2*pi);}
inline float heading(const EntitySnapshot& e) noexcept {
    const auto* q=e.rotation;
    return std::atan2(2.F*(q[3]*q[1]+q[0]*q[2]),1.F-2.F*(q[1]*q[1]+q[2]*q[2]));
}
inline float shape_trigger(float x) noexcept {return std::isfinite(x)?std::clamp((x-.045F)/.955F,0.F,1.F):0.F;}
struct Stick {float x=0,y=0;};
inline Stick shape_stick(float x,float y,float dead=.16F) noexcept {
    if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(dead)||dead<0||dead>=1)return {};
    const float l=std::hypot(x,y);if(!(l>dead))return {};
    const float f=std::min(1.F,(l-dead)/(1.F-dead))/l;
    return {x*f,y*f};
}
inline Stick normalize_demand(Stick in) noexcept {
    if(!std::isfinite(in.x)||!std::isfinite(in.y))return {};
    const float n=std::max(1.F,std::hypot(in.x,in.y));return {in.x/n,in.y/n};
}
// +Y represents plane Z. At yaw=0 the camera looks along world +Z and
// screen-right is -X. This sign agrees with the original working Brickell.
inline Stick camera_relative(Stick local,float yaw) noexcept {
    if(!std::isfinite(yaw))return {};
    local=normalize_demand(local);const float s=std::sin(yaw),c=std::cos(yaw);
    return {local.y*s-local.x*c,local.y*c+local.x*s};
}
inline float walk_speed(float strength,bool analog,bool sprint,bool jog) noexcept {
    if(sprint)return 4.10F;
    if(!analog)return jog?2.43F:1.28F;
    if(!std::isfinite(strength))return 0;
    return 1.28F+1.15F*std::clamp((strength-.62F)/.38F,0.F,1.F);
}
// From authoritative ground-relative velocity, never an accumulated desired
// speed. Original CRASHOUT analog acceleration/reversal and keyboard stop.
inline Stick ground_velocity_command_at_pace(Stick measured,Stick normalized_world_input,bool analog,float speed,float seconds) noexcept {
    if(!std::isfinite(measured.x)||!std::isfinite(measured.y)||!std::isfinite(seconds)||seconds<0||!std::isfinite(speed)||speed<0)return {};
    const auto m=normalize_demand(normalized_world_input);const float dt=std::min(seconds,.25F);
    const float x=m.x*speed,y=m.y*speed,dx=x-measured.x,dy=y-measured.y,d=std::hypot(dx,dy),dot=measured.x*x+measured.y*y;
    if(!std::isfinite(d))return {};
    const float demand=std::hypot(x,y);
    const float accel=(demand<.05F||!analog)?((demand<.05F||dot<0)?5.2F:3.15F):(dot<0?7.F:5.F);
    const float f=d>0?std::min(1.F,accel*dt/d):0.F;
    return {measured.x+dx*f,measured.y+dy*f};
}
// Keep all legacy consumers' analog strength-to-pace behavior unchanged.
inline Stick ground_velocity_command(Stick measured,Stick normalized_world_input,bool analog,bool sprint,bool jog,float seconds) noexcept {
    const auto m=normalize_demand(normalized_world_input);
    return ground_velocity_command_at_pace(measured,normalized_world_input,analog,walk_speed(std::hypot(m.x,m.y),analog,sprint,jog),seconds);
}
inline float yaw_step(float x,float dt,bool first_person=false) noexcept {return std::isfinite(x)&&std::abs(x)<=1&&std::isfinite(dt)&&dt>=0&&dt<=.25F?-x*std::abs(x)*(first_person?3.1F:3.3F)*dt:0.F;}
inline float pitch_step(float y,float dt,bool first_person=false) noexcept {return std::isfinite(y)&&std::abs(y)<=1&&std::isfinite(dt)&&dt>=0&&dt<=.25F?y*std::abs(y)*(first_person?1.62F:1.5F)*dt:0.F;}

// Exact on-foot steering-basis and camera assistance extracted from the
// original working Brickell game. Automatic orbit must not steer the actor.
struct FootFollow {
  float basis=0, previous_input_angle=0, moving_time=0, look_hold=0;
  float turn_speed=0, pitch_speed=0; bool moving=false, inspector=false, jog=false;
  std::array<bool,8> keys{}; bool sprint=false;
  static constexpr float tau=6.28318530718f;
  static float shortest(float r){return std::remainder(r,tau);}
  void release(){moving=false;moving_time=0;turn_speed=pitch_speed=0;}
  void reset(){release();look_hold=.25f;inspector=false;}
  void unfocus(){reset();keys.fill(false);sprint=false;}
  void manual(){look_hold=.95f;turn_speed=pitch_speed=0;}
  float kb_x()const{return float(keys[3]||keys[7])-float(keys[2]||keys[6]);}
  float kb_y()const{return float(keys[0]||keys[4])-float(keys[1]||keys[5]);}
  void input(float x,float y,float yaw,float dt) {
    if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(yaw)||!std::isfinite(dt)||dt<0||dt>.25F)return;
    float magnitude=std::hypot(x,y);if(!std::isfinite(magnitude))return;
    if(magnitude<.07f){release();basis=yaw;return;}
    float a=std::atan2(x,y);
    if(!moving){basis=yaw;moving_time=0;}
    else {
      // A held direction stays world-stable, even during a 360-degree orbit.
      // Re-steering gently reacquires screen-relative input; a reversal re-acquires fully.
      float change=std::abs(shortest(a-previous_input_angle));
      if(change>.002f)basis=shortest(basis+shortest(yaw-basis)*std::min(1.f,change*0.85f));
    }
    moving=true;previous_input_angle=a;moving_time+=dt;
  }
  struct Turn{float yaw=0,pitch=0;};
  Turn follow(float yaw,float pitch,float vx,float vz,float forward,float dt,bool looking) {
    if(!std::isfinite(yaw)||!std::isfinite(pitch)||!std::isfinite(vx)||!std::isfinite(vz)||!std::isfinite(forward)||!std::isfinite(dt)||dt<0||dt>.25F||!std::isfinite(std::hypot(vx,vz)))return {};
    if(looking)manual();else look_hold=std::max(0.f,look_hold-dt);
    const float speed=std::hypot(vx,vz);
    if(looking||inspector||!moving||speed<.32f||moving_time<.52f||look_hold>0||forward<-.35f){
      turn_speed=pitch_speed=0;return {};
    }
    // Unhurried when strafing; quicker when running ahead. No swing on an about-face/backpedal.
    const float pace=std::clamp((speed-.32f)/3.65f,0.f,1.f);
    const float weight=std::clamp(.38f+.62f*std::max(0.f,forward)+.17f*pace,.38f,1.f);
    const float maxrate=(1.05f+1.25f*pace)*weight;
    const float k=(1.95f+.95f*pace)*weight;
    float e=shortest(std::atan2(vx,vz)-yaw);
    if(std::abs(e)<.014f)e=0;
    // Velocity easing rather than hard ramp; additionally clamp to remaining error.
    float target=std::clamp(k*e,-maxrate,maxrate);
    turn_speed+=(target-turn_speed)*-std::expm1(-dt/.17f);
    float step=turn_speed*dt;
    step=(step*e>0)?std::copysign(std::min(std::abs(step),std::abs(e)),e):0.f;
    float ep=-.094f-pitch;
    pitch_speed+=(std::clamp(.95f*ep,-.32f,.32f)-pitch_speed)*-std::expm1(-dt/.24f);
    float dp=pitch_speed*dt;
    return {step,dp*ep>0?std::copysign(std::min(std::abs(dp),std::abs(ep)),ep):0.f};
  }
};


struct Command { float throttle=0, steer=0, brake=0; bool reverse_gear=false, service_brake=false; };

// Shared hydraulic-style pedal response. Rates are normalized pressure per second.
struct BrakePedalSettings {
    float attack_rate_per_s = 25.F;       // Full stroke in 40 ms.
    float release_rate_per_s = 9.F;       // Full release in about 111 ms.
    float handbrake_attack_rate_per_s = 10.F;
    float coast_attack_rate_per_s = 5.7F;
    // Blends linear travel toward a curve that rises faster at light input.
    // Zero is linear; one gives the strongest early bite allowed here.
    float early_bite = .45F;
};

inline bool valid(const BrakePedalSettings& s) noexcept {
    const auto rate=[](float x){return std::isfinite(x)&&x>=.1F&&x<=1000.F;};
    return rate(s.attack_rate_per_s)&&rate(s.release_rate_per_s)&&
        rate(s.handbrake_attack_rate_per_s)&&rate(s.coast_attack_rate_per_s)&&
        std::isfinite(s.early_bite)&&s.early_bite>=0&&s.early_bite<=1;
}

inline float brake_pedal_curve(float pedal,const BrakePedalSettings& s={}) noexcept {
    if(!std::isfinite(pedal))return 0;
    const float x=std::clamp(pedal,0.F,1.F);
    const float bite=valid(s)?s.early_bite:BrakePedalSettings{}.early_bite;
    return std::clamp(x+bite*x*(1.F-x),0.F,1.F);
}

// Game-side steering rack, powertrain and assists. Inputs are intentions, never
// world transforms: the VICE four-contact tyre/suspension solver still owns motion.
struct Handling {
    void reset() noexcept {const auto saved=pedal_;*this=Handling{};pedal_=saved;}
    // Failed configuration leaves the previous settings unchanged.
    bool configure_brakes(const BrakePedalSettings& settings) noexcept {
        if(!valid(settings))return false;
        pedal_=settings;return true;
    }
    const BrakePedalSettings& brake_settings() const noexcept {return pedal_;}
    // Optional gear/torque controller. The signed pedal retains direction,
    // service-brake/reverse interlock, reverse speed and skid authority but
    // does not inherit the legacy fixed-force speed attenuation/ramp.
    float transmission_pedal() const noexcept {return transmission_pedal_;}
    // Body-local +X and positive Y yaw both point to camera-left behind a car
    // traveling along local +Z. Optional telemetry from the authoritative body.
    void observe(float lateral_speed_mps, float yaw_rate_rps) noexcept {
        side_=finite(lateral_speed_mps); yaw_=finite(yaw_rate_rps);
    }
    Command update(float dt,float speed,float accel,float brake_reverse,float right,bool handbrake) noexcept {
        speed=finite(speed); dt=std::clamp(finite(dt),0.f,.25f);
        accel=unit(accel); brake_reverse=unit(brake_reverse);
        right=std::clamp(finite(right),-1.f,1.f);
        if(dt<=0) return {power_,rack_,brake_,direction_<0,service_brake_};
        // Fixed upper integration stride keeps variable render rates and short hitches equivalent.
        const int count=std::max(1,static_cast<int>(std::ceil(dt*120.f)));
        for(int i=0;i<count;++i) step(dt/count,speed,accel,brake_reverse,right,handbrake);
        return {power_,rack_,brake_,direction_<0,service_brake_};
    }
private:
    float rack_=0,power_=0,brake_=0,side_=0,yaw_=0,slip_=0,shift_wait_=0;
    int direction_=1;
    bool service_brake_=false;
    float transmission_pedal_=0;
    BrakePedalSettings pedal_{};
    static float finite(float v) noexcept {return std::isfinite(v)?v:0.f;}
    static float unit(float v) noexcept {return std::clamp(finite(v),0.f,1.f);}
    static float approach(float x,float goal,float rate,float dt) noexcept {
        return x+std::clamp(goal-x,-rate*dt,rate*dt);
    }
    static float smooth(float lo,float hi,float x) noexcept {
        const float t=unit((x-lo)/(hi-lo)); return t*t*(3.f-2.f*t);
    }
    void step(float dt,float speed,float accel,float brake_reverse,float right,bool hand) noexcept {
        const float v=std::abs(speed);
        // Full low-speed lock for parking; a fast road input uses a much smaller
        // effective rack angle. Analog steering has useful resolution near centre.
        const float shaped=right*(.62f+.38f*std::abs(right));
        const float lock=.045f+.955f/(1.f+v*v/(7.4f*7.4f));
        const float want=-shaped*lock;
        // A real skid is lateral speed opposing the body's yaw, not normal turn-in.
        // Catch only the excess, fade out on a deliberate handbrake slide or reverse.
        const float beta=std::atan2(side_,std::max(3.f,v));
        const float skid=smooth(.055f,.35f,std::abs(beta))*smooth(.04f,.5f,-std::copysign(1.f,beta)*yaw_)
                         *smooth(3.f,12.f,speed)*(hand?.12f:1.f);
        slip_+=(skid-slip_)*(-std::expm1(-dt*(skid>slip_?10.f:5.f)));
        const float correction=std::clamp(1.75f*beta,-.58f,.58f)*slip_;
        // While wheels are unwinding, damp sustained unwanted yaw. Decay the
        // assist as the player actively asks for lock; never rotate the body directly.
        const float unwind_yaw=-std::clamp(.48f*yaw_,-.56f,.56f)*
            smooth(2.f,9.f,speed)*(1.f-smooth(.02f,.65f,std::abs(right)))*(hand?.1f:1.f);
        const float target=std::clamp(want+correction+unwind_yaw,-1.f,1.f);
        const bool unwind=(target*rack_<0.f || std::abs(target)<std::abs(rack_));
        // The rack retains inertia on a quick key stab but centres/countersteers faster.
        const float rate=(unwind?4.8f:2.7f)*(.40f+.60f*lock);
        rack_=approach(rack_,target,rate,dt);
        float requested=0.f, service=0.f;
        transmission_pedal_=0;
        const int demand=accel>.025f && brake_reverse<=.025f?1:
            brake_reverse>.025f && accel<=.025f?-1:0;
        if(accel>.025f && brake_reverse>.025f){
            service=std::max(accel,brake_reverse); shift_wait_=0;
        } else if(demand!=0){
            const float pedal=demand>0?accel:brake_reverse;
            if(demand*speed<-.22f){ service=pedal; shift_wait_=0; }
            else if(demand!=direction_ && v<=.24f && shift_wait_<.16f){
                service=pedal; shift_wait_+=dt;
            } else {
                direction_=demand; shift_wait_=0;
                // Progressive torque delivery, rearward maneuvering is deliberately slower.
                const float limit=demand>0 ?
                    (.25f+.75f/(1.f+.00085f*v*v))*(1.f-smooth(48.f,59.f,v)):
                    .54f*(1.f-smooth(5.5f,9.f,v));
                requested=demand*pedal*limit*(1.f-.38f*slip_);
                transmission_pedal_=demand*pedal*(demand>0?1.F:limit)*(1.F-.38F*slip_);
            }
        } else {
            shift_wait_=0;
            // Engine drag when the driver lifts rather than instant braking or infinite coast.
            service=.042f*smooth(.15f,5.f,v);
        }
        // Service brake is the resolved driver request, not coast drag,
        // handbrake, post-release smoothing, or negative throttle.
        service_brake_=(demand!=0 || (accel>.025f && brake_reverse>.025f)) && service>0;
        if(service_brake_)service=brake_pedal_curve(service,pedal_);
        if(hand){ requested=0; service=std::max(service,.88f); shift_wait_=0;transmission_pedal_=0; }
        if(service_brake_)transmission_pedal_=0;
        // Opposing trigger always commands braking before reversing the driven wheels.
        if(service>.09f || requested*power_<0) power_=0;
        power_=approach(power_,requested,std::abs(requested)>std::abs(power_)?2.45f:7.f,dt);
        float brake_rate=pedal_.coast_attack_rate_per_s;
        if(service<=brake_)brake_rate=pedal_.release_rate_per_s;
        else if(hand)brake_rate=service_brake_?std::max(pedal_.handbrake_attack_rate_per_s,pedal_.attack_rate_per_s):pedal_.handbrake_attack_rate_per_s;
        else if(service_brake_)brake_rate=pedal_.attack_rate_per_s;
        brake_=approach(brake_,service,brake_rate,dt);
        if(requested!=0 && brake_>.10f) power_=0; // no power surge on brake release
    }
};

} // namespace vice::runtime::module::gameplay
