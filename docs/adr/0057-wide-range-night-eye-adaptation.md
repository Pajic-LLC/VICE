# ADR 0057: Night eye adaptation and moon disc sampling

## Status

Accepted

## Context

A project with no global `.venv` and no authored directional light rendered a night sky that was almost black after tonemapping.

macOS witness on a zero-environment scene, camera forward `(0, 0.707, 0.707)` matching the logged moon direction, full-moon illumination 1:

- Clear full moon, adapted: moon-disc HDR at the frame center `0`, LDR `0`. Sky HDR mean `6.88e-06`, sky LDR mean `2.18e-05`.
- Partly cloudy full moon: center HDR `9.81e-05`, sky HDR mean `4.27e-05`, clouds reported on.
- Brightest night pixel about `0.327` HDR and `0.825` LDR, at `(78, 164)`, unchanged between full and new moon. Only 3 HDR pixels exceeded `0.002`. Those are stars, and they are already visible.
- Day noon clear: sky LDR mean `0.493`.

The old meter clamped sampled luminance to at least `0.025` and clamped exposure to `[0.62, 1.72]`. A night sky whose HDR luminance is around `1e-5` cannot be lifted, so the background and moonlit clouds quantize to black. Stars are bright enough in HDR to survive that clamp.

At 1280x720 the full-moon disc is present: HDR about 0.047, and after the wider adaptation LDR 1.0. The missing moon disc in the 320x180 witness is a sampling problem, not a zero radiance scale. The moon angular radius is about `0.0045` radians. At 180 lines and a 60 degree vertical field of view, one pixel is about `0.0058` radians, and the nearest pixel centers to the screen center are about `0.00454` radians away, just outside the disc. The disc falls between pixels. At 720 lines the nearest pixel center is about `0.0011` radians from the center, and the disc spans about 6 pixels. The shader writes the moon when a view ray hits it: illumination was 1, the disc is not gated by star visibility, and a radiance near `0.075` does not underflow fp16.

## Decision

- Meter down to `1e-5` scene luminance.
- Keep the previous daylight exposure range, floor `0.62` and ceiling `1.72`, while the key ratio is at most `1.72`.
- Below that, use `1.72 * (key_ratio / 1.72) ^ 0.82`, capped at `2^16`, so a moonlit sky background is lifted into a visible deep blue while remaining darker than day.
- Store adapted scene luminance beside exposure and apply a scotopic blue shift and reduced saturation at low luminance.
- Scale adaptation speed by quality tier: Low 0.75, Medium 1.0, High 1.35, Ultra 1.7.
- With adaptive exposure disabled, keep exposure 1 and treat stored luminance as photopic.
- Report composited clouds from `effective_volumetric_clouds_enabled()`, which `frames.csv` writes as `volumetric_clouds`.
- The night-sky witness renders at 1280x720 and searches the frame, so a one-pixel moon disc is not missed.
- The sky shader adds a dim blue night background from starlight and lunar skylight, scaled by star visibility, so a clear night sky is not exactly zero.

## Consequences

- Night backgrounds and moonlit clouds become visible without turning night into day.
- Daylight exposure is unchanged.
- A low-resolution capture can still miss a moon disc that lands between pixel centers. That is sampling, not a missing moon.
