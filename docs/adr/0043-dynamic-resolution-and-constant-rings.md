# ADR 0043: Dynamic resolution, spatial upscaling, and constant-buffer rings

Status: Accepted

## Context

ADR 0041 added asynchronous submission and quality tiers, but the scene renderer still waited for the previous swapchain frame before rewriting shared constant buffers. Medium-tier devices without hardware ray tracing also rendered the full scene resolution even when frame time missed 60 Hz.

Apple Silicon can spatially upscale with MetalFX. Direct3D 12 and devices without MetalFX still need a vendor-neutral path.

## Decision

The renderer owns a vendor-neutral dynamic-resolution controller and upscaler interface. Public headers do not mention Metal, MetalFX, FSR, DLSS, or XeSS types.

Medium quality on devices without hardware ray tracing enables dynamic resolution between 0.67 and 1.0, targeting 16.67 ms. High quality keeps a 1.0 scale. `VICE_RENDER_SCALE` and `VICE_UPSCALER` override those defaults for deterministic tests and profiling.

The Apple backend uses `MTLFXSpatialScaler` when the OS and device support it. Every other path uses a bilinear upsample. Temporal upscaling is accepted as a requested kind and currently resolves to the spatial path. Device decorators forward native spatial-scaler creation to the backend they wrap. Instrumenting a device must not change which scaler an automatic request selects.

Scene targets follow the active scaled extent. Scale changes are hysteretic, so the renderer does not recreate those targets every frame. When the scene extent differs from the presentation extent, the upscaler writes a presentation HDR target before tone mapping.

Per-frame uniform buffers use a three-slot ring indexed by `frame_index % 3`. The scene renderer waits only for the slot it is about to reuse.

## Why this shape

A vendor-neutral controller keeps later FSR, DLSS, or XeSS backends behind the same runtime policy. Ring-buffered constants let CPU encoding overlap earlier GPU frames without rewriting buffers those frames still read.

## Consequences

Reference captures that do not apply a quality tier keep native scene resolution. Gameplay medium-tier sessions may change internal resolution while the window stays native.

The current temporal path is spatial-only. A later temporal backend can consume depth, motion, and jitter through the existing upscale frame without changing the controller.

## What could change this

A measured temporal upscaler, a GPU-driven compact draw path, or a different in-flight frame count could change the ring size or the default medium-tier scale bounds.
