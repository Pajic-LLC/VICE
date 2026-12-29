# ADR 0046: Temporal upscaling

Status: Accepted

## Context

ADR 0043 added dynamic resolution and a vendor-neutral upscaler. Temporal requests resolved to the spatial path. Medium quality on devices without hardware ray tracing therefore paid for engine TAA at the scaled extent and then spatially enlarged that result. Spatial upscaling cannot reconstruct detail that was never shaded, and it does not replace a temporal resolve.

Apple Silicon can temporally upscale with MetalFX. Direct3D 12 and devices without a temporal backend still need the existing spatial or bilinear path.

The first temporal backend has not yet run on a GPU that reports MetalFX temporal support. Automatic selection and quality-tier defaults therefore stay on the existing spatial path.

## Decision

The vendor-neutral upscaler interface can create a temporal backend when one is available. Public headers still do not mention Metal, MetalFX, FSR, DLSS, or XeSS types.

Temporal upscaling is opt-in. `VICE_UPSCALER=temporal` requests the native temporal scaler. If that scaler cannot be created or configured, the existing spatial path is used. If spatial scaling is also unavailable, the renderer uses bilinear upscaling. Automatic, spatial, and bilinear requests keep the ADR 0043 behavior. Quality tiers do not select temporal upscaling by default.

Device decorators forward native temporal-scaler creation to the backend they wrap, matching the spatial forwarding added for instrumented devices. Instrumenting a device must not change which scaler a temporal request selects.

When the active upscaler is temporal and the scene extent is smaller than the presentation extent, the scene renderer jitters the projection, skips the engine TAA resolve, and feeds the temporal scaler scene color, depth, motion vectors, jitter, and a history-reset flag. Temporal history still advances on those frames so jitter keeps cycling, `history_valid` becomes true after the first committed frame, and reset does not stay set. Engine TAA still runs when the scene is presented at the output extent, and when the active upscaler is spatial or bilinear. Jitter is applied only when TAA or a temporal upscale will resolve it.

The Apple backend uses `MTLFXTemporalScaler` when the OS and device support it. The scaler consumes the engine `depth32_float` target, the existing RGBA16Float motion-vector target, and the current Halton jitter. Depth uses the engine's standard 0 to 1 range, so reversed depth stays off. Motion vectors remain in the engine UV convention of current-minus-previous. The Metal backend converts that convention to MetalFX pixel-space previous-minus-current vectors with negative width and height scales. Jitter offsets are the engine Halton pixel offsets in `[-0.5, 0.5]`. Input color, depth, and motion textures keep shader-read usage. The presentation HDR output keeps shader-write usage.

The temporal scaler enables MetalFX content-scale range. Scene targets still follow the active scaled extent, so a dynamic-resolution change still recreates the scaler. Synchronous initialization stays off to reduce that hitch. `jitteredMotionVectorsEnabled` is compiled only when the SDK declares it.

## Why this shape

Keeping temporal reconstruction behind the existing upscaler interface lets later FSR, DLSS, or XeSS backends share the same runtime policy. Leaving the default on spatial scaling avoids shipping an unmeasured temporal path. Skipping TAA when the temporal scaler is active avoids paying for two resolves. Falling back to spatial scaling keeps devices without a working temporal backend on the ADR 0043 path.

## Consequences

A scaled frame with `VICE_UPSCALER=temporal` reconstructs presentation resolution from jittered scene color instead of spatially enlarging a TAA result, when the device can create and configure the temporal scaler. Bloom still runs at the scene extent before upscaling, matching the current spatial path. Automatic and tier-default sessions keep spatial or bilinear upscaling and engine TAA.

MetalFX temporal support is queried per device. A Metal device that can spatially upscale may still lack temporal scaling. In that case a temporal request keeps the spatial path.

The current Halton sequence remains the engine's eight-sample TAA jitter. A longer sequence, a negative mip bias, or moving bloom after the temporal resolve could change image quality later.

## What could change this

The default can move to temporal after all of the following exist:

- A MetalFX temporal scaler is created, configured, and encoded on Apple Silicon hardware that reports temporal support.
- Scaled frames on that hardware show history advancing, cycling jitter, and a stable presentation image.
- GPU time or image quality is measured against the current spatial path plus engine TAA on that same hardware.
- Hosted CI stays green, including the macos-15 SDK build.

A measured temporal backend on Direct3D 12, a reactive mask for blended surfaces, or keeping scene targets at the presentation extent so dynamic resolution does not recreate the scaler could also change this decision.
