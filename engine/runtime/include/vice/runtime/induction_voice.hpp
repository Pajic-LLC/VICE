#pragma once
#include <vice/runtime/motor_drivetrain.hpp>

namespace vice::runtime::module::gameplay::vehicles {
// Belt-driven induction has an audible bypass response separate from the
// transmission torque cut. This opt-in control only changes presentation.
struct InductionProfile {
    float onset_rpm, full_rpm;
    float opening_seconds, closing_seconds;
    float shift_retention, free_rev_gain;
    float rearm_pedal, trigger_pedal;
    unsigned retrigger_ticks;
    // Opt in to a slower pressure recovery after torque returns. Retain
    // a fresh pedal edge across the cut only while the request persists.
    float shift_recovery_seconds = 0;
    // Peak fractional pressure variation under sustained load. No pitch
    // modulation or second playback clock. Zero preserves the original gain.
    float pressure_variation = 0;
    std::uint32_t pressure_seed = 1;
    // Optional bypass fall time for a powered upshift. Zero uses the
    // normal closing response. Rev matching follows observed RPM rise.
    float upshift_fall_seconds = 0;
    float downshift_gain = 0;
    // Feed-through before full bypass closure. A fast throttle blip
    // excites the belt at current crank speed even below boost onset.
    float pedal_presence = 0;
};
struct InductionFrame {
    float gain = 0;
    bool tip_in = false;
    // Residual pressure at a pedal release, once per opening. A torque
    // reduction with the pedal held does not vent the intake.
    float release = 0;
};

class InductionVoice {
    InductionProfile profile_{};
    float gain_ = 0;
    std::uint32_t state_ = 1;
    float slow_ = 0, fast_ = 0;
    float noise() noexcept {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return static_cast<float>(state_ >> 8) / 8388608.F - 1.F;
    }
    float pressure(float depth) noexcept {
        // Independent slow drift and intake flutter. Smooth at the control
        // rate and limit the excursion before scaling the bypass envelope.
        slow_ += .026F * (noise() - slow_);
        fast_ += .19F * (noise() - fast_);
        return 1.F + depth * std::tanh(6.F * slow_ + 1.9F * fast_);
    }
    unsigned cooldown_ = 0;
    bool recovering_ = false;
    int gear_ = 0, direction_ = 0;
    float previous_rpm_ = 0;
    bool configured_ = false, armed_ = false, loaded_ = false;
public:
    bool configure(InductionProfile p) noexcept {
        *this = {};
        if (!(p.onset_rpm >= 0 && p.onset_rpm < p.full_rpm && p.full_rpm <= 30000 &&
              p.opening_seconds > 0 && p.opening_seconds <= 2 &&
              p.closing_seconds > 0 && p.closing_seconds <= 2 &&
              p.shift_retention >= 0 && p.shift_retention <= 1 &&
              p.free_rev_gain >= 0 && p.free_rev_gain <= 1 &&
              p.rearm_pedal >= 0 && p.rearm_pedal < p.trigger_pedal && p.trigger_pedal <= 1 &&
              p.retrigger_ticks <= 1200 && p.shift_recovery_seconds >= 0 && p.shift_recovery_seconds <= 2 &&
              p.pressure_variation >= 0 && p.pressure_variation <= .5F &&
              p.upshift_fall_seconds >= 0 && p.upshift_fall_seconds <= 2 &&
              p.downshift_gain >= 0 && p.downshift_gain <= 1 && p.pedal_presence >= 0 && p.pedal_presence <= 1)) return false;
        profile_ = p;
        state_ = p.pressure_seed ? p.pressure_seed : 1;
        configured_ = true;
        return true;
    }

