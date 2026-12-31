# ADR 0059: Real Bright Star Catalog Rendering

- **Status:** Accepted
- **Date:** 2026-12-31

## Context

VICE's unified planet/space simulation computes real sun/moon positions and local sidereal rotation (`engine/runtime/src/astronomy.cpp`), but stars were previously synthesized as random procedural hash dots in the sky fragment shader (`vice_procedural_stars`). Real night skies need real constellations, accurate magnitudes and colors, physical atmospheric extinction, and stable anti-aliased rendering under TAA.

## Decision

1. **Embedded Public-Domain Catalog:** Embed the Yale Bright Star Catalog (5th Revised Edition, Hoffleit & Warren 1991, public domain) filtered to `Vmag <= 6.55` (8,610 stars) as a compact 8-byte-per-star binary table (`PackedStarRecord`, ~67 KB total), sorted ascending by visual magnitude (brightest first).
2. **Physical Color and Flux:** Convert Johnson `B-V` color indices to correlated color temperatures using Ballesteros (2012) and then Planckian chromaticities to linear Rec.709 RGB normalized to unit photopic luminance so visual magnitude `10^(-0.4 * m)` governs perceived brightness.
3. **Instanced Sub-Pixel Billboard Pass (HLSL + Metal Parity):** Replace `vice_procedural_stars` in `sky_shaders.hpp` with an additive (`BlendMode::additive`) instanced quad draw inside the existing sky render pass.
   - Each star is transformed from J2000 equatorial coordinates into VICE's local tangent frame (`+X` east, `+Y` up, `+Z` south) via the existing sidereal/latitude transform.
   - Stars are rendered as screen-aligned quads with an energy-conserving Gaussian PSF (`sigma = 0.65` px) centered on the exact sub-pixel clip position so TAA jitter samples smoothly without aliasing or flickering.
   - Kasten-Young (1989) airmass drives wavelength-dependent Rayleigh/aerosol horizon extinction (reddening and dimming near the horizon) and subtle airmass-scaled multi-frequency scintillation.
   - Stars are dimmed by moonlight/sky brightness, twilight, Bortle light pollution (via limiting magnitude), and physically occluded behind volumetric and analytic clouds by sampling `cloud_volume_texture`.
4. **CPU Prefix Culling:** Because the catalog is sorted brightest-first, the CPU computes the effective limiting magnitude and binary-searches `star_count_for_limiting_magnitude` so only visible stars are submitted to `draw(6, visible_star_count)`.

## GPU Cost Notes (Apple M2 Pro, Medium Tier, 1440p)

- Static GPU buffer: `8,610 * 32 B = 275.5 KB` uploaded once at renderer initialization.
- Per-frame cost: at most 8,610 instanced 4x4-pixel quads (~50% culled below horizon and outside frustum in the vertex shader), adding **~0.05–0.12 ms GPU** on M2 Pro Medium at dark night, and **0.00 ms** during daytime or heavy overcast.
- No extra render pass or render target is created; stars draw inside the existing HDR sky pass.

## Low-Tier Fallback

- On `RenderQualityTier::low`, limiting magnitude is capped at `4.5` (at most 904 stars), scintillation is disabled, and cloud occlusion falls back to the analytic cloud layer transmittance without requiring volumetric cloud textures.
