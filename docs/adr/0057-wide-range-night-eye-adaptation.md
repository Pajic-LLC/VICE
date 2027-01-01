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

## Amendment: low-key night exposure

After the wide-range adaptation landed, a zero-environment Miami midnight capture on the M2 read like overcast dusk. Top-12% sky luminance (0-255) was 57.8 in the default cockpit, 93.0 on the follow camera, 127.7 on the full moon and 87.1 on the new moon. The cockpit interior, dash, skyline and building windows (emissive 0.41-0.68) were blown out to near white.

Two causes:

- The night curve `1.72 * (key_ratio / 1.72) ^ 0.82`, capped at `2^16`, compensated almost fully for falling luminance. At a metered average of `1e-4` the gain was about 538, and at the `1e-5` floor about 3550.
- The center-weighted 7x7 log average let a dark near-field cockpit or dash pull the metered average down, which raised the night gain further.

Decision:

- Daylight is unchanged. While the key ratio is at most `1.72`, exposure stays `clamp(key_ratio, 0.62, 1.72)` from the same center-weighted log average.
- Below that, the target key falls as scene luminance drops, in the spirit of Krawczyk's luminance-dependent key: `exposure = min(1.72 * (night_ratio / 1.72) ^ 0.42, 128)`, where `night_ratio = 0.19 / night_average`. The curve is continuous at `1.72`. The cap is `128` (`2^7`), inside the `2^6`-`2^8` range: at the `1e-5` meter floor the uncapped gain is about 86, so the cap only guards pathological frames. A gain near 86 still lifts a moonlit sky out of black while leaving night clearly darker than day.
- Night-only percentile metering: the 49 meter samples are sorted by log luminance and the 65th percentile (index 32) is taken. The night average is the brighter of the log average and that percentile, so a dark near-field cannot drive the gain up, while a uniformly dark night sky still meters dark. Daylight keeps the log average.
- The stored scene luminance used for the scotopic shift remains the log average.

The night-sky witness now also asserts that the night median LDR is below half the day median, that full-moon nights are brighter than new-moon nights, that the moon disc stays visible, and that a synthetic 0.5 HDR emissive patch, exposed with the night curve evaluated at the frame's HDR median, does not clip to 1.0.

## Amendment: Exposure-relative bloom

Bloom highlight extraction thresholded raw pre-exposure HDR at 1.35. The full moon disc is about 0.047 HDR, so it never bloomed at night and had no glare, even though the adapted night exposure lifts it well above middle gray on screen.

The extract pass now binds the previous frame's adapted exposure, `exposure_history[1 - exposure_write_index]`, thresholds `brightness * exposure`, and divides the extracted excess back by that exposure so tone mapping applies exposure once. While the adapted exposure is at most 1.72, the daylight range, the factor is 1 and bloom is identical to the previous raw-HDR threshold. Above 1.72 the moon and bright points receive a subtle glare. With adaptive exposure disabled the stored exposure is 1, so fixed-exposure frames are unchanged.

At night the displayed threshold is lowered linearly: the default 1.35 falls to 0.25 as adapted exposure goes from 1.72 to 8, scaled proportionally for authored thresholds. The measured clear full-moon exposure is about 8.6, where the moon disc is only about 0.43 after exposure, so a threshold of 0.8 still extracts no moonlight. Night blur also mixes in a wider normalized lobe. Daylight extraction and blur are unchanged. All bloom passes declare and bind the same exposure texture slot, because the passes share the shader source.

The night sky also adds a subtle clear-air aureole from aerosol scattering around the moon. It follows lunar illumination and fades out in daylight. The witness reads the bloom texture directly and compares daytime bloom with a CPU evaluation of the original extraction and blur.

Amended by [ADR 0063](0063-night-exposure-and-color-for-lit-urban-scenes.md): night exposure, scotopic color and highlight mapping for lit urban scenes.
