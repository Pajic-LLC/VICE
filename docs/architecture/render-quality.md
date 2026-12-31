# Render quality tiers

The runtime owns a vendor-neutral graphics quality tier. The tier changes expensive lighting fidelity. It does not change simulation rules.

## Tiers

| Tier | Default use | Lighting |
| --- | --- | --- |
| Low | Explicit override | Cascaded shadows, screen-space occlusion, no ray lighting, no temporal antialiasing, no local reflection probes, screen-space reflections off by default. |
| Medium | Default without hardware ray tracing | Cascaded shadows, screen-space occlusion, temporal antialiasing, local probes, no ray scene builds. Screen-space reflections are on by default. |
| High | Default with hardware ray tracing | Automatic ray or cascade shadows, ray AO, ray diffuse GI, ray reflections. Screen-space occlusion remains the fallback when ray AO cannot run. Screen-space reflections are on by default and run when traced reflections are inactive. |
| Ultra | Explicit override | Same lighting features as high. Reserved for later fidelity work such as denser sampling. |

`automatic` resolves from `DeviceCapabilities::hardware_ray_tracing`.

## Overrides

`VICE_GAMEPLAY_QUALITY_TIER=automatic|low|medium|high|ultra` selects a tier for the standalone player and gameplay capture.

An explicit `VICE_GAMEPLAY_RENDER_PROFILE` keeps its review-profile path, but it does not bypass the hardware ray-tracing safety gate. Ray-traced review-profile work is disabled when hardware acceleration is unavailable unless the experimental software-RT opt-in is active.

On gameplay launches, explicit `high` and `ultra` quality requests are also resolved to `medium` when the device has no hardware ray tracing. This applies to manual tier overrides as well as `automatic`. Devices that expose a software ray-tracing path may opt in for development or benchmarking with `VICE_EXPERIMENTAL_SOFTWARE_RAY_TRACING=1`. The opt-in is ignored when the device does not report ray-tracing support. Automatic selection remains `medium` on software-only devices even with the opt-in; select `high` or `ultra` explicitly to exercise the experimental path.

The software-RT override is experimental and is not recommended for ordinary gameplay. It can materially reduce performance on devices without hardware acceleration.

Lighting reference captures that are not gameplay keep the historical full-fidelity defaults unless a quality tier is set.

`VICE_SCREEN_SPACE_REFLECTIONS` overrides the tier default (ADR 0055). The values `1`, `true` and `on` force screen-space reflections on, including on Low. Any other value, such as `0`, `false` or `off`, forces them off. Active ray-traced reflections still take precedence over the screen-space pass.

## Render scale and upscaling

High and ultra keep a 1.0 scene scale. Medium on devices without hardware ray tracing enables dynamic resolution from 0.67 to 1.0 and targets 60 fps. `VICE_RENDER_SCALE` accepts `dynamic` or a fixed scale in `(0, 1]`. `VICE_UPSCALER` accepts `automatic`, `none`, `bilinear`, `spatial`, or `temporal`.

The runtime upscaler interface is vendor-neutral. Automatic and quality-tier defaults keep the existing spatial path. `VICE_UPSCALER=temporal` opts into temporal upscaling. Apple devices then use MetalFX temporal scaling when it is available, then MetalFX spatial scaling, then bilinear upscaling. Other devices use bilinear upscaling. When a temporal scaler is active and the scene is scaled, the renderer skips engine TAA and lets the temporal resolve reconstruct the presentation image.

## Follow-up

Empty indirect meshlet draws remain until the renderer can skip them without a CPU readback.
