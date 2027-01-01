# ADR 0061: Solar System Planets from Approximate Keplerian Ephemeris

- **Status:** Accepted
- **Date:** 2026-12-31

## Context

With real stars rendered from the Yale Bright Star Catalog (ADR 0059), the five naked-eye solar system planets (Mercury, Venus, Mars, Jupiter, Saturn) are the brightest point-like objects in the twilight and night sky. Like the sun, moon, and stars, they must move along real orbits driven by the unified planet/space simulation clock rather than being placed decoratively.

## Decision

1. **JPL Approximate Keplerian Elements:** Implement `evaluate_runtime_planets` (`engine/runtime/include/vice/runtime/planets.hpp`, `engine/runtime/src/planets.cpp`) using Standish's JPL Table 1 orbital elements and centennial rates (1800–2050 AD, J2000.0) for Mercury, Venus, Earth, Mars, Jupiter, and Saturn.
2. **Kepler Solver & Coordinate Transform:** Solve Kepler's equation `M = E - e sin(E)` via 8 Newton-Raphson iterations per planet, compute heliocentric ecliptic positions, subtract Earth's heliocentric position for geocentric vectors, rotate by J2000 obliquity to equatorial coordinates, and transform to VICE's local tangent frame via `equatorial_to_local_direction`.
3. **Apparent Magnitude & Color:** Compute Sun-Planet-Earth phase angles and apparent visual magnitudes `V = V0 + 5 log10(r * Delta) + phase_curve(i)` (Mallama & Hilton / Meeus). Assign physically calibrated linear Rec.709 colors normalized to unit photopic luminance (silvery Mercury, creamy Venus, rusty-orange Mars, pale-amber Jupiter, golden Saturn).
4. **Uniform-Driven Additive Point Pass (HLSL + Metal Parity):** Render the 5 planets in the sky pass immediately after stars using `BlendMode::additive` and a 5-instance quad draw driven directly from a `frame_buffered_uniform` (`PlanetFieldConstants`, zero staging copies). Planets use the same TAA-stable Gaussian PSF (`sigma = 0.70` px, expanded slightly for Venus/Jupiter), Kasten-Young horizon extinction, volumetric/analytic cloud occlusion, and **no scintillation** (matching real extended planetary discs). Planets fade with the same visibility rules as stars.

## GPU Cost Notes (Apple M2 Pro, Medium Tier, 1440p)

- 5 instanced ~6x6 px quads inside the existing HDR sky pass: **< 0.005 ms GPU** (essentially free), zero extra render targets, zero staging buffer copies.

## Low-Tier Fallback

- On `RenderQualityTier::low`, planets dimmer than magnitude `4.5` are skipped and cloud occlusion uses the analytic cloud transmittance fallback.

## Saturn Rings, Rendering Pass, Debug Output and Accuracy

- **Saturn ring model:** Saturn's apparent magnitude uses Mallama and Hilton (2018), Eq. 10: `V = 5 log10(r * Delta) - 8.914 - 1.825 sin(beta) + 0.026 alpha - 0.378 sin(beta) exp(-2.25 alpha)`. The ring-plane inclination seen from Earth and from the Sun comes from Saturn's IAU north pole (RA 40.589 deg, Dec 83.537 deg, J2000). The effective inclination is `beta = sqrt(beta_E * beta_S)` when Earth and the Sun are on the same side of the ring plane, approximated here by `sin(beta) = sqrt(abs(sin(beta_E) * sin(beta_S)))`, and `beta = 0` when they are on opposite sides and the rings are backlit.
- **Rendering pass:** Planets are drawn in a dedicated additive pass (HLSL and Metal) that mirrors the star shader math (ADR 0059): magnitude to relative flux, Kasten-Young airmass extinction, horizon fade, cloud occlusion and a Gaussian point sprite. Planets do not scintillate. They use the same daytime visibility, limiting magnitude and moonlight dimming as the stars. The star catalog itself is a static GPU-only buffer, which is why the moving planets use a separate pass.
- **Debug output:** The environment debug snapshot JSON, returned by `vice runtime env`, `vice runtime env-eval` and the MCP environment tools, includes a top-level `planets` array with one entry each for mercury, venus, mars, jupiter and saturn. Each entry has `name`, `alt_deg`, `az_deg` (compass azimuth, 0 north, 90 east), `mag`, and J2000 `ra_deg` and `dec_deg`.
- **Accuracy:** Compared with JPL Horizons for all five planets on 2000-01-01 12:00 UTC, 2024-06-01, 2025-01-01 and 2026-01-01 (00:00 UTC), the worst position error is 0.157 deg and the worst magnitude error is 0.163 mag. `vice_runtime_planets_tests` requires each sample to be within 1 deg and 0.35 mag. Light travel time, aberration and the observer's diurnal parallax are ignored.
- **Sources:** JPL SSD, "Approximate Positions of the Planets" (Standish), https://ssd.jpl.nasa.gov/planets/approx_pos.html; JPL Horizons, https://ssd.jpl.nasa.gov/horizons/; A. Mallama and J. L. Hilton, "Computing Apparent Planetary Magnitudes for the Astronomical Almanac" (2018), https://arxiv.org/abs/1808.01973.
