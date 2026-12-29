# ADR 0046: Temporal upscaling

Status: Accepted

## Context

ADR 0043 added dynamic resolution and a vendor-neutral upscaler. Temporal requests resolved to the spatial path. Medium quality on devices without hardware ray tracing therefore paid for engine TAA at the scaled extent and then spatially enlarged that result. Spatial upscaling cannot reconstruct detail that was never shaded, and it does not replace a temporal resolve.

Apple Silicon can temporally upscale with MetalFX. Direct3D 12 and devices without a temporal backend still need the existing spatial or bilinear path.

## Decision

The vendor-neutral upscaler interface now creates a temporal backend when one is available. Public headers still do not mention Metal, MetalFX, FSR, DLSS, or XeSS types.

A temporal request, and an automatic request, prefer the native temporal scaler. If that scaler cannot be created, the existing spatial path is used. If spatial scaling is also unavailable, the renderer uses bilinear upscaling. Explicit spatial and bilinear requests are unchanged.

Device decorators forward native temporal-scaler creation to the backend they wrap, matching the spatial forwarding added for instrumented devices. Instrumenting a device must not change which scaler a temporal or automatic request selects.

When the active upscaler is temporal and the scene extent is smaller than the presentation extent, the scene renderer jitters the projection, skips the engine TAA resolve, and feeds the temporal scaler scene color, depth, motion vectors, jitter, and a history-reset flag. Engine TAA still runs when the scene is presented at the output extent, and when the active upscaler is spatial or bilinear.

Medium quality requests temporal upscaling. High quality keeps a 1.0 scale and engine TAA unless an override lowers the scene scale. `VICE_UPSCALER` still overrides the tier default.

The Apple backend uses `MTLFXTemporalScaler` when the OS and device support it. The scaler consumes the engine depth target, the existing motion-vector target, and the current Halton jitter. Motion vectors remain in the engine UV convention. The Metal backend converts that convention to the scaler's pixel-space previous-minus-current vectors.

## Why this shape

Keeping temporal reconstruction behind the existing upscaler interface lets later FSR, DLSS, or XeSS backends share the same runtime policy. Skipping TAA when the temporal scaler is active avoids paying for two resolves. Falling back to spatial scaling keeps devices without a temporal backend on the ADR 0043 path.

## Consequences

A scaled medium-tier frame reconstructs presentation resolution from jittered scene color instead of spatially enlarging a TAA result. Bloom still runs at the scene extent before upscaling, matching the current spatial path. Reference captures that do not apply a quality tier keep native scene resolution and engine TAA.

MetalFX temporal support is queried per device. A Metal device that can spatially upscale may still lack temporal scaling. In that case the renderer keeps the spatial path.

The current Halton sequence remains the engine's eight-sample TAA jitter. A longer sequence, a negative mip bias, or moving bloom after the temporal resolve could change image quality later.

On OS versions that cannot declare jittered motion vectors, the Metal temporal scaler receives the engine's jittered motion as-is. macOS 27 and later tell MetalFX that those vectors include jitter.

## What could change this

A measured temporal backend on Direct3D 12, a reactive mask for blended surfaces, or a decision to reconstruct at native resolution even when the scene scale is 1.0 could change the default resolve path.
