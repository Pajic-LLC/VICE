# Render quality tiers

The runtime owns a vendor-neutral graphics quality tier. The tier changes expensive lighting fidelity. It does not change simulation rules.

## Tiers

| Tier | Default use | Lighting |
| --- | --- | --- |
| Low | Explicit override | Cascaded shadows, no ray lighting, no temporal antialiasing, no local reflection probes. |
| Medium | Default without hardware ray tracing | Cascaded shadows, temporal antialiasing, local probes, no ray scene builds. |
| High | Default with hardware ray tracing | Automatic ray or cascade shadows, ray AO, ray diffuse GI, ray reflections. |
| Ultra | Explicit override | Same lighting features as high. Reserved for later fidelity work such as denser sampling. |

`automatic` resolves from `DeviceCapabilities::hardware_ray_tracing`.

## Overrides

`VICE_GAMEPLAY_QUALITY_TIER=automatic|low|medium|high|ultra` selects a tier for the standalone player and gameplay capture.

An explicit `VICE_GAMEPLAY_RENDER_PROFILE` keeps the existing review-profile path and does not apply automatic tier selection.

Lighting reference captures that are not gameplay keep the historical full-fidelity defaults unless a quality tier is set.

## Follow-up

MetalFX, dynamic resolution scaling, and a multi-frame constant-buffer allocator are separate work. Empty indirect meshlet draws remain until the renderer can skip them without a CPU readback.
