#pragma once

#include <vice/runtime/astronomy.hpp>
#include <vice/runtime/weather.hpp>

#include <cstdint>
#include <string_view>

namespace vice::runtime {

inline constexpr std::uint64_t default_runtime_weather_sim_seed = 0x5649434557580001ULL;

enum class RuntimeWeatherRegime : std::uint8_t {
    clear = 0,
    fair = 1,
    partly_cloudy = 2,
    morning_fog = 3,
    overcast = 4,
    rain = 5,
    thunderstorm = 6,
    severe_storm = 7,
};

enum class RuntimeWeatherSource : std::uint8_t {
    simulation = 0,
    environment = 1,
    runtime_api = 2,
    debug_override = 3,
};

// Deterministic weather simulation parameters.
// coastal_factor in [0, 1] sets continental (0) vs maritime/coastal (1).
// Any negative finite value (default -1.0F) auto-infers a smooth maritime
// factor from observer latitude and longitude.
struct RuntimeWeatherSimSettings {
    std::uint64_t seed = default_runtime_weather_sim_seed;
    float coastal_factor = -1.0F;
    bool enabled = true;
};

// Full meteorological snapshot emitted by the deterministic weather driver,
// paired with the ready-to-render five-layer RuntimeWeatherState.
struct RuntimeWeatherSimState {
    RuntimeWeatherState weather{};
    RuntimeWeatherRegime regime = RuntimeWeatherRegime::fair;
    float temperature_c = 20.0F;
    float relative_humidity = 0.5F;
    float pressure_hpa = 1013.25F;
    float wind_speed_m_s = 5.0F;
    float wind_direction_deg = 90.0F;
    float visibility_m = 20'000.0F;
    float fog_density = 0.0F;
    float surface_wetness = 0.0F;
    float convective_instability = 0.0F;
    float frontal_index = 0.0F;
    float effective_coastal_factor = 0.55F;
};

[[nodiscard]] bool runtime_weather_sim_settings_valid(
    const RuntimeWeatherSimSettings& settings
) noexcept;

[[nodiscard]] std::string_view weather_regime_name(RuntimeWeatherRegime regime) noexcept;
[[nodiscard]] std::string_view weather_source_name(RuntimeWeatherSource source) noexcept;

[[nodiscard]] float runtime_weather_sim_effective_coastal_factor(
    const RuntimeWeatherSimSettings& settings,
    double latitude_degrees,
    double longitude_degrees
) noexcept;

// Pure deterministic evaluation at an absolute UTC Unix timestamp (seconds).
// Continuous and reversible under arbitrary time scrubbing.
[[nodiscard]] RuntimeWeatherSimState evaluate_runtime_weather_sim_at_unix_seconds(
    double unix_seconds,
    const RuntimeAstronomySettings& astronomy = {},
    const RuntimeWeatherSimSettings& settings = {}
) noexcept;

// Deterministic evaluation from WorldClock ticks and RuntimeAstronomySettings.
[[nodiscard]] RuntimeWeatherSimState evaluate_runtime_weather_sim(
    std::uint64_t world_ticks,
    const RuntimeAstronomySettings& astronomy = {},
    const RuntimeWeatherSimSettings& settings = {}
) noexcept;

// Builds a smoothstep RuntimeWeatherTransition over WorldClock ticks from
// start_ticks to start_ticks + duration_ticks.
[[nodiscard]] RuntimeWeatherTransition make_runtime_weather_sim_transition(
    std::uint64_t start_ticks,
    std::uint64_t duration_ticks,
    const RuntimeAstronomySettings& astronomy = {},
    const RuntimeWeatherSimSettings& settings = {}
) noexcept;

} // namespace vice::runtime
