#pragma once
#include "ragdoll_session_fixture.hpp"
namespace fixture {
inline rd::BalanceProfile control() {
    rd::BalanceProfile b{};
    b.support_parts = 1;
    b.support_radius = .055F;
    b.fall_radius = .60F;
    b.upright_min_dot = .97F;
    b.fall_min_dot = .30F;
    b.prediction_seconds = .07F;
    b.brace_strength = .35F;
    b.no_support_grace_ticks = 16;
    b.continuous_recovery_ticks = 12;
    // This non-character calibration has two dynamic rectangular blocks, no pinned base.
    auto &d = b.links[0];
    d.neutral = {.08F, 0, 0};
    d.brace = {-.15F, 0, 0};
    d.forward_response = {0, 0, -.3F};
    d.side_response = {-.35F, 0, 0};
    d.frequency_hz = 5;
    d.damping_ratio = .9F;
    d.swing_torque = 80;
    d.twist_torque = 80;
    return b;
}
} // namespace fixture
