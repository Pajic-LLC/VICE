// Optional dynamic articulated balance. No body pose writes, root pin, added
// locomotion impulse, game-specific skeleton, clip, damage or impact model.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vice/rigid_body/rigid_body.hpp>
#include <vice/rigid_body/contact_footprint.hpp>

namespace vice::rigid_body::ragdoll {
enum class BalancePhase { inactive, balancing, stumbling, fallen, return_ready };
struct BalanceLink {
    // Authored constraint-space angles: twist X, swing vector Y/Z (radians).
    math::Vec3 neutral{}, forward_response{}, side_response{}, brace{};
    float frequency_hz = 0, damping_ratio = 0, swing_torque = 0, twist_torque = 0;
    std::optional<AngularDriveSpring> physical_spring;
};
struct BalanceProfile {
    std::array<BalanceLink, 15> links{};
    std::uint16_t support_parts = 0; // authored contact patches, indices in physical graph
    math::Vec3 local_up{0, 1, 0}, local_forward{0, 0, 1};
    float support_radius = 0, fall_radius = 0, upright_min_dot = 0, fall_min_dot = 0;
    float prediction_seconds = 0, brace_strength = 0;
    unsigned no_support_grace_ticks = 0, continuous_recovery_ticks = 0;
    // Opt in per actor: use only its currently measured support surfaces.
    bool clipped_support = false;
};
namespace balance_detail {
inline math::Vec3 plus(math::Vec3 a, math::Vec3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline math::Vec3 scaled(math::Vec3 a, float v) noexcept { return {a.x * v, a.y * v, a.z * v}; }
inline bool finite3(math::Vec3 v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
// Horizontal reference only. A sole may project inside the measured footprint
// or past its edge; an empty, steep, or invalid contact must never count.
inline std::optional<math::Vec3> clipped_support_xz(std::span<const QueryHit> hits,
                                                   math::Vec3 support_com) noexcept {
    support::ContactFootprint patch;
    for (const auto& hit : hits)
        if (hit.participant && !hit.trigger && finite3(hit.normal) && finite3(hit.point) && hit.normal.y >= .65F)
            patch.add(hit.point);
    if (const auto measured = patch.evaluate(support_com))
        return math::Vec3{support_com.x - measured->outside.x, 0, support_com.z - measured->outside.z};
    return std::nullopt;
}
inline float norm3(math::Vec3 v) noexcept { return std::hypot(v.x, v.y, v.z); }
inline bool between(float v, float lo, float hi) noexcept { return std::isfinite(v) && v >= lo && v <= hi; }
inline math::Vec3 turned(math::Quat q, math::Vec3 v) noexcept {
    auto m = math::rotation(q);
    return {m(0, 0) * v.x + m(0, 1) * v.y + m(0, 2) * v.z, m(1, 0) * v.x + m(1, 1) * v.y + m(1, 2) * v.z,
            m(2, 0) * v.x + m(2, 1) * v.y + m(2, 2) * v.z};
}
inline math::Quat target(math::Vec3 a) noexcept {
    const float swing = std::hypot(a.y, a.z), k = swing > 1e-6F ? std::sin(swing * .5F) / swing : .5F;
    const float y = a.y * k, z = a.z * k, c = std::cos(swing * .5F), x = std::sin(a.x * .5F),
                w = std::cos(a.x * .5F);
    return {c * x, y * w + z * x, z * w - y * x, c * w};
}
template <class Physical> bool valid(const BalanceProfile &b, const Physical &p) noexcept {
    if (p.count < 2 || p.count > 16 || !b.support_parts ||
        (static_cast<unsigned>(b.support_parts) >> p.count) || !between(norm3(b.local_up), .9999F, 1.0001F) ||
        !between(norm3(b.local_forward), .9999F, 1.0001F) ||
        !between(math::dot(b.local_up, b.local_forward), -.0001F, .0001F) ||
        !between(b.support_radius, .02F, 2) || !between(b.fall_radius, b.support_radius + .01F, 4) ||
        !between(b.upright_min_dot, .1F, 1) || !between(b.fall_min_dot, -.9F, b.upright_min_dot - .01F) ||
        !between(b.prediction_seconds, 0, .25F) || !between(b.brace_strength, .05F, 1) ||
        !b.no_support_grace_ticks || b.no_support_grace_ticks > 120 || !b.continuous_recovery_ticks ||
        b.continuous_recovery_ticks > 600)
        return false;
    for (unsigned i = 0; i + 1 < p.count; ++i) {
        const auto &a = b.links[i];
        const auto &l = p.links[i];
        if (!finite3(a.neutral) || !finite3(a.forward_response) || !finite3(a.side_response) ||
            !finite3(a.brace) || !between(norm3(a.forward_response), 0, 3) ||
            !between(norm3(a.side_response), 0, 3) || !between(a.frequency_hz, .05F, 30) ||
            !between(a.damping_ratio, .1F, 3) || !between(a.swing_torque, .001F, 10000) ||
            !between(a.twist_torque, .001F, 10000))
            return false;
        if (a.physical_spring &&
            (!between(a.physical_spring->stiffness_nm_per_rad,.001F,1.e6F) ||
             !between(a.physical_spring->damping_nm_s_per_rad,0,1.e5F))) return false;
        for (auto v : {a.neutral, a.brace})
            if (!between(v.x, l.twist_min, l.twist_max) || std::hypot(v.y, v.z) > l.swing_half_angle)
                return false;
    }
    return true;
}
} // namespace balance_detail

// No independent solver clock: owner calls once after each *observed* Jolt step.
// Real grounded contacts and measured COM/velocity determine the next target.
// When support is lost, the solver is allowed to fall; an off-balance actor
// cannot be lifted or translated by this controller.
class ActiveBalance {
  public:
    [[nodiscard]] BalancePhase phase() const noexcept { return phase_; }
    [[nodiscard]] bool powered() const noexcept { return powered_; }
    template <class D, class P>
    bool after_solver_step(D &domain, const P &p, const BalanceProfile &b, bool quiet) {
        using namespace balance_detail;
        QueryFilter filter{};
        filter.include_dynamic = false;
        filter.include_triggers = false;
        if (fallen_) {
            // Slow motion at the apex of a fall is not a supported recovery.
            bool resting = false;
            if (quiet)
                for (unsigned i = 0; i < p.count && !resting; ++i)
                    for (const auto &h : domain.body_contacts(p.parts[i].body, .005F, filter))
                        if (h.participant && !h.trigger && finite3(h.normal) && h.normal.y >= .65F) {
                            resting = true;
                            break;
                        }
            quiet_ = resting ? std::min(quiet_ + 1U, b.continuous_recovery_ticks) : 0U;
            phase_ =
                quiet_ >= b.continuous_recovery_ticks ? BalancePhase::return_ready : BalancePhase::fallen;
            return true;
        }
        math::Vec3 com{}, velocity{}, feet{};
        float mass = 0;
        unsigned grounded = 0;
        auto root = domain.body_state(p.parts[0].body);
        if (!root)
            return false;
        for (unsigned i = 0; i < p.count; ++i) {
            const auto body = domain.body_state(p.parts[i].body);
            if (!body || !between(body->mass, .000001F, 1000000.F) || !finite3(body->position) ||
                !finite3(body->linear_velocity))
                return false;
            com = plus(com, scaled(body->position, body->mass));
            velocity = plus(velocity, scaled(body->linear_velocity, body->mass));
            mass += body->mass;
            if ((b.support_parts & (1U << i)) == 0)
                continue;
            if (b.clipped_support) {
                // The single penetration witness can jump between extremities of a
                // planted foot as the supporting collider's origin or size changes.
                // Project this support body's COM onto the *measured* patch. Its
                // projection cannot invent support past a ledge or after liftoff.
                if constexpr (requires { domain.body_contact_patch(p.parts[i].body, .005F, filter); }) {
                    const auto hits = domain.body_contact_patch(p.parts[i].body, .005F, filter);
                    if (const auto point = clipped_support_xz(hits, body->position)) {
                        feet = plus(feet, *point);
                        ++grounded;
                    }
                } else return false;
                continue;
            }
            math::Vec3 center{};
            unsigned count = 0;
            for (const auto &h : domain.body_contacts(p.parts[i].body, .005F, filter)) {
                if (!h.participant || h.trigger || !finite3(h.normal) || !finite3(h.point) ||
                    h.normal.y < .65F)
                    continue;
                center = plus(center, h.point);
                ++count;
            }
            if (count) {
                feet = plus(feet, scaled(center, 1.F / static_cast<float>(count)));
                ++grounded;
            }
        }
        if (!(mass > 0) || !std::isfinite(mass))
            return false;
        com = scaled(com, 1.F / mass);
        velocity = scaled(velocity, 1.F / mass);
        const auto up = turned(root->orientation, b.local_up);
        auto forward = turned(root->orientation, b.local_forward);
        forward.y = 0;
        const float fl = norm3(forward);
        if (!finite3(up) || !std::isfinite(fl))
            return false;
        if (fl > .0001F)
            forward = scaled(forward, 1.F / fl);
        const math::Vec3 side{forward.z, 0, -forward.x};
        math::Vec3 error{};
        float drift = 0;
        if (grounded) {
            feet = scaled(feet, 1.F / static_cast<float>(grounded));
            error = plus(com, scaled(velocity, b.prediction_seconds)) - feet;
            error.y = 0;
            drift = norm3(error);
            unsupported_ = 0;
        } else
            unsupported_ = std::min(unsupported_ + 1U, b.no_support_grace_ticks);
        if (!finite3(error) || !std::isfinite(drift))
            return false;
        fallen_ = unsupported_ >= b.no_support_grace_ticks || up.y < b.fall_min_dot ||
                  (grounded && drift > b.fall_radius);
        const bool brace = !grounded || up.y < b.upright_min_dot || drift > b.support_radius;
        quiet_ = !fallen_ && !brace && quiet ? std::min(quiet_ + 1U, b.continuous_recovery_ticks) : 0;
        phase_ = fallen_                                 ? BalancePhase::fallen
                 : quiet_ >= b.continuous_recovery_ticks ? BalancePhase::return_ready
                 : brace                                 ? BalancePhase::stumbling
                                                         : BalancePhase::balancing;
        const float f =
            std::clamp(math::dot(error, forward) / b.support_radius + math::dot(up, forward), -1.F, 1.F);
        const float s =
            std::clamp(math::dot(error, side) / b.support_radius + math::dot(up, side), -1.F, 1.F);
        for (unsigned i = 0; i + 1 < p.count; ++i) {
            const auto &a = b.links[i];
            const auto &l = p.links[i];
            if (fallen_ && !powered_)
                continue;
            auto v = plus(plus(brace ? a.brace : a.neutral, scaled(a.forward_response, f)),
                          scaled(a.side_response, s));
            v.x = std::clamp(v.x, l.twist_min, l.twist_max);
            const auto angle = std::hypot(v.y, v.z);
            if (angle > l.swing_half_angle && angle > 0) {
                const auto scale = l.swing_half_angle / angle;
                v.y *= scale;
                v.z *= scale;
            }
            const auto gain = brace ? b.brace_strength : 1.F;
            if (!fallen_ && powered_ && last_gain_[i] == gain && norm3(v - last_[i]) < .0005F)
                continue;
            SwingTwistMotorDesc m{};
            if (fallen_) {
                m.swing_mode = m.twist_mode = ConstraintMotorMode::off;
            } else {
                m.target_orientation = target(v);
                m.drive_spring = {a.frequency_hz, a.damping_ratio};
                if (a.physical_spring)
                    m.physical_spring=AngularDriveSpring{a.physical_spring->stiffness_nm_per_rad*gain,
                                                         a.physical_spring->damping_nm_s_per_rad*gain};
                m.max_swing_axis_torque = a.swing_torque * gain;
                m.max_twist_torque = a.twist_torque * gain;
            }
            if (!domain.set_swing_twist_motor(l.id, m))
                return false;
            last_[i] = v;
            last_gain_[i] = gain;
        }
        powered_ = !fallen_;
        return true;
    }

  private:
    BalancePhase phase_ = BalancePhase::inactive;
    bool powered_ = false, fallen_ = false;
    unsigned unsupported_ = 0, quiet_ = 0;
    std::array<math::Vec3, 15> last_{};
    std::array<float, 15> last_gain_{};
};
} // namespace vice::rigid_body::ragdoll
