#pragma once

#include <vice/runtime/weather_sim.hpp>

#include <cstdint>

namespace vice::runtime {

enum class RuntimeStormLifecycleStage : std::uint8_t {
    inactive = 0,
    developing = 1,
    mature = 2,
    dissipating = 3,
};

// Deterministic storm and lightning output for rendering, audio and particles.
// Lightning events are keyed by seed, regional cell and WorldClock-derived
// time bucket, so replaying the same inputs reproduces position and timing.
struct RuntimeStormFrame {
    bool valid = false;
    RuntimeStormLifecycleStage stage = RuntimeStormLifecycleStage::inactive;
    float convective_intensity = 0.0F;
    float updraft_speed_m_s = 0.0F;
    float downdraft_speed_m_s = 0.0F;
    float outflow_speed_m_s = 0.0F;
    float lightning_rate_per_minute = 0.0F;

    std::uint64_t lightning_event_id = 0U;
    bool flash_active = false;
    double strike_latitude_degrees = 0.0;
    double strike_longitude_degrees = 0.0;
    float strike_distance_m = 0.0F;
    float strike_bearing_radians = 0.0F;
    float flash_intensity = 0.0F;
    float event_age_seconds = -1.0F;
    float thunder_delay_seconds = 0.0F;
    float thunder_age_seconds = -1.0F;
    float thunder_intensity = 0.0F;
};

[[nodiscard]] RuntimeStormFrame evaluate_runtime_storm_frame(
    double unix_seconds,
    double observer_latitude_degrees,
    double observer_longitude_degrees,
    const RuntimeWeatherSimState& meteorology,
    std::uint64_t seed
) noexcept;

} // namespace vice::runtime
