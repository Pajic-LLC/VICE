# ADR 0063: Night exposure and color for lit urban scenes

## Status

Accepted. Amends ADR 0057 and ADR 0060.

## Context

On f26535bb, Bay Run night captures still showed a mostly gray image with flat, nearly white skyline and windows. The ADR 0060 shoulder was running in the gameplay path: HLSL and Metal share the same tone-map design, bloom happens before tone mapping, the scene targets are rgba16_float, and tone mapping reads the exposure written in the current frame. In the follow camera, pixels at luma 245 or above fell from 36,313 (46a0a1c1) to 23 (f26535bb). The brightest pixels instead gathered around 232 to 239.

- The old shoulder approached exposed luminance 1.10, so windows of different brightness became the same pale value.
- Per-channel ACES and the filmic highlight desaturation removed the remaining color.
- The scotopic shift was driven by the log-average luminance, which a dark sky and cockpit pull down, so a lit city was treated like a moonless field.
- The log average and 65th percentile of the meter ignored emissive windows that covered a minority of the samples, so the night gain stayed near its dark-field value.

## Decision

- Exposure metering (ADR 0057): at night, the 92nd percentile of the 49 meter samples (index 44) limits the gain to `0.75 / highlight`, with a floor of 1.0. The guard only lowers the gain. Fewer than five bright samples out of 49, such as a moon, do not trigger it. Daylight metering is unchanged.
- The exposure texture stores the night factor computed before this guard in its previously unused z channel. Night tone mapping and reduced rod vision therefore remain active when city lights lower the gain into the daylight exposure range. In daylight this channel is zero.
- Scotopic amount at night is multiplied by `lerp(0.15, 1.0, smoothstep(3, 24, adapted exposure))`. City scenes are mesopic and keep color; dark fields keep full rod vision.
- Highlight shoulder (ADR 0060): above knee 0.6, exposed luminance becomes `0.6 + 0.9 * log(1 + (L - 0.6) / 0.9)`, scaling RGB together.
- Night filmic mapping fades out the filmic highlight desaturation. From graded peak 0.1 to 0.5 it blends toward applying ACES to the brightest channel and preserving the RGB ratios. Above 0.8 linear, that peak rolls off toward 0.92 linear, so bright isolated sources keep their hue without clipping.
- Both HLSL and Metal implement the same changes.

## Debug controls

Independent of the debug clock, and compiled out of shipping builds like the camera override:

- `VICE_DEBUG_BLOOM=0` disables bloom; `1` enables it.
- `vice runtime env <session> bloom on|off`; MCP `vice_env_bloom` with `session` and `enabled`.
- `VICE_DEBUG_IBL_SCALE=<0..16>` scales diffuse and specular environment lighting on surfaces, including reflection probes. 0 disables it and 1 is normal. The visible sky is unchanged.
- `vice runtime env <session> ibl-scale <0..16>` or `ibl-scale auto`; MCP `vice_env_ibl_scale` with `session` and `scale` or `auto`.
- `reset` restores bloom and IBL defaults.

## Verification

- `vice_runtime_night_highlight_tests` mirrors the CPU math and checks daylight against the original mapping.
- `vice_runtime_night_tonemap_gpu_tests` extracts the production HLSL or Metal metering and tone-mapping shaders and runs them on the GPU with emissive window patches at 125 and 150 nits and a pale surface under night lighting. It also checks the debug controls. Follow-up: extend this to a full scene render with cooked emissive material quads and engine sky IBL, if additional coverage of the material path is needed.
- Existing daylight render reference fixtures remain the end-to-end daylight check.
