#pragma once
// Optional game force-driven linkage. VICE's ray-suspension model supplies
// measured chassis speed and contact forces, but no physical crank/gearbox or
// individual wheel angular RPM. Use ONE existing MotorDrive estimate to
// synchronize motor-bank state and authorized force command. No audio assets.
#include <vice/runtime/motor_audio.hpp>
#include <vice/runtime/wheel_torque.hpp>
#include <limits>
#include <optional>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vice::runtime::module::gameplay::vehicles {
struct CouplingProfile {
    MotorTune motor{};
    // Explicit author tuning for an arcade stationary neutral-rev launch,
    // never a real-vehicle operating instruction. Zero disables launch assist.
    unsigned launch_ticks=0;
    float neutral_rev_speed=0, launch_max_speed=0, launch_min_pedal=0;
    float launch_min_rpm_fraction=0;
    std::optional<WheelTorqueTune> torque{};
};
inline bool valid(const CouplingProfile& p) noexcept {
    const auto finite=[](float x){return std::isfinite(x);};
    return p.motor.valid()&&p.launch_ticks<=240&&finite(p.neutral_rev_speed)&&p.neutral_rev_speed>0&&p.neutral_rev_speed<=1.5F&&
        finite(p.launch_max_speed)&&p.launch_max_speed>=p.neutral_rev_speed&&p.launch_max_speed<=8&&
        finite(p.launch_min_pedal)&&p.launch_min_pedal>=.025F&&p.launch_min_pedal<=1&&
        finite(p.launch_min_rpm_fraction)&&p.launch_min_rpm_fraction>0&&p.launch_min_rpm_fraction<=1&&
        (!p.torque||vehicles::valid(*p.torque,p.motor.idle,p.motor.limit));
}
struct MotorDemand {
    float forward=0,reverse=0;
    bool handbrake=false;
};
struct ResolvedDrive {
    float throttle,brake;bool service_brake;
    // Mandatory when torque mapping is opted in; the authoritative Handling
    // transmission_pedal() is separate from its legacy fixed-force ramp.
    float transmission_pedal;
    // Mandatory actual Handling flag: do not confuse release smoothing with
    // an authoritative service-brake/reverse interlock.
    constexpr ResolvedDrive(float t,float b,bool service,float transmission=std::numeric_limits<float>::quiet_NaN()) noexcept
        :throttle(t),brake(b),service_brake(service),transmission_pedal(transmission){}
};
struct LinkedDrive {
    bool valid=false,force_authorized=false,neutral_rev=false,launch_active=false,shift_cut=false;
    float throttle=0,brake=1,rpm=0,load=0,boost=0;
    int estimated_gear=0;
    bool has_requested_force=false;
    float requested_force_n=0; // signed, bounded commanded actuator force, not measured wheel force
};
class MotorDrivetrain final {
    CouplingProfile profile_{};
    MotorDrive motor_{};
    bool configured_=false,neutral_forward_previous_=false;
    unsigned launch_left_=0;
    float launch_rpm_=0,mechanical_pedal_=0;
    static bool unit(float x) noexcept{return std::isfinite(x)&&x>=0&&x<=1;}
public:
    bool configure(CouplingProfile p) noexcept {
        *this={};
        if(!vehicles::valid(p))return false;
        profile_=p;configured_=true;return true;
    }
    void reset_running() noexcept{motor_={};neutral_forward_previous_=false;launch_left_=0;launch_rpm_=0;mechanical_pedal_=0;}
    const MotorDrive& estimate() const noexcept{return motor_;}
    LinkedDrive step(const VehicleSnapshot& measured,MotorDemand request,ResolvedDrive resolved,
                     bool engine_ready,bool force_authority,double dt) noexcept {
        LinkedDrive out{};
        if(!configured_||measured.size<sizeof(measured)||!std::isfinite(measured.forward_speed)||
           !unit(request.forward)||!unit(request.reverse)||!unit(resolved.brake)||!std::isfinite(resolved.throttle)||
           std::abs(resolved.throttle)>1||!std::isfinite(dt)||std::abs(dt-1./120.)>1e-6||
           (profile_.torque&&force_authority&&(!std::isfinite(resolved.transmission_pedal)||std::abs(resolved.transmission_pedal)>1||
             resolved.transmission_pedal>request.forward+.0001F||-resolved.transmission_pedal>request.reverse+.0001F))){
            reset_running();return out;
        }
        if(!engine_ready){reset_running();out.valid=true;out.rpm=profile_.motor.idle;out.brake=0;out.has_requested_force=profile_.torque.has_value();return out;}
        if(!force_authority){
            // A running unoccupied car or a transiently unavailable driver can
            // coast. Keep the measured-speed estimate and audible phase, but
            // cancel any launch and authorize no force/brake command.
            request={};resolved={0,0,false,0};neutral_forward_previous_=false;launch_left_=0;launch_rpm_=0;mechanical_pedal_=0;
        }
        for(const auto& w:measured.wheels)if(w.grounded>1){reset_running();return out;}
        const float speed=std::abs(measured.forward_speed);
        const bool opposite=request.forward>.025F&&request.reverse>.025F;
        const bool forward_only=request.forward>=profile_.launch_min_pedal&&request.reverse<=.025F;
        const bool neutral=request.handbrake&&speed<profile_.neutral_rev_speed&&!opposite&&!resolved.service_brake;
        // Same owner-authored pre-cap driver demand used by MotorDrive. The
        // existing Handling controller and actual physics keep normal traction.
        VehicleSnapshot motor_input=measured;
        motor_input.throttle=(resolved.service_brake||opposite||(request.handbrake&&!neutral))?0.F:request.forward-request.reverse;
        motor_input.brake=resolved.brake;
        const bool prior_neutral_forward=neutral_forward_previous_;
        const float prior_rpm=motor_.rpm;
        bool contact=false;for(const auto& w:measured.wheels)contact|=w.grounded!=0;
        const bool forward_safe=measured.forward_speed>=-.05F;
        neutral_forward_previous_=neutral&&forward_only&&contact&&forward_safe;
        if(neutral||request.handbrake||!forward_only||!contact||!forward_safe||resolved.service_brake||speed>profile_.launch_max_speed||
           (profile_.torque&&resolved.transmission_pedal<=.025F)){
            launch_left_=0;launch_rpm_=0;
        } else if(prior_neutral_forward&&speed<profile_.neutral_rev_speed&&
                  prior_rpm>=profile_.motor.limit*profile_.launch_min_rpm_fraction&&profile_.launch_ticks){
            launch_left_=profile_.launch_ticks;launch_rpm_=prior_rpm;
        }
        if(profile_.torque){
            // One command uses one simulated crank. Neutral rev remains
            // raw driver input; a powered gear uses actual authorized pedal
            // (with brake interlock) and its own continuous actuator ramp.
            if(neutral){mechanical_pedal_=0;}
            else{
                float desired=(resolved.service_brake||opposite||request.handbrake||!force_authority)
                    ?0.F:resolved.transmission_pedal;
                if(launch_left_>0&&desired>0)mechanical_pedal_=desired;
                else if(resolved.brake>.1F||desired==0||desired*mechanical_pedal_<0)mechanical_pedal_=0;
                else{
                    const float rate=std::abs(desired)>std::abs(mechanical_pedal_)
                        ?profile_.torque->pedal_rise_per_second:profile_.torque->pedal_fall_per_second;
                    mechanical_pedal_+=std::clamp(desired-mechanical_pedal_,-rate/120.F,rate/120.F);
                }
                motor_input.throttle=mechanical_pedal_;
            }
        }
        // MotorDrive evaluates the cut before decrementing shift_left.
        // Preserve the final active cut tick unless that exact estimator
        // invocation resets its gear/shift state. A newly started shift has
        // positive remaining time (authored minimum is greater than 1 tick).
        const bool backwards=speed>.6F?measured.forward_speed<0:motor_input.throttle<-.01F;
        const bool reset_shift=backwards||neutral||motor_.gear<=0||
            motor_.gear>static_cast<int>(profile_.motor.gears)||speed<.5F;
        const bool previous_cut=motor_.shift_left>0&&!reset_shift;
        if(!motor_.update(profile_.motor,motor_input,1.F/120.F,neutral)){
            reset_running();return out;
        }
        const bool launching=launch_left_>0;
        if(launching){
            // Keep the previous free-rev pitch continuous on handbrake release;
            // then converge to the same speed-coupled estimator over the
            // authored converter take-up window. No duplicated audio clock.
            const float remaining=static_cast<float>(launch_left_)/static_cast<float>(profile_.launch_ticks);
            const float floor=std::lerp(profile_.motor.idle,launch_rpm_,remaining);
            motor_.rpm=std::max(motor_.rpm,floor);
            --launch_left_;
        }
        out.valid=true;out.force_authorized=force_authority;out.neutral_rev=neutral;out.launch_active=launching;
        // MotorDrive already uses 0.16 load cut for its estimated shifts. Apply
        // the same cut to this force-driven vehicle's accepted throttle, rather
        // than letting chassis accelerate unrelated to the audible gear change.
        out.shift_cut=previous_cut||motor_.shift_left>0;
        out.throttle=resolved.throttle*(out.shift_cut?.16F:1.F);
        out.brake=resolved.brake;
        if(neutral){out.throttle=0;out.brake=std::max(out.brake,.88F);}
        else if(resolved.service_brake){out.throttle=0;}
        else if(launching){
            // Explicit low-speed, grounded, forward-only accelerator held
            // across neutral release. Bypass the generic brake-release ramp
            // briefly, never exceed the player's requested throttle; the
            // existing solver still limits actual tire force by grip.
            const float requested=std::min(1.F,request.forward);
            out.brake=0;
            out.throttle=std::min(requested,std::max(0.F,out.throttle));
            const float launch_drive=requested*(out.shift_cut?.16F:1.F);
            out.throttle=std::max(out.throttle,launch_drive);
        }
        if(profile_.torque){
            out.has_requested_force=true;
            if(force_authority&&!neutral&&!request.handbrake&&!resolved.service_brake&&
               (launching||out.brake<=.1F)){
                const float ratio=motor_.gear<0?profile_.motor.reverse:
                    (motor_.gear>0?profile_.motor.ratios[static_cast<unsigned>(motor_.gear-1)]:0.F);
                const float shaft=std::min(speed,1000.F)*(30*profile_.motor.final_drive/
                    (std::numbers::pi_v<float>*profile_.motor.radius));
                out.requested_force_n=detail::actuator_force(*profile_.torque,motor_.rpm,shaft,ratio,
                    profile_.motor.final_drive,profile_.motor.radius,mechanical_pedal_,out.shift_cut,measured.forward_speed);
            }
            out.throttle=out.requested_force_n/profile_.torque->actuator_force_n;
        }
        if(!force_authority){out.throttle=0;out.brake=0;}
        out.rpm=motor_.rpm;out.load=motor_.load;out.boost=motor_.boost;out.estimated_gear=motor_.gear;
        return out;
    }
};
} // namespace vice::runtime::module::gameplay::vehicles
