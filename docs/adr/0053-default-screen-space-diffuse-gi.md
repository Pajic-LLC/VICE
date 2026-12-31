# ADR 0053: Default screen-space diffuse GI after M2 Pro qualification

Status: Accepted. Updates the default recorded in ADR 0047. The screen-space
reflection default is updated by ADR 0055.

## Context

The minimum supported performance target is an Apple M2 Pro with 16 GB.
Medium should hold 60 fps (GPU p95 at or below 16.6 ms) at its scaled
resolution with headroom, and High may target 30 to 60 fps. Measurements
were taken on a real Apple M2 Pro with 16 GB, macOS 27.0.1, on AC power,
with a 2560x1440 output. Each configuration ran twice, with 60 warmup
frames and 240 measured frames per run. Values are averages of the two runs.

Both test scenes are light. The presentation playground is a small engine
example, and the PBR fixture contains only a floor and a sphere (four
entities). These results do not represent a dense city, a planetary
terrain scene, or a full game. A heavier benchmark is tracked in issue #616.

The M2 Pro does not meet the engine's hardware ray-tracing requirement
(Apple GPU family 9, M3 and later), so High and Ultra resolve to Medium on
this machine. Their measured costs are therefore similar to Medium. Native
full-resolution High and Ultra tracing on hardware with ray tracing was not
measured.

## Decision

Screen-space diffuse GI is enabled by default on Medium, High and Ultra,
including when the automatic tier selects one of them, and disabled on Low.
It adds about 0.4 ms to Medium GPU p95 at full resolution and about 0.2 ms at
0.67 render scale in the PBR fixture, with clean logs after the Metal
dispatch fix in #618.

