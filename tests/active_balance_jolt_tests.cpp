#include "ragdoll_session_fixture.hpp"
using namespace fixture;
#define CHECK(x) check((x), #x)
struct Sink final : simulation::InteractionEmitter {
    bool emit(std::optional<simulation::DomainId>, std::string, std::vector<std::byte>) override {
        return true;
    }
};
#include "active_balance_fixture.hpp"
void actual(bool active, float perturb) {
    auto domain = Domain::create({901}, "neutral.active-balance", DomainConfig{.worker_threads = 1});
    CHECK(bool(domain));
    auto &d = *domain;
    BoxBodyDesc floor{};
    floor.participant = {55};
    floor.motion = MotionType::static_body;
    floor.position = {0, -.30F, 0};
    floor.half_extents = {4, .30F, 4};
    CHECK(d.create_box(floor));
    const auto c = capsule();
    CHECK(d.create_character(c));
    CHECK(d.set_character_position(c.id, c.position));
    auto p = profile();
    p.quiet_ticks = 16;
    p.parts[0].authored_shape = BoxShapeDesc{{.32F, .2F, .28F}};
    if (active)
        p.active_balance = control();
    std::array<rd::Pose, 2> rest{{{{0, .201F, 0}, {}}, {{0, .641F, 0}, {}}}};
    rd::DomainSession session(d);
    CHECK(session.begin(p, c, rest, 3, initial_clear, true) == rd::Result::applied);
    Sink sink;
    unsigned upright = 0, brace = 0, fallen = 0, ready = 0, powered = 0, perturbed_brace = 0;
    float max_motor = 0;
    bool released_airborne = false;
    float upright_x = 0.F;
    for (std::uint64_t i = 1; i <= 600; ++i) {
        if (i == 80) {
            const auto top = d.body_state(p.parts[1].body);
            CHECK(bool(top));
            CHECK(d.apply_body_impulse(p.parts[1].body, {perturb, 0, 0}, top->position));
        }
        if (i == 170) {
            CHECK(d.destroy_body(floor.participant));
        }
        if (i == 205) {
            floor.position.y = -1.30F;
            CHECK(d.create_box(floor));
        } // a lower test platform
        d.step({i, 1. / 120., {}}, sink);
        CHECK(session.post_step(i) == rd::Result::applied);
        const auto snapshot = session.snapshot();
        CHECK(bool(snapshot) && snapshot->solver_tick == i);
        const auto motor = d.constraint_state(p.links[0].id);
        CHECK(bool(motor) && motor->relative_orientation);
        max_motor = std::max(max_motor, rd::detail::norm(motor->motor_impulses));
        powered += motor->motor_mode == ConstraintMotorMode::position;
        switch (snapshot->balance_phase) {
        case rd::BalancePhase::balancing:
            ++upright;
            break;
        case rd::BalancePhase::stumbling:
            ++brace;
            break;
        case rd::BalancePhase::fallen:
            ++fallen;
            break;
        case rd::BalancePhase::return_ready:
            ++ready;
            break;
        case rd::BalancePhase::inactive:
            CHECK(!active);
            break;
        }
        if (i >= 80 && i < 170 && snapshot->balance_phase == rd::BalancePhase::stumbling)
            ++perturbed_brace;
        if (i == 79)
            upright_x = motor->relative_orientation->x;
        if (active && i == 195) {
            CHECK(snapshot->balance_phase == rd::BalancePhase::fallen);
            CHECK(motor->motor_mode == ConstraintMotorMode::off &&
                  motor->twist_motor_mode == ConstraintMotorMode::off);
            CHECK(!d.character_state(c.id));
            CHECK(session.recover({0, 0, 0}, nobody, true) != rd::Result::applied);
            released_airborne = true;
        }
        if (i <= 225 || snapshot->quiet_ticks < p.quiet_ticks ||
            (active && snapshot->balance_phase != rd::BalancePhase::return_ready))
            continue;
        auto root = d.body_state(p.parts[0].body);
        CHECK(bool(root));
        const auto result = session.recover({root->position.x, -1.F, root->position.z}, nobody, true);
        if (result != rd::Result::applied)
            continue;
        CHECK(d.character_state(c.id) && d.constraint_count() == 0 && d.body_count() == 1);
        std::cout << "active=" << active << " perturb=" << perturb << " upright=" << upright
                  << " stumble=" << brace << " fallen=" << fallen << " ready=" << ready
                  << " powered=" << powered << " perturbation_brace=" << perturbed_brace
                  << " max_motor_impulse=" << max_motor << " settled_qx=" << upright_x << " return_tick=" << i
                  << '\n';
        if (active)
            CHECK(upright && brace && fallen && ready && powered && perturbed_brace &&
                  std::abs(upright_x) > .02F && max_motor > .0001F && released_airborne);
        else
            CHECK(!powered && max_motor == 0);
        return;
    }
    CHECK(false);
}
int main() {
    auto p = profile();
    auto b = control();
    CHECK(rd::balance_detail::valid(b, p));
    b.support_parts = 4;
    CHECK(!rd::balance_detail::valid(b, p));
    b = control();
    b.links[0].neutral.x = 2;
    CHECK(!rd::balance_detail::valid(b, p));
    actual(false, 1.8F);
    actual(true, 1.8F);
    actual(true, -1.8F);
}
