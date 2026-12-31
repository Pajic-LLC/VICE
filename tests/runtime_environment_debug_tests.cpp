#include <vice/runtime/astronomy.hpp>
#include <vice/runtime/developer_hud.hpp>
#include <vice/runtime/environment_debug.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/world/clock.hpp>

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

#define CHECK(c) do { if (!(c)) { std::cerr << "Failed line " << __LINE__ << ": " #c << '\n'; return __LINE__; } } while (false)

int main() {
    using namespace vice;
    using namespace vice::runtime;

    // 1. Civil UTC calendar round-trip (including leap year 2024-02-29)
    {
        const auto parsed = parse_iso8601_utc("2024-02-29T23:30:15Z");
        CHECK(parsed.has_value());
        const auto formatted = format_iso8601_utc(*parsed);
        CHECK(formatted == "2024-02-29T23:30:15Z");
        const auto dt = unix_seconds_to_utc(*parsed);
        CHECK(dt.year == 2024 && dt.month == 2U && dt.day == 29U && dt.hour == 23U && dt.minute == 30U);
        CHECK(!parse_iso8601_utc("2025-02-29T12:00:00Z").has_value());
    }

    // 2. Time control: pause, scale, step forward/backward, set date/time, 24h cycle, determinism
    {
        const RuntimeAstronomySettings miami{
            .epoch_unix_seconds = 1'782'000'000.0, // 2026-06-21 00:00:00Z
            .observer_latitude_degrees = 25.7617,
            .observer_longitude_degrees = -80.1918,
        };
        const auto base_weather = runtime_weather_preset(RuntimeWeatherPreset::partly_cloudy);
        RuntimeEnvironmentDebugController ctrl{miami};
        CHECK(!ctrl.active());

        const auto t0 = parse_iso8601_utc("2026-06-21T06:00:00Z");
        CHECK(t0.has_value());
        CHECK(ctrl.set_unix_seconds(*t0));
        CHECK(ctrl.active());

        // Pause prevents advance
        ctrl.set_paused(true);
        ctrl.advance(10.0);
        auto eval = ctrl.evaluate(miami, 0U, base_weather);
        CHECK(std::abs(eval.snapshot.unix_seconds - *t0) < 1e-6);

        // Resume with 600x multiplier: 10s wall = 6000s simulated
        ctrl.set_paused(false);
        CHECK(ctrl.set_time_scale(600.0));
        ctrl.advance(10.0);
        eval = ctrl.evaluate(miami, 0U, base_weather);
        CHECK(std::abs(eval.snapshot.unix_seconds - (*t0 + 6000.0)) < 1e-6);

        // Step forward and backward
        CHECK(ctrl.step_seconds(3600.0));
        CHECK(ctrl.step_seconds(-1800.0));
        eval = ctrl.evaluate(miami, 0U, base_weather);
        CHECK(std::abs(eval.snapshot.unix_seconds - (*t0 + 7800.0)) < 1e-6);

        // Auto-cycle 24h in 60 seconds: 15s wall = 6h = 21600s simulated
        CHECK(ctrl.set_unix_seconds(*t0));
        CHECK(ctrl.set_cycle_24h_period_seconds(60.0));
        ctrl.advance(15.0);
        eval = ctrl.evaluate(miami, 0U, base_weather);
        CHECK(std::abs(eval.snapshot.unix_seconds - (*t0 + 21600.0)) < 1e-4);

        // Exact determinism across two identical controllers
        RuntimeEnvironmentDebugController ctrl2{miami};
        CHECK(ctrl2.set_unix_seconds(*t0));
        CHECK(ctrl2.set_cycle_24h_period_seconds(60.0));
        ctrl2.advance(15.0);
        const auto eval2 = ctrl2.evaluate(miami, 0U, base_weather);
        CHECK(std::abs(eval.celestial.sun_direction.x - eval2.celestial.sun_direction.x) < 1e-7F);
        CHECK(std::abs(eval.celestial.sun_direction.y - eval2.celestial.sun_direction.y) < 1e-7F);
        CHECK(std::abs(eval.celestial.moon_direction.y - eval2.celestial.moon_direction.y) < 1e-7F);
    }

    // 3. Sun override + Moon phase/position + physically plausible moonlight
    {
        const RuntimeAstronomySettings astro{};
        const auto clear = runtime_weather_preset(RuntimeWeatherPreset::clear);
        const auto doomsday = runtime_weather_preset(RuntimeWeatherPreset::doomsday);
        RuntimeEnvironmentDebugController ctrl{astro};

        // Deep night: sun below horizon (-30 deg), full moon overhead (+60 deg)
        CHECK(ctrl.set_sun_override(-30.0F, 0.0F));
        CHECK(ctrl.set_moon_phase_override(0.5F)); // full moon
        CHECK(ctrl.set_moon_direction_override(60.0F, 180.0F));
        const auto full_clear = ctrl.evaluate(astro, 0U, clear);
        CHECK(full_clear.celestial.sun_direction.y < -0.45F);
        CHECK(full_clear.celestial.moon_direction.y > 0.85F);
        CHECK(std::abs(full_clear.celestial.moon_illumination - 1.0F) < 1e-4F);
        CHECK(full_clear.moonlight.active);
        CHECK(full_clear.moonlight.direct_intensity > 0.015F && full_clear.moonlight.direct_intensity < 0.035F);
        CHECK(full_clear.moonlight.ambient_intensity > 0.005F);

        // Quarter moon is dimmer than full moon
        CHECK(ctrl.set_moon_phase_override(0.25F));
        const auto quarter_clear = ctrl.evaluate(astro, 0U, clear);
        CHECK(quarter_clear.moonlight.active);
        CHECK(quarter_clear.moonlight.direct_intensity < full_clear.moonlight.direct_intensity * 0.5F);

        // New moon has zero direct moonlight
        CHECK(ctrl.set_moon_phase_override(0.0F));
        const auto new_clear = ctrl.evaluate(astro, 0U, clear);
        CHECK(!new_clear.moonlight.active);
        CHECK(new_clear.moonlight.direct_intensity == 0.0F);

        // Moon below horizon has zero direct moonlight even at full phase
        CHECK(ctrl.set_moon_phase_override(0.5F));
        CHECK(ctrl.set_moon_direction_override(-20.0F, 180.0F));
        const auto below_horizon = ctrl.evaluate(astro, 0U, clear);
        CHECK(!below_horizon.moonlight.active);

        // Doomsday overcast attenuates direct moonlight vs clear sky
        CHECK(ctrl.set_moon_direction_override(60.0F, 180.0F));
        CHECK(ctrl.set_weather_preset(RuntimeWeatherPreset::doomsday));
        const auto full_doomsday = ctrl.evaluate(astro, 0U, doomsday);
        CHECK(full_doomsday.moonlight.direct_intensity < full_clear.moonlight.direct_intensity);
    }

    // 4. Weather presets, direct parameter patch, smooth blending, and weather cycling
    {
        const RuntimeAstronomySettings astro{};
        const auto fallback = runtime_weather_preset(RuntimeWeatherPreset::clear);
        RuntimeEnvironmentDebugController ctrl{astro};

        CHECK(ctrl.set_weather_preset(RuntimeWeatherPreset::clear));
        CHECK(ctrl.set_weather_preset(RuntimeWeatherPreset::doomsday, 10.0));
        ctrl.advance(5.0);
        const auto mid_blend = ctrl.evaluate(astro, 0U, fallback);
        const auto clear_state = runtime_weather_preset(RuntimeWeatherPreset::clear);
        const auto doom_state = runtime_weather_preset(RuntimeWeatherPreset::doomsday);
        CHECK(mid_blend.weather.turbidity > clear_state.turbidity);
        CHECK(mid_blend.weather.turbidity < doom_state.turbidity);

        // Direct parameter override
        CHECK(ctrl.apply_weather_parameters(RuntimeWeatherParameterPatch{
            .coverage = 0.75F,
            .density = 0.5F,
            .precipitation_mm_h = 18.0F,
            .turbidity = 0.65F,
            .wind_x_m_s = 12.0F,
            .wind_z_m_s = -4.0F,
        }));
        const auto patched = ctrl.evaluate(astro, 0U, fallback);
        CHECK(std::abs(patched.weather.precipitation_mm_h - 18.0F) < 1e-4F);
        CHECK(std::abs(patched.weather.turbidity - 0.65F) < 1e-4F);

        // Continuous weather cycle
        CHECK(ctrl.set_weather_cycle(true, 100.0));
        const auto c0 = ctrl.evaluate(astro, 0U, fallback);
        ctrl.advance(60.0);
        const auto c60 = ctrl.evaluate(astro, 0U, fallback);
        CHECK(std::abs(c60.weather.turbidity - c0.weather.turbidity) > 0.1F);
    }

    // 5. JSON command round-trip & snapshot serialization
    {
        const RuntimeAstronomySettings astro{};
        const auto fallback = runtime_weather_preset(RuntimeWeatherPreset::partly_cloudy);
        RuntimeEnvironmentDebugController ctrl{astro};
        std::string diag;
        CHECK(ctrl.apply_command_json("{\"action\":\"set_time\",\"utc\":\"2026-12-31T03:00:00Z\"}", astro, &diag));
        CHECK(ctrl.apply_command_json("{\"action\":\"moon\",\"phase\":0.5,\"elevation\":45,\"azimuth\":180}", astro, &diag));
        CHECK(ctrl.apply_command_json("{\"action\":\"weather\",\"preset\":\"storm\"}", astro, &diag));
        const auto eval = ctrl.evaluate(astro, 0U, fallback);
        const std::string json = serialize_environment_debug_snapshot_json(eval.snapshot);
        CHECK(json.find("\"utc\":\"2026-12-31T03:00:00Z\"") != std::string::npos);
        CHECK(json.find("\"preset\":\"storm\"") != std::string::npos);
        CHECK(json.find("\"phase_override\":true") != std::string::npos);
    }

    // 6. Developer HUD hotkeys (F10 menu gate + F1..F6/Shift+M/Shift+R env hotkeys, no gameplay key theft)
    {
        DeveloperHudState hud{true};
        const platform::WindowId win = 1U;
        const auto make_key = [&](platform::Key k, bool pressed, platform::ModifierMask mods = 0U) {
            return platform::Event{platform::KeyEvent{
                .window = win, .key = k, .modifiers = mods, .pressed = pressed, .repeat = false
            }};
        };
        // F1 while menu is closed must NOT be consumed
        CHECK(!hud.handle(make_key(platform::Key::f1, true), win).consumed);
        (void)hud.handle(make_key(platform::Key::f1, false), win);
        // F10 opens menu
        CHECK(hud.handle(make_key(platform::Key::f10, true), win).consumed);
        (void)hud.handle(make_key(platform::Key::f10, false), win);
        CHECK(hud.menu_open());
        // F1 pauses env while menu open
        const auto f1 = hud.handle(make_key(platform::Key::f1, true), win);
        CHECK(f1.consumed && f1.env_hotkey == DeveloperEnvHotkey::toggle_pause);
        (void)hud.handle(make_key(platform::Key::f1, false), win);
        // Shift+F4 fine-steps forward
        const auto sf4 = hud.handle(
            make_key(platform::Key::f4, true, platform::modifier_mask(platform::Modifier::shift)), win
        );
        CHECK(sf4.consumed && sf4.env_hotkey == DeveloperEnvHotkey::step_forward_fine);
        const auto shift = platform::modifier_mask(platform::Modifier::shift);
        const auto moon_key = hud.handle(make_key(platform::Key::m, true, shift), win);
        CHECK(moon_key.consumed && moon_key.env_hotkey == DeveloperEnvHotkey::step_moon_phase);
        CHECK(hud.handle(make_key(platform::Key::m, false), win).consumed);
        const auto reset_key = hud.handle(make_key(platform::Key::r, true, shift), win);
        CHECK(reset_key.consumed && reset_key.env_hotkey == DeveloperEnvHotkey::reset_env);
        CHECK(hud.handle(make_key(platform::Key::r, false), win).consumed);
        for (const auto k : {platform::Key::m, platform::Key::r, platform::Key::f11, platform::Key::f12}) {
            CHECK(!hud.handle(make_key(k, true), win).consumed);
            CHECK(!hud.handle(make_key(k, false), win).consumed);
        }
        DeveloperHudState closed_hud{true};
        for (const auto k : {platform::Key::m, platform::Key::r}) {
            CHECK(!closed_hud.handle(make_key(k, true, shift), win).consumed);
            CHECK(!closed_hud.handle(make_key(k, false), win).consumed);
        }
        // Gameplay key 'W' is never consumed even when menu is open
        CHECK(!hud.handle(make_key(platform::Key::w, true), win).consumed);
    }

    std::cout << "runtime_environment_debug_tests passed\n";
    return 0;
}
