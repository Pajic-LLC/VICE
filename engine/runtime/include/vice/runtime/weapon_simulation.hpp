#pragma once

#include <algorithm>
#include <cstdint>

namespace vice::runtime {

enum class WeaponTriggerMode : std::uint8_t { single, continuous };
enum class WeaponPhase : std::uint8_t { ready, recovery, reloading };
enum class WeaponEvent : std::uint8_t { none, fired, empty, reload_started, reload_finished };

// Timings are authored gameplay values in fixed simulation ticks.
struct WeaponConfig {
    std::uint32_t capacity = 0;
    std::uint32_t recovery_ticks = 0;
    std::uint32_t reload_ticks = 0;
    WeaponTriggerMode mode = WeaponTriggerMode::single;
};

// Persist these fields with the owning entity to resume an action in progress.
struct WeaponState {
    std::uint32_t loaded = 0;
    std::uint32_t reserve = 0;
    std::uint32_t ticks_remaining = 0;
    WeaponPhase phase = WeaponPhase::ready;
    bool trigger_held = false;
};

struct WeaponInput {
    bool trigger = false;
    bool reload_pressed = false;
};

[[nodiscard]] constexpr bool valid_weapon_config(const WeaponConfig& config) noexcept {
    return config.capacity > 0 && config.recovery_ticks > 0 && config.reload_ticks > 0 &&
        (config.mode == WeaponTriggerMode::single || config.mode == WeaponTriggerMode::continuous);
}

[[nodiscard]] constexpr bool valid_weapon_state(
    const WeaponConfig& config, const WeaponState& state
) noexcept {
    if (!valid_weapon_config(config) || state.loaded > config.capacity) return false;
    switch (state.phase) {
    case WeaponPhase::ready: return state.ticks_remaining == 0;
    case WeaponPhase::recovery:
        return state.ticks_remaining > 0 && state.ticks_remaining <= config.recovery_ticks;
    case WeaponPhase::reloading:
        return state.ticks_remaining > 0 && state.ticks_remaining <= config.reload_ticks &&
            state.loaded < config.capacity && state.reserve > 0;
    }
    return false;
}

// Advance exactly one fixed tick. The caller owns input sampling and consumes
// the event once for gameplay or presentation. Invalid snapshots stay intact.
[[nodiscard]] constexpr WeaponEvent step_weapon(
    const WeaponConfig& config, WeaponState& state, const WeaponInput input
) noexcept {
    if (!valid_weapon_state(config, state)) return WeaponEvent::none;
    const bool trigger_pressed = input.trigger && !state.trigger_held;
    state.trigger_held = input.trigger;

    if (state.ticks_remaining > 0) {
        --state.ticks_remaining;
        if (state.ticks_remaining > 0) return WeaponEvent::none;
        const bool reload_finished = state.phase == WeaponPhase::reloading;
        state.phase = WeaponPhase::ready;
        if (reload_finished) {
            const auto transfer = std::min(config.capacity - state.loaded, state.reserve);
            state.loaded += transfer;
            state.reserve -= transfer;
            return WeaponEvent::reload_finished;
        }
    }

    if (input.reload_pressed && state.loaded < config.capacity && state.reserve > 0) {
        state.phase = WeaponPhase::reloading;
        state.ticks_remaining = config.reload_ticks;
        return WeaponEvent::reload_started;
    }
    if (!input.trigger || (!trigger_pressed && config.mode == WeaponTriggerMode::single)) {
        return WeaponEvent::none;
    }
    if (state.loaded == 0) return trigger_pressed ? WeaponEvent::empty : WeaponEvent::none;

    --state.loaded;
    state.phase = WeaponPhase::recovery;
    state.ticks_remaining = config.recovery_ticks;
    return WeaponEvent::fired;
}

} // namespace vice::runtime
