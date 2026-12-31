# ADR 0056: Environment Time, Sun, Moon, and Weather Debug Scrubber

- **Status:** Accepted
- **Date:** 2026-12-31

## Context

Reviewing lighting across every real-world condition (deep night, dawn, noon, golden hour, dusk, clear skies through doomsday overcast, and varying moon phases) previously required editing project manifests or waiting on wall-clock time. In particular, diagnosing night-time lighting regressions requires rapidly scrubbing time of day, sun/moon angles, moon phase, and weather presets deterministically across both interactive sessions and headless reference captures.

## Decision

1. **Core engine controller (`vice::runtime::RuntimeEnvironmentDebugController`):**
   - Strictly engine-generic and debug-only: gated by `VICE_SHIPPING_BUILD` (when enabled, debug overrides compile out as no-ops).
   - **Time control:** pause/resume, time scale multiplier (`1x`, `60x`, `600x`, `3600x`, or arbitrary finite multiplier), absolute UTC date/time (`YYYY-MM-DDTHH:MM:SSZ`) or time-of-day, forward/backward stepping by any increment, and auto-cycling a full 24-hour day in `N` wall seconds.
   - **Sun:** derived from the existing Paul Schlyter solar ephemeris (`astronomy.hpp`) using UTC time and observer latitude/longitude, plus an optional direct elevation/azimuth override.
   - **Moon & Night Lighting:** extends `RuntimeCelestialFrame` with synodic `moon_phase` in `[0, 1)` and `moon_altitude_radians`, and introduces `RuntimeMoonlightFrame` (`evaluate_runtime_moonlight`) computing physically plausible directional moonlight and night-sky ambient intensity scaled by phase (with opposition-surge curve), horizon dip, and weather transmittance/ambient attenuation. When the sun is below the horizon and no authored directional light or authored HDR panorama overrides it, the scene renderer feeds moonlight as the active directional light and adds lunar scatter ambient into `RuntimeAtmosphereFrame` (with quantized sky-IBL fingerprinting).
   - **Coordination boundary:** this ADR exposes clean moonlight data (`RuntimeMoonlightFrame` on `RuntimeSceneRenderer::last_moonlight_frame()` and moonlight fields on `RuntimeAtmosphereFrame`) without modifying volumetric cloud raymarch or particle shaders, avoiding overlap with concurrent night-cloud/smoke shading fixes.
   - **Weather:** supports all `RuntimeWeatherPreset` values (`clear`, `partly_cloudy`, `overcast`, `storm`, `doomsday`), direct parameter overrides (coverage, density, precipitation, turbidity, wind), smooth timed blending between presets, and continuous weather cycling.

2. **Human/AI Parity:**
   - **In-engine Developer HUD (`F10` menu):** displays live UTC time, scale/pause/cycle, sun elev/azim, moon phase/illum/elev, and weather preset; adds menu-gated hotkeys `F1` (pause), `F2` (cycle scale/24h), `F3`/`F4` (-/+1h, `Shift` -/+15m), `F5` (cycle weather), `F6` (toggle weather cycle), `Shift+M` (step moon phase), and `Shift+R` (reset) without stealing gameplay keys. These Shift combinations avoid the macOS system shortcuts on F11 and F12; unmodified M and R remain gameplay keys.
   - **CLI (`vice.dev.v1`):** adds `vice runtime env <session> <action> ...` for live dev sessions over `RuntimeDevSession` (`RuntimeDebugRequestKind::environment_debug`) and `vice runtime env-eval ...` for deterministic offline evaluation.
   - **MCP Server (`tools/vice_mcp/server.py`):** zero-dependency stdio JSON-RPC 2.0 MCP server delegating directly to `vice runtime env` / `vice runtime env-eval` with token-efficient structured JSON responses.
   - **Reference Capture & Sweep:** `vice_render_reference` loads `VICE_DEBUG_*` environment variables, steps deterministically per frame, and writes `environment.json` beside capture outputs. `scripts/sweep_environment_lighting.py` sweeps configurable grids of `times x weathers x moon_phases` and writes `sweep_summary.csv` and `sweep_summary.json`.

## Consequences

- Engineers and AI agents can inspect any time-of-day, sun, moon, or weather combination in seconds with identical deterministic behavior across interactive play and automated reference captures.
- Night scenes without authored directional lights receive physically plausible moonlight directional + sky-ambient lighting out of the box.
- Shipping builds (`-DVICE_SHIPPING_BUILD=ON`) incur zero debug overhead and cannot be mutated by debug environment variables or hotkeys.

## Amendment: engine-owned sky, single simulation

Authored global `.venv` panoramas no longer override visible sky radiance, global sky IBL, or moonlight. The astronomy simulation and debug overrides always drive sun, moon, stars, sky IBL, volumetric clouds, and aerial haze as a single coherent simulation. Global `.venv` panoramas log a one-time deprecation warning while preserving non-sky fields (`weather`, `aerial_density_per_meter`). Surface directional moonlight/sunlight is suppressed only when a scene authors its own directional light (with a one-time warning advising use of the engine celestial light) so directional lighting is never double-counted.

## Amendment: Engine weather simulation controls and telemetry (ADR 0058)

`RuntimeEnvironmentDebugSnapshot` now carries the active weather source (`sim`, `env`, `runtime`, `debug`), simulation seed, effective coastal factor, weather regime, temperature, relative humidity, sea-level pressure, wind speed/direction, visibility, fog density, and surface wetness. `RuntimeEnvironmentDebugController`, `vice runtime env`, `vice runtime env-eval`, and the MCP server expose `weather-sim` / `--seed` / `--coastal` knobs (and `VICE_DEBUG_WEATHER_SEED`, `VICE_DEBUG_WEATHER_COASTAL`) while time scrubbing continuously drives the weather simulation whenever no weather override is active.
