#include <vice/runtime/weapon_simulation.hpp>

#include <array>
#include <iostream>

namespace {
using namespace vice::runtime;

constexpr WeaponConfig continuous{
    .capacity = 4, .recovery_ticks = 2, .reload_ticks = 3,
    .mode = WeaponTriggerMode::continuous,
};
constexpr WeaponInput trigger{.trigger = true};
constexpr WeaponInput reload{.reload_pressed = true};

bool trigger_behavior() {
    WeaponState state{.loaded = 2};
    if (step_weapon(continuous, state, trigger) != WeaponEvent::fired ||
        step_weapon(continuous, state, trigger) != WeaponEvent::none ||
        step_weapon(continuous, state, trigger) != WeaponEvent::fired ||
        step_weapon(continuous, state, trigger) != WeaponEvent::none ||
        step_weapon(continuous, state, trigger) != WeaponEvent::none ||
        step_weapon(continuous, state, {}) != WeaponEvent::none ||
        step_weapon(continuous, state, trigger) != WeaponEvent::empty) return false;
    auto single = continuous;
    single.mode = WeaponTriggerMode::single;
    state = WeaponState{.loaded = 2};
    return step_weapon(single, state, trigger) == WeaponEvent::fired &&
        step_weapon(single, state, trigger) == WeaponEvent::none &&
        step_weapon(single, state, trigger) == WeaponEvent::none &&
        state.loaded == 1 &&
        step_weapon(single, state, {}) == WeaponEvent::none &&
        step_weapon(single, state, trigger) == WeaponEvent::fired;
}

bool reload_and_restore() {
    WeaponState state{.loaded = 1, .reserve = 2};
    if (step_weapon(continuous, state, {.trigger = true, .reload_pressed = true}) !=
        WeaponEvent::reload_started) return false;
    if (state.loaded != 1 || state.reserve != 2 ||
        step_weapon(continuous, state, trigger) != WeaponEvent::none) return false;
    auto restored = state;
    constexpr std::array inputs{trigger, trigger, trigger, reload};
    constexpr std::array expected{WeaponEvent::none, WeaponEvent::reload_finished,
                                  WeaponEvent::fired, WeaponEvent::none};
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        if (step_weapon(continuous, state, inputs[i]) != expected[i] ||
            step_weapon(continuous, restored, inputs[i]) != expected[i] ||
            state.loaded != restored.loaded || state.reserve != restored.reserve ||
            state.phase != restored.phase || state.ticks_remaining != restored.ticks_remaining ||
            state.trigger_held != restored.trigger_held) return false;
    }
    return state.loaded == 2 && state.reserve == 0 && valid_weapon_state(continuous, state);
}

bool invalid_snapshot() {
    WeaponState invalid{.loaded = 1, .phase = WeaponPhase::reloading};
    return !valid_weapon_state(continuous, invalid) &&
        step_weapon(continuous, invalid, trigger) == WeaponEvent::none &&
        invalid.loaded == 1 && !invalid.trigger_held && invalid.phase == WeaponPhase::reloading;
}
} // namespace

int main() {
    if (!trigger_behavior()) {
        std::cerr << "Trigger behavior diverged\n";
        return 1;
    }
    if (!reload_and_restore()) {
        std::cerr << "Reload or restored state diverged\n";
        return 1;
    }
    if (!invalid_snapshot()) {
        std::cerr << "Invalid state was accepted\n";
        return 1;
    }
    return 0;
}
