# ADR 0067: Finite-Depth Gerstner Water Surface and World-Space Sampling

- **Status:** Accepted
- **Date:** 2027-01-02

## Context

The Reality Matrix publishes a deterministic wind-wave environment, astronomical tide height and WorldClock time. The water renderer, temporal motion pass and rigid-body buoyancy must agree on the same wave surface. A vertical-only height field does not reproduce Gerstner orbital motion, and querying a horizontally displaced wave at an uncorrected world X/Z point makes collision and buoyancy disagree with the rendered geometry.

## Decision

1. **Shared four-band spectrum.** The CPU reference evaluator composes four directional wave bands from the Reality Matrix significant wave height, dominant period and wind direction. Each band uses finite-depth linear dispersion, `omega = sqrt(g k tanh(k h))`, a fixed wavelength scale, amplitude weight and direction spread. Current velocity advects phase consistently with WorldClock time.

2. **Parametric Gerstner geometry.** Every band contributes vertical displacement `A sin(phase)` and horizontal orbital displacement `Q A direction cos(phase)`. The choppiness factor is bounded from the configured steepness and capped so the supported wave profile remains well behaved. The sample exposes vertical height, horizontal X/Z displacement, surface velocity, foam potential and a normalized geometric normal.

3. **Geometric normals.** The evaluator accumulates the two parametric surface tangents, including horizontal-orbit derivatives, then computes the upward-facing normal from their cross product. This replaces the normal of a vertical-only height field and preserves interactions between the directional bands.

4. **One renderer definition.** The HDR water mesh evaluates the same CPU function at each undisplaced grid parameter point and applies the returned X/Y/Z surface position and normal. The temporal motion pass evaluates both current and prior Reality Matrix frames using the same convention, so wave propagation contributes to motion vectors rather than appearing as unexplained shading motion.

5. **World-space inverse sampling.** Renderer vertices are Lagrangian/parametric points, but a hull or collision query is Eulerian: its X/Z position is fixed in the world. `evaluate_runtime_water_surface_at_world_position` inverts the bounded horizontal displacement with a fixed-point solve. Buoyancy uses this helper so the water height and velocity are sampled beneath the actual world-space body location.

6. **Deterministic and backend-neutral.** The CPU evaluator is authoritative for both Metal and D3D12 vertex generation. It consumes only the supplied Reality Matrix frame and explicit settings; it does not read wall-clock time, renderer state or external data. The fixed-step physics adapter applies the resulting bounded impulse before the rigid-body domain advances.

## Limitations

- This is a deterministic spectral/Gerstner approximation, not a Navier–Stokes, shallow-water or ocean-circulation solver.
- Wind-derived significant wave height and dominant period are first-order environmental estimates. Coastal fetch, bathymetry, swell systems, refraction, breaking, foam advection and basin resonance remain separate work.
- The fixed-point inverse is bounded for the supported wave steepness profile; it is not a general solver for arbitrary authored displacement fields.

## Tests

- `vice_runtime_water_surface_tests` checks deterministic horizontal and vertical displacement, geometric-normal normalization, frame parity, time evolution, world-space inverse sampling, and buoyancy against a displaced wave point.
- `vice_planetary_terrain_metal_pipeline_tests` initializes the water HDR and motion pipelines on a native Metal device.
- The standard CI matrix builds and tests the shared implementation on macOS ARM64 and Windows x64.
