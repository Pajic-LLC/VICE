#pragma once
#include <algorithm>
#include <cmath>
#include <vice/runtime/motor_drivetrain.hpp>
#include <vice/runtime/vehicle_ignition.hpp>

namespace vice::runtime::module::gameplay::vehicles {
// Optional load envelope for a crank-synchronous crossfade at 120 Hz.
// Keep the measured shaft speed and induction path independent.
class ExhaustLoad {
    float load_ = 0;

public:
    float step(float demand, float rpm, bool shift_cut) noexcept {
        if (!std::isfinite(demand) || !std::isfinite(rpm) || rpm <= 0)
            return load_ = 0;
        demand = std::clamp(demand, 0.F, 1.F);
        const float rise = std::clamp(rpm / 12000.F, .17F, .60F);
        const float rate = shift_cut ? .74F : (demand > load_ ? rise : .31F);
        load_ += (demand - load_) * rate;
        return load_;
    }
};

// Audio envelope only. Call once per 120 Hz lifecycle tick. The start cue
// covers cranking through catch and overlaps the bank by blend_ticks.
struct CombustionProfile {
    float fast_idle_rpm = 0;
    unsigned settle_ticks = 0, blend_ticks = 0, stop_ticks = 0;
    float downshift_load = 0;
};

struct CombustionFrame {
    float rpm = 0, load = 0, boost = 0, gain = 0;
    bool start_cue = false, stop_cue = false, cancel_cue = false;
};

class CombustionVoice {
    MotorTune tune_{};
    CombustionProfile profile_{};
    unsigned warm_ = 0, fade_ = 0, coast_ = 0;
    int gear_ = 0;
    float blip_ = 0, last_rpm_ = 0, last_gain_ = 0;
    bool configured_ = false, starting_ = false;

public:
    bool configure(const MotorTune& tune, CombustionProfile p) noexcept {
        *this = {};
        if (!tune.valid() || !(p.fast_idle_rpm >= tune.idle && p.fast_idle_rpm <= tune.limit &&
            p.settle_ticks && p.settle_ticks <= 72000 && p.blend_ticks && p.blend_ticks <= 600 &&
            p.stop_ticks && p.stop_ticks <= 600 && p.downshift_load >= 0 && p.downshift_load <= 1))
            return false;
        tune_ = tune;
        profile_ = p;
        configured_ = true;
        return true;
    }

    CombustionFrame step(ignition::Output ignition, const LinkedDrive& drive) noexcept {
        CombustionFrame out{tune_.idle};
        if (!configured_) return out;
        if (ignition.mode == ignition::Mode::starting) {
            starting_ = true;
            out.start_cue = ignition.began_start && ignition.combustion_voice_gain > 0;
            coast_ = 0;
            gear_ = 0;
            blip_ = last_gain_ = 0;
            out.rpm = profile_.fast_idle_rpm;
            return out;
        }
        if (ignition.mode == ignition::Mode::off) {
            starting_ = false;
            out.cancel_cue = ignition.start_cancelled;
            if (ignition.stopped && !out.cancel_cue && last_gain_ > 0) {
                out.stop_cue = true;
                coast_ = profile_.stop_ticks;
            }
            if (coast_) {
                const float t = static_cast<float>(--coast_) / static_cast<float>(profile_.stop_ticks);
                out.rpm = std::lerp(100.F, last_rpm_, t);
                out.gain = last_gain_ * t * t;
            }
            if (!coast_) last_gain_ = 0;
            gear_ = 0;
            blip_ = 0;
            return out;
        }
        if (starting_) {
            warm_ = profile_.settle_ticks;
            fade_ = profile_.blend_ticks;
            starting_ = false;
        }
        coast_ = 0;
        if (!drive.valid || !(ignition.combustion_voice_gain > 0 && ignition.combustion_voice_gain <= 1)) {
            last_gain_ = 0;
            out.cancel_cue = true;
            return out;
        }
        const float warm = static_cast<float>(warm_) / static_cast<float>(profile_.settle_ticks);
        if (warm_) --warm_;
        if (fade_) --fade_;
        const float blend = 1.F - static_cast<float>(fade_) / static_cast<float>(profile_.blend_ticks);
        out.rpm = std::max(drive.rpm, std::lerp(tune_.idle, profile_.fast_idle_rpm, warm * warm));
        if (drive.shift_cut && drive.estimated_gear > 0 && drive.estimated_gear < gear_)
            blip_ = profile_.downshift_load;
        gear_ = drive.estimated_gear;
        out.load = std::max(drive.load, blip_);
        blip_ *= .91F;
        out.boost = drive.boost;
        out.gain = std::sqrt(blend) * ignition.combustion_voice_gain;
        last_rpm_ = out.rpm;
        last_gain_ = out.gain;
        return out;
    }
};
} // namespace vice::runtime::module::gameplay::vehicles