\`VICE_SCREEN_SPACE_DIFFUSE_GI\` overrides the tier default. The values
\`1\`, \`true\` and \`on\` force the setting on, and any other value, such as
\`0\`, \`false\` or \`off\`, forces it off. The environment override also takes
precedence over the renderer's diagnostic setting. Existing pass
requirements still apply: Low has zero SSGI rays, the pass needs GPU PBR
receivers, and devices with hardware ray tracing continue to use ray-traced
GI instead of this screen-space path. On the M2 Pro, where High and Ultra
fall back to Medium, those selections run screen-space diffuse GI.

At the time of this decision, screen-space reflections and MetalFX temporal
upscaling remained opt-in. ADR 0055 later enabled screen-space reflections by
default on Medium and above; MetalFX temporal upscaling remains opt-in.

## Presentation playground matrix

Output and render resolution were 2560x1440. GPU time is average / p95 / p99
in milliseconds.

| Tier | Baseline | +SSR | +SSGI | +MetalFX temporal | All on |
|---|---|---|---|---|---|
| Low | 3.76 / 4.03 / 4.28 | 4.88 / 5.20 / 5.57 | 3.75 / 4.03 / 4.47 | 3.73 / 3.96 / 4.25 | 4.88 / 5.20 / 5.49 |
| Medium | 4.74 / 5.08 / 5.41 | 7.48 / 7.92 / 8.26 | 4.74 / 5.03 / 5.35 | 4.75 / 5.06 / 5.46 | 7.45 / 7.81 / 8.10 |
| High | 4.72 / 5.03 / 5.32 | 7.47 / 7.85 / 8.22 | 4.76 / 5.08 / 5.42 | 4.73 / 5.00 / 5.37 | 7.49 / 7.91 / 8.28 |
| Ultra | 4.75 / 5.09 / 5.52 | 7.48 / 7.84 / 8.24 | 4.73 / 5.06 / 5.36 | 4.74 / 5.05 / 5.41 | 7.46 / 7.83 / 8.13 |

This scene has no GPU PBR receivers, so SSGI did not run there. Low reported
disabled, and Medium reported no material receivers. Temporal upscaling also
did not run because the scene rendered at full resolution. Neither column is
therefore a measurement of the active feature.

## PBR fixture: SSR and temporal upscaling

GPU p95 in milliseconds. The 0.67 scale renders at 1715x965 and upscales to
2560x1440. The native baseline uses the previous defaults, with SSR and SSGI
off.

| Tier | Native baseline | Native +SSR | 0.67 spatial | 0.67 MetalFX temporal | 0.67 spatial +SSR |
|---|---|---|---|---|---|
| Low | 7.39 | 8.35 | 4.74 | 7.36 | 5.13 |
| Medium | 9.47 | 11.21 | 5.81 | 8.48 | 6.54 |
| High | 9.41 | 11.30 | 5.72 | 8.41 | 6.56 |
| Ultra | 9.46 | 11.24 | 5.78 | 8.49 | 6.58 |

Metal memory rose from 402 to 461 MB with SSR at native resolution, and from
333 to 465 MB with temporal upscaling at 0.67 scale.

In this earlier run, requesting SSGI failed on Metal with a missing reflected
shader resource and disabled the pass for the session (issue #617). Those
failed runs are not used to judge SSGI cost.

## PBR fixture: SSGI after the Metal fix

GPU p95 in milliseconds, measured on the #618 fix.

| Tier | Native SSGI off | Native SSGI on | Native difference | 0.67 SSGI off | 0.67 SSGI on | 0.67 difference |
|---|---|---|---|---|---|---|
| Medium | 9.79 | 10.22 | +0.43 | 5.84 | 6.06 | +0.22 |
| High | 9.75 | 10.18 | +0.43 | 5.85 | 6.07 | +0.22 |
| Ultra | 9.75 | 10.14 | +0.39 | 5.97 | 6.08 | +0.11 |

Low was unchanged. Medium and above reported active GI with no fallback and
clean logs. Metal memory rose from 432 to 480 MB at native resolution and
from 347 to 369 MB at 0.67 scale. The small differences between tiers at 0.67
are within the variation expected between runs.

## Why SSR and MetalFX temporal remained opt-in at the time

SSR added about 2.84 ms to Medium GPU p95 at full resolution in the
presentation playground (5.08 to 7.92 ms), and 1.74 ms in the light PBR
fixture (9.47 to 11.21 ms). At 0.67 scale it added 0.73 ms on Medium. That is
a substantial part of the remaining frame budget, and a heavier scene would
leave less headroom.

MetalFX temporal upscaling was about 2.67 ms slower than spatial upscaling on
Medium at 0.67 scale (8.48 ms against 5.81 ms GPU p95) and uses considerably
more memory. Spatial upscaling remains the default when the frame is scaled.

## MetalFX temporal resolution and copies

Logging at the scaler on the M2 Pro, using the PBR fixture on Medium at 0.67
scale, confirmed the actual configuration. For all 30 logged frames, the
temporal scaler received 1715x965 colour (RGBA16Float), depth (Depth32Float)
and motion vectors (RGBA16Float), and wrote to a 2560x1440 output. The
scaler's configured input and output sizes matched these textures, and the
input content size was the full 1715x965. History reset only on the first
frame. The spatial scaler used the same input and output sizes. At native
resolution neither scaler runs.

Metal System Trace showed three temporal MetalFX compute passes per frame:
PreProcessing at about 0.66 to 0.70 ms, MidProcessing at about 1.27 to
1.28 ms, and PostProcessing at about 1.12 to 1.17 ms. Together they take
about 3.0 ms per frame. Spatial MetalFX (normalize, scale and sharpen) takes
about 0.75 ms per frame.

A standalone probe at the same resolutions allocated 175.9 MB for the
temporal scaler and 29.8 MB for the spatial scaler, so temporal MetalFX uses
about 176 MB. In a separate engine profile, Metal memory was 346.5 MB with
spatial upscaling and 478.6 MB with temporal upscaling, stable across frames.

No redundant history or colour copies were found around the temporal scaler.
The engine passes its existing colour, depth and motion textures directly to
MetalFX, and MetalFX writes directly into the presentation HDR texture, which
tone mapping then samples. Temporal upscaling skips the engine TAA colour
history pass, as intended. A small blit encoder appears around the temporal
pass, but its recorded GPU duration was about 0.0004 ms, far too short for a
full-screen colour copy. The scaler and its textures are created once and
reused while the resolution stays the same. The extra cost is in MetalFX's
own processing and history.

The engine still allocates its two TAA colour history textures (13.14 MiB
each at 1715x965) while temporal upscaling is active, even though the TAA
resolve is skipped. Those textures are also exposed as the resolved scene
colour and serve as previous lit colour when TAA runs, and the readiness
checks require them. Releasing them safely needs handling of resolution
changes and fallback from temporal to spatial upscaling, so that memory
saving is left as a separate change (issue #619).

## Consequences

Medium, High and Ultra gain nearby diffuse bounce by default on devices
without hardware ray tracing. The default should be rechecked on a heavier
scene, particularly for the combined cost of SSGI with other effects.
