#include <vice/runtime/reality_matrix.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>

#define CHECK(c) do { if (!(c)) { std::cerr << "storm_lifecycle_tests failed line " << __LINE__ << ": " #c << '\n'; return __LINE__; } } while (false)

int main() {
    using namespace vice::runtime;

    RuntimeWeatherSimState clear{};
    clear.weather = runtime_weather_preset(RuntimeWeatherPreset::clear);
    const auto calm = evaluate_runtime_storm_frame(
        1'752'588'000.0, 25.77, -80.19, clear, 1234U
    );
    CHECK(calm.valid);
    CHECK(calm.stage == RuntimeStormLifecycleStage::inactive);
    CHECK(calm.lightning_rate_per_minute == 0.0F);
    CHECK(calm.lightning_event_id == 0U);

    RuntimeWeatherSimState storm{};
    storm.weather = runtime_weather_preset(RuntimeWeatherPreset::storm);
    storm.weather.layers[3].type = RuntimeCloudType::cumulonimbus;
    storm.weather.layers[3].coverage = 0.92F;
    storm.weather.layers[3].density = 0.95F;
    storm.weather.precipitation_mm_h = 32.0F;
    storm.convective_instability = 0.94F;

    constexpr double epoch = 1'752'588'000.0;
    constexpr double latitude = 25.77;
    constexpr double longitude = -80.19;
    constexpr std::uint64_t seed = 0x57A11CEULL;
    const auto mature = evaluate_runtime_storm_frame(
        epoch, latitude, longitude, storm, seed
    );
    CHECK(mature.valid);
    CHECK(mature.stage == RuntimeStormLifecycleStage::mature);
    CHECK(mature.convective_intensity > 0.7F);
    CHECK(mature.updraft_speed_m_s > 10.0F);
    CHECK(mature.downdraft_speed_m_s > 5.0F);
    CHECK(mature.outflow_speed_m_s > 0.0F);
    CHECK(mature.lightning_rate_per_minute > 1.0F);

    // A deterministic event must be reproducible at the exact same tick.
    const auto repeat = evaluate_runtime_storm_frame(
        epoch, latitude, longitude, storm, seed
    );
    CHECK(repeat.lightning_event_id == mature.lightning_event_id);
    CHECK(repeat.strike_latitude_degrees == mature.strike_latitude_degrees);
    CHECK(repeat.strike_longitude_degrees == mature.strike_longitude_degrees);

    // Find the seeded strike within three deterministic five-minute buckets.
    double strike_sample_time = epoch;
    RuntimeStormFrame strike{};
    for (int sample = 0; sample < 18'000; ++sample) {
        const double time = epoch + static_cast<double>(sample) * 0.05;
        const auto candidate = evaluate_runtime_storm_frame(
            time, latitude, longitude, storm, seed
        );
        const double bucket_phase = std::fmod(time, 300.0);
        if (candidate.lightning_event_id != 0U && candidate.flash_active &&
            bucket_phase + candidate.thunder_delay_seconds + 1.0 < 300.0) {
            strike_sample_time = time;
            strike = candidate;
            break;
        }
    }
    CHECK(strike.lightning_event_id != 0U);
    CHECK(strike.flash_active);
    CHECK(strike.event_age_seconds >= 0.0F && strike.event_age_seconds <= 0.22F);
    CHECK(strike.flash_intensity > 0.0F);
    CHECK(strike.strike_distance_m >= 0.0F);
    CHECK(std::isfinite(strike.strike_bearing_radians));
    CHECK(strike.strike_bearing_radians >= -3.141593F &&
        strike.strike_bearing_radians <= 3.141593F);
    CHECK(strike.thunder_delay_seconds >= 0.0F);
    CHECK(std::abs(strike.thunder_delay_seconds -
        strike.strike_distance_m / 343.0F) < 0.01F);

    // Thunder arrives after propagation delay and decays with distance/time.
    const auto thunder = evaluate_runtime_storm_frame(
        strike_sample_time + strike.thunder_delay_seconds + 1.0,
        latitude, longitude, storm, seed
    );
    CHECK(thunder.lightning_event_id == strike.lightning_event_id);
    CHECK(thunder.thunder_age_seconds >= 0.0F);
    CHECK(thunder.thunder_intensity > 0.0F);

    // Invalid coordinates/time never produce an event or non-finite output.
    const auto invalid = evaluate_runtime_storm_frame(
        std::numeric_limits<double>::infinity(), latitude, longitude, storm, seed
    );
    CHECK(!invalid.valid);
    CHECK(invalid.lightning_event_id == 0U);
    CHECK(std::isfinite(invalid.lightning_rate_per_minute));

    return 0;
}
