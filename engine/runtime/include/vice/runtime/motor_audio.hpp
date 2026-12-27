#pragma once
#include <vice/runtime/module_api.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace vice::runtime::module {
// Audio-only automatic for force-driven vehicles. If physics already simulates the
// crank, pass its measurements directly to Context::control_motor instead.
struct MotorTune {
    float idle = 800, limit = 6000, radius = .34F, final_drive = 3.4F, reverse = 3.2F;
    float stall = 2000, shift_seconds = .17F, induction_start = 2000, induction_full = 4200;
    std::array<float, 10> ratios{3.6F, 2.2F, 1.52F, 1.14F, .9F, .72F};
    unsigned gears = 6;
    // Optional zero-pedal threshold at full brake. Zero keeps legacy coasting.
    float brake_downshift_rpm = 0;
    float free_attack_seconds=.19F, free_release_seconds=.43F;
    bool valid() const noexcept {
        if (!(idle >= 100 && idle < stall && stall < limit && limit <= 30000 &&
              radius >= .05F && radius <= 5 && final_drive > 0 && final_drive <= 50 &&
              reverse > 0 && reverse <= 50 && shift_seconds >= .04F && shift_seconds <= 2 &&
              induction_start >= 0 && induction_start < induction_full && induction_full <= 30000 &&
              (brake_downshift_rpm == 0 ||
               (brake_downshift_rpm >= idle * 1.5F && brake_downshift_rpm < limit)) &&
              free_attack_seconds>=.02F && free_attack_seconds<=2 &&
              free_release_seconds>=.02F && free_release_seconds<=2 &&
              gears && gears <= ratios.size())) return false;
        float prev = 100;
        for (unsigned i = 0; i < gears; ++i) {
            if (!(ratios[i] > 0 && ratios[i] < prev)) return false;
            prev = ratios[i];
        }
        return true;
    }
};
struct MotorDrive {
    float rpm = 0, load = 0, boost = 0, shift_left = 0, hold = 0;
    int gear = 1;
    bool update(const MotorTune& t, const VehicleSnapshot& v, float seconds, bool neutral = false) noexcept {
        if (!t.valid() || !std::isfinite(v.forward_speed) || !std::isfinite(v.throttle) ||
            !std::isfinite(v.brake) || !(seconds > 0 && seconds <= 1)) return false;
        if (rpm == 0) rpm = t.idle;
        const float speed = std::abs(v.forward_speed);
        const bool backwards = speed > .6F ? v.forward_speed < 0 : v.throttle < -.01F;
        const bool opposing = speed > .6F && v.throttle * v.forward_speed < 0;
        const float pedal = opposing && !neutral ? 0.F : std::min(1.F, std::abs(v.throttle));
        const float shaft = std::min(speed, 1000.F) * (30 * t.final_drive / (std::numbers::pi_v<float> * t.radius));
        bool contact = false;
        for (const auto& wheel : v.wheels) contact |= wheel.grounded != 0;
        if (backwards || neutral || gear <= 0 || gear > static_cast<int>(t.gears) || speed < .5F) {
            gear = neutral ? 0 : backwards ? -1 : 1;
            shift_left = hold = 0;
        }
        const int steps = static_cast<int>(std::ceil(seconds * 120));
        const float dt = seconds / static_cast<float>(steps);
        for (int step = 0; step < steps; ++step) {
            auto ratio = [&] { return gear > 0 ? t.ratios[static_cast<unsigned>(gear - 1)] : t.reverse; };
            hold = std::max(0.F, hold - dt);
            if (contact && gear > 0 && hold <= 0) {
                const float up = std::lerp(t.stall * 1.1F, t.limit * .965F, pedal);
                const float brake = t.brake_downshift_rpm > 0 && pedal <= .025F
                    ? std::clamp(v.brake, 0.F, 1.F) : 0.F;
                const float down = std::lerp(std::lerp(t.idle * 1.5F, t.limit * .53F, pedal),
                                              t.brake_downshift_rpm, brake);
                // Closed throttle cannot trigger the corresponding upshift.
                // Check the lower gear against its projected shaft speed first.
                const float ceiling = std::lerp(up, t.limit, brake) * .91F;
                const int was = gear;
                if (pedal > .025F && gear < static_cast<int>(t.gears) && shaft * ratio() > up) ++gear;
                else if (gear > 1 && shaft * ratio() < down
                         && shaft * t.ratios[static_cast<unsigned>(gear - 2)] < ceiling) --gear;
                if (gear != was) {
                    shift_left = t.shift_seconds;
                    hold = t.shift_seconds + .18F;
                }
            }
            const bool free = neutral || !contact;
            const float coupled = std::max(t.idle, shaft * ratio());
            const float converter = (t.stall - t.idle) * pedal *
                std::clamp(1.F - (coupled - t.idle) / (t.limit - t.idle), 0.F, 1.F);
            const float goal = free ? std::lerp(t.idle, t.limit, pedal) : coupled + converter;
            const float response = free ? (goal > rpm ? t.free_attack_seconds : t.free_release_seconds) :
                shift_left > 0 ? t.shift_seconds * .34F : (goal > rpm ? .095F : .135F);
            rpm += (std::min(t.limit, goal) - rpm) * -std::expm1(-dt / response);
            const float cut = shift_left > 0 ? .16F : 1.F;
            const float demand = pedal * cut * (free ? .68F : 1.F);
            load += (demand - load) * -std::expm1(-dt / .048F);
            const float u = std::clamp((rpm - t.induction_start) / (t.induction_full - t.induction_start), 0.F, 1.F);
            const float pressure = demand * demand * u*u*(3 - 2*u);
            boost += (pressure - boost) * -std::expm1(-dt / (pressure > boost ? .078F : .035F));
            shift_left = std::max(0.F, shift_left - dt);
        }
        return true;
    }
};
} // namespace vice::runtime::module
