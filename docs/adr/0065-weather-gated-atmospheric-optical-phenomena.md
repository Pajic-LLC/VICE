# ADR 0065: Weather-Gated Atmospheric Optical Phenomena

- **Status:** Accepted
- **Date:** 2027-01-01

## Context

The VICE atmosphere already receives a deterministic weather frame containing cloud layers, precipitation, turbidity and direct-sun transmittance. The sky did not yet use those shared weather inputs to produce optical phenomena. Adding hand-authored effect toggles would make halos or rainbows appear without the atmospheric conditions that cause them.

## Decision

1. **One weather-derived optics frame.** `evaluate_runtime_atmospheric_optics` derives four bounded values from the same `RuntimeWeatherFrame` consumed by clouds and lighting: liquid-precipitation potential, high-altitude ice-crystal coverage, aerosol turbidity and direct-solar visibility. It reads no wall clock, network source or renderer state.

2. **Rainbow gating.** A primary rainbow is evaluated around the antisolar direction. The primary bow's inner violet and outer red radii are approximated at 40.6 and 42.4 degrees. Rain-droplet availability, Sun elevation and direct solar transmission all gate the effect. The sky contribution is composed before volumetric clouds, so foreground cloud extinction hides it.

3. **Ice-crystal halo gating.** The 22-degree solar and lunar halos require a non-zero estimated ice-crystal column. Cirrus layers contribute according to altitude, thickness, coverage and density. A cumulonimbus layer may contribute only through its upper anvil fraction. Low stratus and ordinary low/mid-level water clouds do not create an ice halo in this model.

4. **Sundogs.** The two parhelia are approximated at the solar altitude and about 22 degrees to either side in azimuth. They are gated by ice-crystal coverage, direct solar visibility and low solar elevation. This is a real-time plate-crystal approximation, not a full orientation-distribution or polarization solution.

5. **Backend parity.** HLSL and Metal consume the same `optical_phenomena` float4 and implement the same angular geometry, gating and spectral ordering.

6. **Quality and truth.** This is a small additive evaluation inside the existing sky pass. It does not add draw calls, render targets, compute dispatches or texture allocations. Low/Medium/High/Ultra tiers share the same weather-derived truth; future quality tiers may adjust sampling/temporal stability but must not invent or remove weather conditions.

## Limitations and follow-up

- Rainbow radiance is a real-time spectral-band approximation; it does not yet integrate Mie scattering through a spatially varying droplet volume or model the secondary bow, Alexander's dark band, supernumerary bows or polarization.
- Halos and sundogs use a simplified ice-crystal column and plate alignment assumption. Crystal habits, orientation distributions, temperature-dependent phase and polarization are not yet simulated.
- The circumhorizontal arc, 46-degree halo, fogbows, glories and coronae are not implemented by this ADR.
- The weather driver remains a deterministic climate/synoptic approximation, not a coupled numerical weather prediction or fluid solver. The optical layer does not imply those missing simulation systems are complete.
- Native HLSL/Metal builds, reference-sky image fixtures and M2 Pro GPU captures are required before making measured visual or performance claims.

## Tests

- `vice_runtime_atmospheric_optics_tests` verifies clear-air, storm, high-cirrus, low-stratus, cumulonimbus-anvil, shallow-cloud, bounded and deterministic weather inputs.
- CI must compile the modified HLSL and Metal sky shaders and run the runtime test target on supported runners.