    // Call at 120 Hz with the admitted absolute pedal before shift cut.
    // Pass zero pedal for service braking and opposing input. A new tip-in
    // needs a released sample, including after ignition or authority changes.
    InductionFrame step(const LinkedDrive& drive, float pedal, bool running) noexcept {
        if (!configured_ || !running || !drive.valid || !drive.force_authorized ||
            !(drive.rpm >= 100 && drive.rpm <= 30000 && pedal >= 0 && pedal <= 1)) {
            slow_ = fast_ = previous_rpm_ = 0;
            direction_ = gear_ = 0;
            gain_ = 0;
            cooldown_ = 0;
            armed_ = loaded_ = recovering_ = false;
            return {};
        }
        const auto& p = profile_;
        if (cooldown_) --cooldown_;
        const float release = loaded_ && pedal <= p.rearm_pedal ? gain_ : 0;
        if (pedal <= p.rearm_pedal) {
            armed_ = true;
            loaded_ = false;
        } else if (pedal >= p.trigger_pedal) loaded_ = true;
        const bool edge = armed_ && pedal >= p.trigger_pedal;
        const bool fire = edge && !cooldown_ && !drive.shift_cut;
        const bool delayed = p.shift_recovery_seconds > 0 && drive.shift_cut;
        if (edge && !delayed) armed_ = false;
        if (pedal <= p.rearm_pedal) recovering_ = false;
        else if (delayed) recovering_ = true;
        if (fire) cooldown_ = p.retrigger_ticks;
        const float u = std::clamp((drive.rpm - p.onset_rpm) / (p.full_rpm - p.onset_rpm), 0.F, 1.F);
        float target = pedal * pedal * u * u * (3.F - 2.F*u);
        target += p.pedal_presence * pedal * (1.F-target);
        if (drive.neutral_rev) target *= p.free_rev_gain;
        const int gear = drive.estimated_gear;
        if (!drive.shift_cut || drive.neutral_rev || gear <= 0 || gear_ <= 0) direction_ = 0;
        else if (gear != gear_) direction_ = gear > gear_ ? 1 : -1;
        // First few ticks carry the strongest blip. A falling or stationary
        // shaft cannot produce a repeated blip, even with the cut held.
        const float rise = std::clamp((drive.rpm - previous_rpm_) * (120.F / std::max(100.F, p.full_rpm)), 0.F, 1.F);
        previous_rpm_ = drive.rpm;
        gear_ = gear;
        if (drive.shift_cut) {
            target = std::min(gain_, target * p.shift_retention);
            if (direction_ < 0)
                target = std::max(target, p.downshift_gain * rise * u);
        }
        const float attack = recovering_ ? p.shift_recovery_seconds : p.opening_seconds;
        const float fall = direction_ > 0 && pedal > p.rearm_pedal && p.upshift_fall_seconds > 0
            ? p.upshift_fall_seconds : p.closing_seconds;
        const float tau = target > gain_ ? (direction_ < 0 ? p.opening_seconds : attack) : fall;
        gain_ += (target - gain_) * -std::expm1(-1.F / (120.F * tau));
        if (!drive.shift_cut && gain_ >= target - .01F) recovering_ = false;
        if (gain_ < 1.e-5F && target == 0) gain_ = 0;
        const float scale = p.pressure_variation > 0 ? pressure(p.pressure_variation) : 1.F;
        return {std::min(1.F, gain_ * scale), fire, release};
    }
};

// For RPM-addressed recordings. Estimate forward motion over a short
// interval so noise on a held throttle cannot sustain a repeated grain.
// Call once per 120 Hz tick. Multiply the requested take mix by the result.
class SweepMotion {
    float last_ = 0, motion_ = 0;
    bool active_ = false;
public:
    float step(float seconds, bool pulling) noexcept {
        if (!pulling || !(seconds >= 0 && std::isfinite(seconds))) {
            *this = {};
            return 0;
        }
        if (!active_) motion_ = 1;
        else {
            // Cap seeks at normal speed. Backward corrections count against
            // forward motion so oscillating RPM does not read as acceleration.
            const float rate = std::clamp((seconds - last_) * 120.F, -1.F, 1.F);
            motion_ += (rate - motion_) * .085F;
        }
        active_ = true;
        last_ = seconds;
        const float u = std::clamp((motion_ - .08F) / .34F, 0.F, 1.F);
        return u*u*(3.F-2.F*u);
    }
};
} // namespace vice::runtime::module::gameplay::vehicles
