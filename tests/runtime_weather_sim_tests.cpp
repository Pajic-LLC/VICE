#include <vice/runtime/astronomy.hpp>
#include <vice/runtime/environment_debug.hpp>
#include <vice/runtime/weather.hpp>
#include <vice/runtime/weather_sim.hpp>
#include <vice/world/clock.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstdint>
#include <iostream>
#include <string>

#define CHECK(c) do { if (!(c)) { std::cerr << "weather_sim_tests failed line " << __LINE__ << ": " #c << '\n'; return __LINE__; } } while (false)

namespace {

float max_layer_coverage(const vice::runtime::RuntimeWeatherState& state) noexcept {
    float best = 0.0F;
    for (const auto& layer : state.layers) {
        best = std::max(best, layer.coverage);
    }
    return best;
}

} // namespace

int main() {
    using namespace vice::runtime;

    // 1. Settings validation
    {
        RuntimeWeatherSimSettings s{};
        CHECK(runtime_weather_sim_settings_valid(s));
        s.coastal_factor = 0.0F;
        CHECK(runtime_weather_sim_settings_valid(s));
        s.coastal_factor = 1.0F;
        CHECK(runtime_weather_sim_settings_valid(s));
        s.coastal_factor = 1.2F;
        CHECK(!runtime_weather_sim_settings_valid(s));
        s.coastal_factor = std::numeric_limits<float>::quiet_NaN();
        CHECK(!runtime_weather_sim_settings_valid(s));
    }

    // 2. Determinism and seed sensitivity
    {
        const RuntimeAstronomySettings miami{
            .epoch_unix_seconds = 1'752'588'000.0, // 2025-07-15T14:00:00Z
            .observer_latitude_degrees = 25.77,
            .observer_longitude_degrees = -80.19,
        };
        const RuntimeWeatherSimSettings s1{.seed = 42U, .coastal_factor = 0.85F, .enabled = true};
        const RuntimeWeatherSimSettings s2{.seed = 999999U, .coastal_factor = 0.85F, .enabled = true};

        const auto a = evaluate_runtime_weather_sim(0U, miami, s1);
        const auto b = evaluate_runtime_weather_sim(0U, miami, s1);
        CHECK(runtime_weather_state_valid(a.weather));
        CHECK(a.temperature_c == b.temperature_c);
        CHECK(a.pressure_hpa == b.pressure_hpa);
        CHECK(a.relative_humidity == b.relative_humidity);
        CHECK(a.weather.precipitation_mm_h == b.weather.precipitation_mm_h);
        CHECK(a.weather.turbidity == b.weather.turbidity);
        CHECK(a.surface_wetness == b.surface_wetness);

        // Different seeds diverge over synoptic timescales
        bool diverged = false;
        for (int day = 0; day < 10; ++day) {
            const double t = miami.epoch_unix_seconds + static_cast<double>(day) * 86'400.0;
            const auto x = evaluate_runtime_weather_sim_at_unix_seconds(t, miami, s1);
            const auto y = evaluate_runtime_weather_sim_at_unix_seconds(t, miami, s2);
            if (std::abs(x.pressure_hpa - y.pressure_hpa) > 2.0F) {
                diverged = true;
                break;
            }
        }
        CHECK(diverged);

        // WorldClock transition helper produces valid smoothstep transition
        const auto tr = make_runtime_weather_sim_transition(
            0U, 300U * vice::world::world_ticks_per_second, miami, s1
        );
        CHECK(tr.enabled);
        CHECK(runtime_weather_state_valid(tr.from));
        CHECK(runtime_weather_state_valid(tr.to));
    }

    // 3. Continuity across time scrubbing (including year boundary Dec 31 -> Jan 1 and midnight)
    {
        const RuntimeAstronomySettings astro{
            .epoch_unix_seconds = 1'767'225'000.0, // 2025-12-31T23:50:00Z
            .observer_latitude_degrees = 40.71,
            .observer_longitude_degrees = -74.01,
        };
        const RuntimeWeatherSimSettings sim{.seed = 12345U, .coastal_factor = 0.7F, .enabled = true};
        const auto start_state = evaluate_runtime_weather_sim_at_unix_seconds(astro.epoch_unix_seconds, astro, sim);

        RuntimeWeatherSimState prev = start_state;
        // Scrub forward 72 hours in 5-minute steps
        for (int step = 1; step <= 72 * 12; ++step) {
            const double t = astro.epoch_unix_seconds + static_cast<double>(step) * 300.0;
            const auto cur = evaluate_runtime_weather_sim_at_unix_seconds(t, astro, sim);
            CHECK(runtime_weather_state_valid(cur.weather));
            CHECK(std::isfinite(cur.temperature_c) && cur.temperature_c >= -60.0F && cur.temperature_c <= 55.0F);
            CHECK(std::isfinite(cur.relative_humidity) && cur.relative_humidity >= 0.0F && cur.relative_humidity <= 1.0F);
            CHECK(std::isfinite(cur.pressure_hpa) && cur.pressure_hpa >= 950.0F && cur.pressure_hpa <= 1050.0F);
            CHECK(std::isfinite(cur.visibility_m) && cur.visibility_m >= 100.0F && cur.visibility_m <= 50'000.0F);
            CHECK(std::isfinite(cur.surface_wetness) && cur.surface_wetness >= 0.0F && cur.surface_wetness <= 1.0F);

            // Bounded 5-minute deltas prove C2 continuity (no midnight or year-boundary jump)
            CHECK(std::abs(cur.temperature_c - prev.temperature_c) < 1.0F);
            CHECK(std::abs(cur.pressure_hpa - prev.pressure_hpa) < 1.0F);
            CHECK(std::abs(cur.weather.turbidity - prev.weather.turbidity) < 0.15F);
            CHECK(std::abs(cur.surface_wetness - prev.surface_wetness) < 0.25F);
            prev = cur;
        }

        // Scrubbing back to t0 returns exact same state
        const auto back = evaluate_runtime_weather_sim_at_unix_seconds(astro.epoch_unix_seconds, astro, sim);
        CHECK(back.temperature_c == start_state.temperature_c);
        CHECK(back.pressure_hpa == start_state.pressure_hpa);
        CHECK(back.weather.turbidity == start_state.weather.turbidity);
    }

    // 4. Climate plausibility: Tropics vs Polar
    {
        const double jan_noon = 1'736'942'400.0; // 2025-01-15T12:00:00Z
        const RuntimeAstronomySettings equator{.epoch_unix_seconds = jan_noon, .observer_latitude_degrees = 0.0, .observer_longitude_degrees = 0.0};
        const RuntimeAstronomySettings arctic{.epoch_unix_seconds = jan_noon, .observer_latitude_degrees = 75.0, .observer_longitude_degrees = 0.0};
        const RuntimeWeatherSimSettings sim{.seed = 777U, .coastal_factor = 0.5F, .enabled = true};

        double eq_temp_sum = 0.0;
        double ar_temp_sum = 0.0;
        double eq_rh_sum = 0.0;
        double ar_cb_max = 0.0;
        for (int d = 0; d < 14; ++d) {
            const double t = jan_noon + static_cast<double>(d) * 86'400.0;
            const auto eq = evaluate_runtime_weather_sim_at_unix_seconds(t, equator, sim);
            const auto ar = evaluate_runtime_weather_sim_at_unix_seconds(t, arctic, sim);
            eq_temp_sum += eq.temperature_c;
            ar_temp_sum += ar.temperature_c;
            eq_rh_sum += eq.relative_humidity;
            ar_cb_max = std::max(ar_cb_max, static_cast<double>(ar.weather.layers[3].coverage));
        }
        CHECK(eq_temp_sum / 14.0 > 22.0);
        CHECK(ar_temp_sum / 14.0 < -10.0);
        CHECK(eq_rh_sum / 14.0 > 0.65);
        CHECK(ar_cb_max < 0.05); // no tropical cumulonimbus in Arctic winter
    }

    // 5. Climate plausibility: Summer vs Winter (both hemispheres)
    {
        const double jan15 = 1'736'942'400.0; // 2025-01-15T12:00:00Z
        const double jul15 = 1'752'580'800.0; // 2025-07-15T12:00:00Z
        const RuntimeWeatherSimSettings sim{.seed = 101U, .coastal_factor = 0.3F, .enabled = true};

        const RuntimeAstronomySettings nh{.observer_latitude_degrees = 45.0, .observer_longitude_degrees = 0.0};
        const auto nh_jan = evaluate_runtime_weather_sim_at_unix_seconds(jan15, nh, sim);
        const auto nh_jul = evaluate_runtime_weather_sim_at_unix_seconds(jul15, nh, sim);
        CHECK(nh_jul.temperature_c > nh_jan.temperature_c + 12.0F);

        const RuntimeAstronomySettings sh{.observer_latitude_degrees = -35.0, .observer_longitude_degrees = 150.0};
        const auto sh_jan = evaluate_runtime_weather_sim_at_unix_seconds(jan15, sh, sim);
        const auto sh_jul = evaluate_runtime_weather_sim_at_unix_seconds(jul15, sh, sim);
        CHECK(sh_jan.temperature_c > sh_jul.temperature_c + 8.0F);
    }

    // 6. Diurnal cycle: Miami summer afternoon convection & humid dawn fog
    {
        const RuntimeAstronomySettings miami{
            .observer_latitude_degrees = 25.77,
            .observer_longitude_degrees = -80.19,
        };
        const RuntimeWeatherSimSettings sim{.seed = 2026U, .coastal_factor = 0.85F, .enabled = true};
        // Average over 14 July days at 09:00 local (~14:20 UTC) vs 15:30 local (~20:50 UTC) vs 05:45 local (~11:05 UTC)
        const double jul1_00z = 1'751'328'000.0; // 2025-07-01T00:00:00Z
        double morning_conv = 0.0;
        double afternoon_conv = 0.0;
        double afternoon_cb = 0.0;
        double dawn_fog = 0.0;
        double midday_fog = 0.0;
        for (int d = 0; d < 14; ++d) {
            const double base = jul1_00z + static_cast<double>(d) * 86'400.0;
            const auto dawn = evaluate_runtime_weather_sim_at_unix_seconds(base + 11.1 * 3600.0, miami, sim);
            const auto morn = evaluate_runtime_weather_sim_at_unix_seconds(base + 14.3 * 3600.0, miami, sim);
            const auto aft = evaluate_runtime_weather_sim_at_unix_seconds(base + 20.8 * 3600.0, miami, sim);
            dawn_fog += dawn.fog_density;
            midday_fog += morn.fog_density;
            morning_conv += morn.convective_instability;
            afternoon_conv += aft.convective_instability;
            afternoon_cb += aft.weather.layers[3].coverage;
        }
        CHECK(afternoon_conv > morning_conv + 0.15 * 14.0);
        CHECK(afternoon_cb / 14.0 > 0.25);
        CHECK(dawn_fog > midday_fog);
    }

    // 7. Synoptic pressure swings and natural weather diversity over 30 days
    {
        const RuntimeAstronomySettings midlat{
            .epoch_unix_seconds = 1'743'465'600.0, // 2025-04-01T00:00:00Z
            .observer_latitude_degrees = 48.0,
            .observer_longitude_degrees = 10.0,
        };
        const RuntimeWeatherSimSettings sim{.seed = 314159U, .coastal_factor = 0.6F, .enabled = true};
        float min_p = 2000.0F;
        float max_p = 0.0F;
        bool saw_clear_or_fair = false;
        bool saw_rain_or_storm = false;
        for (int h = 0; h < 30 * 24; h += 3) {
            const double t = midlat.epoch_unix_seconds + static_cast<double>(h) * 3600.0;
            const auto s = evaluate_runtime_weather_sim_at_unix_seconds(t, midlat, sim);
            min_p = std::min(min_p, s.pressure_hpa);
            max_p = std::max(max_p, s.pressure_hpa);
            if (s.regime == RuntimeWeatherRegime::clear || s.regime == RuntimeWeatherRegime::fair) {
                saw_clear_or_fair = true;
            }
            if (s.weather.precipitation_mm_h >= 2.0F) {
                saw_rain_or_storm = true;
            }
        }
        CHECK(max_p - min_p > 18.0F);
        CHECK(saw_clear_or_fair);
        CHECK(saw_rain_or_storm);
    }

    // 8. Default epoch has active clouds (preserves default volumetric cloud behavior)
    {
        const auto def = evaluate_runtime_weather_sim(0U, RuntimeAstronomySettings{}, RuntimeWeatherSimSettings{});
        CHECK(runtime_weather_state_valid(def.weather));
        CHECK(max_layer_coverage(def.weather) > 0.15F);
    }

    // 9. Override precedence and debug controller integration:
    //    debug override > runtime API > .venv environment > simulation
    {
        const RuntimeAstronomySettings miami{
            .epoch_unix_seconds = 1'752'588'000.0,
            .observer_latitude_degrees = 25.77,
            .observer_longitude_degrees = -80.19,
        };
        const auto clear = runtime_weather_preset(RuntimeWeatherPreset::clear);
        const auto doomsday = runtime_weather_preset(RuntimeWeatherPreset::doomsday);
        RuntimeEnvironmentDebugController ctrl{miami};

        // Simulation drives weather when fallback_source == simulation
        const auto sim_eval = ctrl.evaluate(
            miami, 0U, clear, 0.0F, RuntimeWeatherSimSettings{}, RuntimeWeatherSource::simulation, true
        );
        CHECK(sim_eval.snapshot.weather_source == RuntimeWeatherSource::simulation);
        CHECK(!sim_eval.weather_overridden);
        CHECK(std::abs(sim_eval.weather.turbidity - sim_eval.weather_sim.weather.turbidity) < 1e-6F);

        // .venv environment preset overrides simulation
        const auto env_eval = ctrl.evaluate(
            miami, 0U, clear, 0.0F, RuntimeWeatherSimSettings{}, RuntimeWeatherSource::environment, false
        );
        CHECK(env_eval.snapshot.weather_source == RuntimeWeatherSource::environment);
        CHECK(std::abs(env_eval.weather.turbidity - clear.turbidity) < 1e-6F);

        // Runtime API overrides .venv and simulation
        const auto rt_eval = ctrl.evaluate(
            miami, 0U, doomsday, 0.0F, RuntimeWeatherSimSettings{}, RuntimeWeatherSource::runtime_api, false
        );
        CHECK(rt_eval.snapshot.weather_source == RuntimeWeatherSource::runtime_api);
        CHECK(std::abs(rt_eval.weather.precipitation_mm_h - doomsday.precipitation_mm_h) < 1e-4F);

        // Debug preset overrides everything
        CHECK(ctrl.set_weather_preset(RuntimeWeatherPreset::storm, 0.0));
        const auto dbg_eval = ctrl.evaluate(
            miami, 0U, clear, 0.0F, RuntimeWeatherSimSettings{}, RuntimeWeatherSource::runtime_api, false
        );
        CHECK(dbg_eval.weather_overridden);
        CHECK(dbg_eval.snapshot.weather_source == RuntimeWeatherSource::debug_override);
        CHECK(std::abs(dbg_eval.weather.precipitation_mm_h - runtime_weather_preset(RuntimeWeatherPreset::storm).precipitation_mm_h) < 1e-4F);

        // Clearing debug weather override returns to simulation
        ctrl.clear_weather_override();
        const auto back_to_sim = ctrl.evaluate(
            miami, 0U, clear, 0.0F, RuntimeWeatherSimSettings{}, RuntimeWeatherSource::simulation, true
        );
        CHECK(!back_to_sim.weather_overridden);
        CHECK(back_to_sim.snapshot.weather_source == RuntimeWeatherSource::simulation);

        // JSON command for weather_sim seed & coastal + snapshot serialization
        std::string diag;
        CHECK(ctrl.apply_command_json("{\"action\":\"weather_sim\",\"seed\":\"123456789\",\"coastal\":0.9}", miami, &diag));
        const auto seeded = ctrl.evaluate(
            miami, 0U, clear, 0.0F, RuntimeWeatherSimSettings{}, RuntimeWeatherSource::simulation, true
        );
        CHECK(seeded.snapshot.weather_sim_seed == 123456789ULL);
        CHECK(std::abs(seeded.snapshot.weather_sim_coastal_factor - 0.9F) < 1e-4F);
        const std::string json = serialize_environment_debug_snapshot_json(seeded.snapshot);
        CHECK(json.find("\"source\":\"sim\"") != std::string::npos);
        CHECK(json.find("\"seed\":\"123456789\"") != std::string::npos);
        CHECK(json.find("\"regime\":\"") != std::string::npos);
        CHECK(json.find("\"pressure_hpa\":") != std::string::npos);
    }

    std::cout << "Runtime weather simulation tests PASS\n";
    return 0;
}
