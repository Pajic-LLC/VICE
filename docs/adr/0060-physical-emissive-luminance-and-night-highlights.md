# ADR 0060: Physical emissive luminance and night highlight handling

## Status

Accepted

## Context

On the Bay Run night drive test (46a0a1c1, moon below the horizon) the skyline and window emissives, authored as unitless 0.41-0.68, and the cockpit headliner clipped to pure white over large areas. Night exposure is about 60-86 (ADR 0057, cap 128).

Causes in the tonemap pass (`vice_runtime_tonemap_fs`, HLSL and Metal):

- Emissives of 0.41-0.68 multiplied by an exposure near 86 reach 35-58 exposed. The ACES fit maps 35 to about 0.996, so they clip.
- `vice_filmic_tonemap` desaturates highlights above luma 0.65 by up to 42%, which turns what is left into flat white.
- The scotopic rod shift is driven only by the global metered scene luminance, so it also desaturates and blue-shifts bright pixels that a dark-adapted eye sees with its cones.

There was also no physical definition of emissive values, so games could not tell what a unitless emissive means.

## Decision

- Night factor: `night = smoothstep(2, 8, adapted exposure)`. Daylight exposure never exceeds 1.72, so `night` is exactly 0 and the daylight path is unchanged.
- Cone recovery at night: the scotopic amount is scaled by `1 - smoothstep(0.08, 0.8, exposed pixel luminance)`, blended in by `night`. Bright pixels keep their color.
- Chroma-preserving highlight shoulder at night, before color grading and `vice_filmic_tonemap`: for exposed luminance `L` above a knee of 0.85, `L' = 0.85 + (L - 0.85) / (1 + (L - 0.85) / 0.25)`, lerped toward `L` by `1 - night`. RGB is scaled by `L' / L`, so hue and saturation are preserved. The range is 0.25, so the compressed luminance approaches 1.10. A larger range left the result near 0.97 linear, where the filmic highlight desaturation (up to 42%) washed the color out again, so bright sources roll off instead of clipping to white.
- Both changes are in the HLSL and Metal `vice_runtime_tonemap_fs` and cost a few scalar operations per pixel at night only.
- `engine/runtime/include/vice/runtime/emissive.hpp` defines emissive luminance in nits (cd/m^2) and the legacy compatibility scale: 1.0 legacy scene-linear emissive = 250 nits. Typical values: lit office window about 50-300 nits, phone screen about 500 nits, car taillight about 1,000-5,000 nits, streetlamp lens about 10,000 nits and up.

## Consequences

- Night windows and signs stay bright and colored instead of solid white, and night stays darker than day.
- Daylight output is unchanged.
- Existing legacy emissive values keep rendering as before in scene-linear terms; the scale only gives them a physical interpretation.
- Very bright sources (streetlamp lenses, taillights) compress to a bright colored core rather than clipping.
- Open: what lights the cockpit headliner at night (interior spot spill, sky IBL or bloom) is not yet traced. The shoulder keeps it from clipping, but its lighting source still needs checking.

Amended by [ADR 0063](0063-night-exposure-and-color-for-lit-urban-scenes.md): night exposure, scotopic color and highlight mapping for lit urban scenes.
