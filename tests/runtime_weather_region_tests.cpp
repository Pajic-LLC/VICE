#include <vice/runtime/weather_sim.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>

#define CHECK(c) do { if (!(c)) { std::cerr << "weather_region_tests failed line " << __LINE__ << ": " #c << '\n'; return __LINE__; } } while (false)

int main() {
    using namespace vice::runtime;

    constexpr double epoch = 1'752'588'000.0;
    const RuntimeWeatherSimSettings settings{
        .seed = 0x5245414C495459ULL,
        .coastal_factor = 0.82F,
        .enabled = true
    };
    const RuntimeAstronomySettings centre{
        .epoch_unix_seconds = epoch,
        .observer_latitude_degrees = 25.77,
        .observer_longitude_degrees = -80.19
    };

    const auto a = evaluate_runtime_weather_sim_at_unix_seconds(epoch, centre, settings);
    const auto repeat = evaluate_runtime_weather_sim_at_unix_seconds(epoch, centre, settings);
    CHECK(a.pressure_hpa == repeat.pressure_hpa);
    CHECK(a.temperature_c == repeat.temperature_c);
    CHECK(a.wind_speed_m_s == repeat.wind_speed_m_s);
    CHECK(a.weather.turbidity == repeat.weather.turbidity);

    // Nearby observers sample the same advected regional pressure/front field;
    // changes are smooth rather than independent per-location weather rolls.
    RuntimeAstronomySettings nearby = centre;
    nearby.observer_latitude_degrees += 0.05;
    nearby.observer_longitude_degrees += 0.05;
    const auto b = evaluate_runtime_weather_sim_at_unix_seconds(epoch, nearby, settings);
    CHECK(std::abs(a.pressure_hpa - b.pressure_hpa) < 2.0F);
    CHECK(std::abs(a.temperature_c - b.temperature_c) < 2.5F);
    CHECK(std::abs(a.wind_speed_m_s - b.wind_speed_m_s) < 5.0F);
    CHECK(std::abs(a.weather.turbidity - b.weather.turbidity) < 0.15F);

    // A regional grid must contain meaningful pressure variation: this guards
    // against accidentally reverting to one globally uniform weather sample.
    float minimum_pressure = 1'100.0F;
    float maximum_pressure = 800.0F;
    for (int y = -4; y <= 4; ++y) {
        for (int x = -4; x <= 4; ++x) {
            RuntimeAstronomySettings sample = centre;
            sample.observer_latitude_degrees += static_cast<double>(y) * 2.0;
            sample.observer_longitude_degrees += static_cast<double>(x) * 2.0;
            const auto state = evaluate_runtime_weather_sim_at_unix_seconds(
                epoch, sample, settings
            );
            minimum_pressure = std::min(minimum_pressure, state.pressure_hpa);
            maximum_pressure = std::max(maximum_pressure, state.pressure_hpa);
        }
    }
    CHECK(maximum_pressure - minimum_pressure > 0.5F);

    // Advected fields remain temporally smooth and reversible under scrubbing.
    const auto later = evaluate_runtime_weather_sim_at_unix_seconds(
        epoch + 300.0, centre, settings
    );
    CHECK(std::abs(later.pressure_hpa - a.pressure_hpa) < 1.5F);
    CHECK(std::abs(later.temperature_c - a.temperature_c) < 1.0F);
    CHECK(std::abs(later.weather.turbidity - a.weather.turbidity) < 0.15F);
    const auto back = evaluate_runtime_weather_sim_at_unix_seconds(epoch, centre, settings);
    CHECK(back.pressure_hpa == a.pressure_hpa);
    CHECK(back.temperature_c == a.temperature_c);

    return 0;
}
