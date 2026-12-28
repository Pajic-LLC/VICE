# ADR 0041: Asynchronous submission and graphics quality tiers

Status: Accepted

## Context

Metal and Direct3D 12 previously completed every submission before `submit` returned. That kept resource lifetimes simple, but it serialized CPU and GPU work on every command list. Apple Silicon M1 and M2 also report Metal ray tracing through a software path, while the default gameplay renderer enabled ray shadows, ray AO, ray diffuse GI, ray reflections, and per-frame acceleration-structure updates.

The public submission API already treated the returned submission value as the lifetime boundary. Higher-level code was already required to wait when it needed finished GPU results.

## Decision

Both backends now queue submissions asynchronously and keep up to three frames in flight. Command lists and their retained argument buffers stay alive until the matching submission completes. Texture uploads and explicit readbacks remain synchronous because those public calls promise finished CPU-visible results.

`DeviceCapabilities` reports `hardware_ray_tracing` separately from `ray_tracing`. The runtime uses that flag to choose a default quality tier. Hardware ray tracing selects the high tier. Devices without hardware ray tracing select the medium cascaded tier. Explicit quality-tier overrides remain available. Existing review profiles still win when the caller sets them explicitly.

Metal store actions use DontCare for attachments that are neither sampled, stored, nor copied. Sampled scene, depth, and shadow targets still store.

## Why this shape

Asynchronous submission matches the existing public contract and lets later CPU work overlap GPU execution. Separating hardware ray tracing from software ray tracing keeps capability reporting vendor-neutral. Quality tiers live in the runtime so games can scale expensive lighting without putting platform names in public APIs.

## Consequences

The scene renderer waits for the previous swapchain frame at the start of the next frame instead of at the end of the current frame. Offscreen capture still waits before readback. Shared constant buffers remain single-buffered, so a later frames-in-flight constant allocator can increase overlap further.

The forward pass still rebuilds camera depth after the depth prepass. Independently compiled forward pipelines are not required to reproduce prepass depth bit-for-bit, and later temporal passes sample the stored depth.

MetalFX and dynamic resolution scaling are deferred. Empty meshlet batches still issue indirect draws because the CPU does not know the GPU instance count without a readback.

## What could change this

A later constant-buffer ring, a GPU-driven compact draw path, or a measured temporal upscaler could change the frame scheduler or the default tier contents. Hardware ray-tracing detection should change if a backend gains a new software or hardware path.
