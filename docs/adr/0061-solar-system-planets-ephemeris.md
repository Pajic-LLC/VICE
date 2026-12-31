# ADR 0061: Solar System Planets from Approximate Keplerian Ephemeris

- **Status:** Accepted
- **Date:** 2026-12-31

## Context

With real stars rendered from the Yale Bright Star Catalog (ADR 0059), the five naked-eye solar system planets (Mercury, Venus, Mars, Jupiter, Saturn) are the brightest point-like objects in the twilight and night sky. Like the sun, moon, and stars, they must move along real orbits driven by the unified planet/space simulation clock rather than being placed decoratively.

## Decision

1. **JPL Approximate Keplerian Elements:** Implement `evaluate_runtime_planets` (`engine/runtime/include/vice/runtime/planets.hpp`, `engine/runtime/src/planets.cpp`) using Standish's JPL Table 1 orbital elements and centennial rates (1800–2050 AD, J2000.0) for Mercury, Venus, Earth, Mars, Jupiter, and Saturn.
2. **Kepler Solver & Coordinate Transform:** Solve Kepler's equation `M = E - e sin(E)` via 8 Newton-Raphson iterations per planet, compute heliocentric ecliptic positions, subtract Earth's heliocentric position for geocentric vectors, rotate by J2000 obliquity to equatorial coordinates, and transform to VICE's local tangent frame via `equatorial_to_local_direction`.
3. **Apparent Magnitude & Color:** Compute Sun-Planet-Earth phase angles and apparent visual magnitudes `V = V0 + 5 log10(r * Delta) + phase_curve(i)` (Mallama & Hilton / Meeus). Assign physically calibrated linear Rec.709 colors normalized to unit photopic luminance (silvery Mercury, creamy Venus, rusty-orange Mars, pale-amber Jupiter, golden Saturn).
4. **Uniform-Driven Additive Point Pass (HLSL + Metal Parity):** Render the 5 planets in the sky pass immediately after stars using `BlendMode::additive` and a 5-instance quad draw driven directly from a `frame_buffered_uniform` (`PlanetFieldConstants`, zero staging copies). Planets use the same TAA-stable Gaussian PSF (`sigma = 0.70` px, expanded slightly for Venus/Jupiter), Kasten-Young horizon extinction, volumetric/analytic cloud occlusion, and **no scintillation** (matching real extended planetary discs). Bright planets like Venus can remain visible into civil/nautical twilight even when fainter stars have washed out.

## GPU Cost Notes (Apple M2 Pro, Medium Tier, 1440p)

- 5 instanced ~6x6 px quads inside the existing HDR sky pass: **< 0.005 ms GPU** (essentially free), zero extra render targets, zero staging buffer copies.

## Low-Tier Fallback

- On `RenderQualityTier::low`, planets dimmer than magnitude `4.5` are skipped and cloud occlusion uses the analytic cloud transmittance fallback.
