# Render quality tiers

The runtime owns a vendor-neutral graphics quality tier. The tier changes expensive lighting fidelity. It does not change simulation rules.

## Tiers

| Tier | Default use | Lighting |
| --- | --- | --- |
| Low | Explicit override | Cascaded shadows, screen-space occlusion, no ray lighting, no temporal antialiasing, no local reflection probes. |
| Medium | Default without hardware ray tracing | Cascaded shadows, screen-space occlusion, temporal antialiasing, local probes, no ray scene builds. |
| High | Default with hardware ray tracing | Automatic ray or cascade shadows, ray AO, ray diffuse GI, ray reflections. Screen-space occlusion remains the fallback when ray AO cannot run. |
| Ultra | Explicit override | Same lighting features as high. Reserved for later fidelity work such as denser sampling. |

`automatic` resolves from `DeviceCapabilities::hardware_ray_tracing`.

## Overrides

`VICE_GAMEPLAY_QUALITY_TIER=automatic|low|medium|high|ultra` selects a tier for the standalone player and gameplay capture.

An explicit `VICE_GAMEPLAY_RENDER_PROFILE` keeps the existing review-profile path and does not apply automatic tier selection.

Lighting reference captures that are not gameplay keep the historical full-fidelity defaults unless a quality tier is set.

## Render scale and upscaling

High and ultra keep a 1.0 scene scale. Medium on devices without hardware ray tracing enables dynamic resolution from 0.67 to 1.0 and targets 60 fps. `VICE_RENDER_SCALE` accepts `dynamic` or a fixed scale in `(0, 1]`. `VICE_UPSCALER` accepts `automatic`, `none`, `bilinear`, `spatial`, or `temporal`.

The runtime upscaler interface is vendor-neutral. Automatic and quality-tier defaults keep the existing spatial path. `VICE_UPSCALER=temporal` opts into temporal upscaling. Apple devices then use MetalFX temporal scaling when it is available, then MetalFX spatial scaling, then bilinear upscaling. Other devices use bilinear upscaling. When a temporal scaler is active and the scene is scaled, the renderer skips engine TAA and lets the temporal resolve reconstruct the presentation image.

## Follow-up

Empty indirect meshlet draws remain until the renderer can skip them without a CPU readback.
