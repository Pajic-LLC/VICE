# ADR 0058: Deterministic Engine Weather Simulation

## Status

Accepted

## Context

ADR 0049 introduced typed five-layer weather (`RuntimeWeatherState`), deterministic `WorldClock` transitions (`RuntimeWeatherTransition`), and continuous wind integration (`RuntimeWeatherWindIntegrator`). However, the engine itself did not simulate weather: unless a game or debug tool supplied an explicit preset, the runtime fell back to a static default cloud coverage of `0.52`.

VICE treats sky, astronomy, atmosphere, and weather as one unified planetary simulation. Games should only seed the observer location and date/time via the project `astronomy <unix_time> <lat> <lon>` declaration, and believable weather ranging from crisp clear skies to morning fog, afternoon tropical thunderstorms, and synoptic storm fronts should emerge and evolve naturally on its own.

## Decision

1. **Deterministic pure-function weather simulation (`vice::runtime::evaluate_runtime_weather_sim`):**
   - Add `engine/runtime/include/vice/runtime/weather_sim.hpp` and `engine/runtime/src/weather_sim.cpp`.
   - Weather state is a pure deterministic function of `(seed, latitude, longitude, coastal_factor, sim_unix_seconds)`. No wall clock, no network I/O, and no mutable frame-history RNG are used.
   - Because evaluation is a pure C2-continuous function of simulation time, jumping forward or backward in time (time scrubbing, 24h debug loops, replay seeking) always produces the exact same state and smooth transitions.
   - `make_runtime_weather_sim_transition` emits a `RuntimeWeatherTransition` over `WorldClock` ticks for callers that drive smoothstep transitions between simulation ticks.

2. **Cheap physical climate and synoptic model:**
   - **Latitude and season baseline:** Continuous solar season angle (zero discontinuity at year boundaries) combined with smooth hemisphere weighting (`tanh(lat / 12)`) drives annual mean temperature, seasonal temperature swing, baseline relative humidity (tropical ITCZ moisture, subtropical dry belt damped by coastal factor, polar cold/dry air), and prevailing wind belts (tropical trades, mid-latitude westerlies, polar easterlies).
   - **Coastal/continental factor:** Optional explicit `coastal_factor` in `[0, 1]` (0 = deep continental, 1 = maritime/coastal). Negative values (default `-1.0`) auto-infer a smooth deterministic maritime factor from latitude/longitude so games do not need to configure it manually.
   - **Diurnal cycle:** Local solar time drives surface heating, afternoon convective instability (cumulus building into cumulonimbus and afternoon showers/thunderstorms in warm humid climates such as summer coastal subtropics), and pre-dawn/early-morning radiation fog and low stratus when humidity is high and wind is light.
   - **Synoptic fronts and pressure systems:** Multi-octave quintic-interpolated 1D deterministic noise (synoptic ~4.2-day barometric troughs/ridges, ~1.6-day frontal passages, ~5.5-hour mesoscale cells, and ~14-day deep-storm alignment) drives sea-level pressure (`~978..1034 hPa`), approaching high cirrus, frontal stratus/stratocumulus, wind acceleration, and multi-hour precipitation events up to severe/doomsday intensity.
   - **Surface wetness and visibility:** Visibility is derived from fog density, humidity haze, and precipitation rate. Surface wetness is computed purely from precipitation at `t`, `t - 30 min`, `t - 60 min`, and `t - 120 min` with temperature/wind/humidity-dependent drying, so wet surfaces persist after rain without requiring mutable history.

3. **Weather precedence (strictly preserved):**
   1. Debug weather override (F5 preset, weather cycle, `VICE_DEBUG_WEATHER*`, CLI/MCP `weather` / `weather-params`)
   2. Runtime weather API (`set_weather_state`, `set_weather_transition`, `set_cloud_weather`)
   3. Authored `.venv` environment `weather <preset>` line (cooked environment v5)
   4. Engine weather simulation (replaces the old static 0.52 coverage default)

   `RuntimeSceneRenderer::clear_authored_weather()` allows returning from a runtime API override back to `.venv` or simulation weather.

4. **Performance and telemetry:**
   - `RuntimeSceneRenderer` caches the evaluated `RuntimeWeatherSimState` and re-evaluates only when simulation settings change or effective simulation time moves by at least `0.25 s` (at most 4 Hz at 1x speed, instant on time scrubbing). CPU cost is negligible (< 5 microseconds per evaluation) and GPU cost is unchanged.
   - Simulation state (source, seed, coastal factor, regime, temperature, humidity, pressure, wind, visibility, fog density, surface wetness) is exposed in `RuntimeEnvironmentDebugSnapshot`, the F10 Developer HUD, `vice runtime env` / `vice runtime env-eval`, the MCP server (`tools/vice_mcp/server.py`), and appended columns in `frames.csv`.

## Consequences

- Every unreleased game with an `astronomy` declaration gets continuous, location- and season-aware evolving weather automatically with zero game-side weather code.
- Explicit scenario presets (`.venv weather`, runtime API, and debug scrubber) remain intact as higher-priority overrides.
- Replays and automated reference captures remain bit-for-bit deterministic.
