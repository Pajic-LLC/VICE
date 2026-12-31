# ADR 0047: Screen-space diffuse GI for non-ray-traced quality tiers

Status: Accepted. The default and override behavior are updated by
ADR 0053.

## Context

ADR 0041 selects Medium on devices without hardware ray tracing. The
existing medium path combines procedural sky irradiance, local probes, and
screen-space ambient occlusion. It has no nearby diffuse bounce, so a bright
wall, colored vehicle, or illuminated interior cannot contribute convincing
fill light to nearby opaque surfaces.

The renderer already produces camera depth, motion vectors, previous-frame
lit scene color, and a GPU PBR irradiance binding. The screen-space
reflection pass also establishes a backend-neutral compute pattern for
Metal and Direct3D 12, including screen clipping, perspective-correct
marching, crossing refinement, and thickness rejection.

Running the ray-traced GI path in software is not an acceptable default for
M1 and M2 Apple GPUs. A deferred G-buffer would also change the current
forward PBR contract.

## Decision

Add a separate screen-space diffuse GI compute path for devices without
hardware ray tracing. It remains opt-in through
\`VICE_SCREEN_SPACE_DIFFUSE_GI=1\` or
\`RuntimeRenderDiagnostics::screen_space_diffuse_gi\`. It is off by default.

The trace pass emits a half-resolution irradiance history for Medium. It
uses cosine-weighted hemisphere directions, reuses the SSR-style depth
march and hit refinement, rejects intersections outside the screen and
behind excessive depth thickness, and samples the previous lit scene color
at the hit coordinate reprojected by the current motion vector. A ray
that misses, leaves the screen, or cannot read previous lit radiance
contributes the sky irradiance for its direction, divided by PI, so a
partially hit hemisphere is not brighter than the full average. Every
traced pixel therefore reports a complete cosine-weighted estimate. Current
receiver history is also reprojected with motion vectors. Previous depth
and relative depth tolerances reject disocclusions, while motion magnitude
reduces history reuse.

A second compute pass resolves the trace history to full resolution for the
existing GPU PBR GI texture. It uses a 2 by 2 depth-aware bilateral filter.
When a surface guide is available it also weights by normal agreement. On
tiers without a guide, it uses depth edges alone and avoids extra normal
reconstruction work in the upsample. The alpha channel represents confidence
on the existing 0 to 18 scale expected by GPU PBR. Unavailable history or a low-confidence sample contributes no
screen-space radiance, so the existing sky IBL and local-probe
contribution remains available.

The quality budgets are derived from \`RuntimeVisualQualitySettings\`:

- Low: disabled.
- Medium: two rays, 32 march steps, half-resolution tracing, 20 metre
  maximum trace distance.
- High: four rays, 56 steps, full-resolution tracing, 32 metre maximum
  trace distance.
- Ultra: eight rays, 80 steps, full-resolution tracing, 48 metre maximum
  trace distance.

History weight and depth tolerance also tighten by tier. The pass uses only
opaque camera depth. Transparent surfaces and geometry outside the current
screen cannot contribute a reliable hit.

Per-frame constants use the existing frame-buffered uniform ring. The pass
checks that the active slot matches the frame index and writes the active
slot on every dispatch after the scene renderer has waited for that slot.
Quality setters only store settings. The slot check uses the scene frame
index that selected and waited for the upload slot, not the temporal
history frame index, and a mismatch skips the pass for that frame instead
of failing it. Resize, camera cuts, invalid temporal history, and skipped
frames invalidate the GI history. When a temporal upscaler replaces the
TAA resolve, the lit color history is not written, so the pass treats the
previous lit color as stale and invalidates history until TAA writes it
again.

If the pass fails to initialize, allocate, or dispatch while opted in, the
runtime logs one warning, disables screen-space diffuse GI for the rest of
the session, and falls back to sky and probe lighting. The frame is never
failed by this pass.

Known limitation: the previous lit color is the TAA-resolved history on
the unjittered pixel grid, while motion-vector reprojection lands on the
previous jittered position, so the sampled hit color can be offset by up
to one jitter step, the same as screen-space reflections.

The implementation uses HLSL for Direct3D 12 and a corresponding Metal
compute source. No game-specific materials, maps, or content are added to
the runtime.

## Rejected alternatives

Software ray tracing would spend too much of the M1 and M2 frame budget and
does not meet the medium-tier target.

A deferred G-buffer would change the forward renderer's material and
lighting contract.

Using only previous-frame color without motion reprojection and depth
rejection would create stale color trails at moving objects and
disocclusions.

Replacing probes and sky IBL with the screen-space result would create dark
edges, missing first-frame illumination, and screen-boundary artifacts.

## Consequences

The target budget is 1 to 2 ms at the scaled Medium render resolution on an
M2 Pro with 16 GB. This is a design target, not a measured result. The path
is opt-in until a native M2 qualification run confirms image stability,
history behavior, and GPU cost.

The path adds a half-resolution history pair, a half-resolution depth
guide, a full-resolution radiance target, and two compute dispatches. The
depth-aware resolve prevents most cross-surface bleeding at depth edges.
When a normal guide exists, its normal weighting improves separation
between surfaces of similar depth.

This is a screen-space first-bounce approximation. It cannot see off-screen
emitters, transparent geometry absent from opaque depth, or hidden surfaces.
The first frame and invalid history retain the existing environment and
probe lighting. Motion and disocclusion rejection favor stability over
reusing every possible history sample.

## What could change this

The feature can become a Medium default only after a real M2 Pro 16 GB
qualification pass demonstrates the 1 to 2 ms target at the intended scaled
resolution, stable camera cuts and disocclusions, plausible color bleeding
in a representative outdoor and indoor scene, and no regression in the
existing IBL/probe fallback.

A hierarchical depth march, better receiver-normal history, or a separate
transparency-aware depth source could improve quality after the first
hardware qualification.
