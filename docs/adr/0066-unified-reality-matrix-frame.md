# ADR 0066: Unified deterministic Reality Matrix frame

- Status: Accepted
- Date: 2027-01-01

## Context

VICE already has independent deterministic astronomy, solar-system planet, weather, planetary-atmosphere and render-quality evaluators. Calling them separately allows consumers to accidentally evaluate different ticks, use different observer settings, or derive inconsistent weather attenuation and atmospheric aerosol state.

The weather driver also needs spatial structure. A purely time-varying point sample is insufficient for regional fronts and coherent weather transitions.

## Decision

Introduce `RuntimeRealityMatrixInput` and `RuntimeRealityMatrixFrame` as the common engine-owned snapshot boundary.

The frame is evaluated from one `WorldClock` snapshot and explicit astronomy, weather, atmosphere, observer-altitude and quality inputs. It contains:
- the authoritative celestial frame and visible-planet ephemeris;
- the meteorological sample and render-ready weather state;
- direct-solar transmittance, sky ambient attenuation and haze from that exact weather state;
- an atmosphere profile whose aerosol turbidity responds to that same meteorological sample;
- a derived surface response for soil/canopy moisture, vegetation moisture and heat stress, snowfall/ice potential, runoff/flood potential and wind-wave height/period/direction, equilibrium lunar/solar tide forcing and a four-band finite-depth Gerstner water-surface evaluator, plus a WorldClock-driven persistent integrator for soil moisture, canopy wetness, snow water equivalent and standing water;
- a storm frame with developing/mature/dissipating classification, convective updrafts, downdrafts, outflow, deterministic lightning strike positions/timing and geodesic bearing, transient HLSL/Metal sky flashes, flash intensity, star washout and distance-delayed thunder;
- a night-environment frame that samples geographically anchored artificial-light source inputs, computes distance falloff, local illuminance, skyglow tint, an estimated Bortle brightness class and cloud-amplified night skyglow while keeping astronomical sky and moonlight separate; the star limiting magnitude and Milky Way contrast respond to the same skyglow; local artificial illuminance also contributes to the procedural sky IBL ground hemisphere so night-lit surfaces receive ambient fill;
- an optional camera polarizer that applies the Rayleigh scattering polarization fraction and Malus-law transmission to single-scattered atmospheric light in both shader backends;
- a celestial-body screen-space LOD policy that keeps stars/Sun as point or analytic finite-distance spheres and selects near-field meshes/terrain streaming for nearby planets and moons using physical radius, distance and projected pixel diameter;
- a `RuntimeLunarTerrainController` that hands off from the far-field analytic Moon to the existing `PlanetaryTerrainWorld` streamer, suppresses the sky sphere while terrain is active, and supplies deterministic mare/highland/crater relief plus global-frame pose conversion helpers. The lunar controller caps residency at 256 MiB CPU/128 MiB GPU, 2048 selected tiles and LOD14 for the M2 Pro baseline;
- observer geometric horizon dip and moonlight attenuated by the shared weather state;
- a quality plan that changes sampling budgets without changing simulation truth.

The evaluator is pure and does not read wall-clock time or renderer state. Invalid inputs are reported through the frame's validity flag and replaced with finite defaults for defensive runtime behaviour.

The deterministic weather driver gains an advected two-dimensional, C2-continuous regional pressure/front field. Longitude is compressed by latitude to approximate local east-west distance; broad and mesoscale noise channels evolve by deterministic coordinate advection. The same field influences frontal pressure, wind direction and wind speed. Nearby observers therefore sample coherent conditions while separated regions can diverge.

## Consequences

- Scene systems can share one frame and avoid divergent per-consumer time/weather calculations.
- The renderer now publishes its resolved celestial/weather state through the shared frame and exposes `last_reality_matrix_frame()` for downstream systems. It accepts a bounded geographic artificial-light source atlas through `set_artificial_light_sources()`; the resulting skyglow is uploaded to the HLSL/Metal sky pass as a separate additive horizon-weighted component.
- The frame is a stable extension point for surface water, vegetation, precipitation, lightning and artificial-light coupling.
- Existing render consumers are not silently migrated by this API addition; integration must be completed subsystem by subsystem.
- The current regional weather field is a deterministic meteorological approximation, not numerical weather prediction or a fluid solver.
- Surface forcing estimates do not replace ocean circulation, a full spectral wave solver or a vegetation growth model. VICE now exposes a finite-depth four-band Gerstner evaluator and equilibrium tide forcing for game water surfaces. The scene-owned surface integrator persists bounded soil moisture, canopy wetness, snow water equivalent and standing water from WorldClock deltas; it remains a simplified bucket hydrology/snow model rather than a spatial runoff solver.
- Storm stage and lightning are deterministic analytic approximations driven by the regional weather sample. They are not a cloud-resolving convection solver; lightning event cells are seeded local regions rather than a global charge/separation simulation.
- Artificial-light sources are supplied by content/world data. The frame provides geographic falloff and atmospheric cloud amplification, but a production VIIRS-derived global light-pollution atlas and renderer integration remain to be delivered.
- Native performance and cross-backend visual parity must be measured before assigning final tier budgets.

## Validation

The Reality Matrix tests check input validation, deterministic repeatability, shared weather/atmosphere coupling, horizon dip, moonlight direction, and quality-tier separation from simulation truth. Regional weather tests check repeatability, nearby spatial continuity, regional pressure variation, temporal continuity and reversible time scrubbing. Storm tests check lifecycle classification, deterministic strike timing/location/bearing, flash timing and distance-delayed thunder. Shader parity tests cover the transient lightning flash constant and HLSL/Metal response. Night-environment tests check geographic source contribution, night gating, cloud amplification bounds, chromaticity and invalid atlas input handling. A CPU reference test covers Rayleigh polarization and Malus-law transmission against the shader formula. The optional polarizer uses the Rayleigh polarization fraction ρ=(1-μ²)/(1+μ²) and Malus-law transmission; multiple scattering remains treated as unpolarized. Surface-state tests check persistent wetness, snow accumulation, standing-water response, idempotent same-tick evaluation and rewind reset. Water tests check deterministic Gerstner height/normal/velocity, finite-depth response and equilibrium tide displacement. Celestial LOD tests cover point, analytic-sphere, near-field-mesh and terrain-streaming thresholds. Lunar terrain tests cover deterministic maria/crater elevation, neutral rough material and local-to-global pose conversion. End-to-end reference tests pin Miami summer-solstice noon/midnight and London winter-solstice noon to fixed Unix epochs and verify Sun altitude/night state reproducibly.
