# Opt-in GPU skin deformation proof

This is an experimental, test-only dispatch path, not a new player default.
The normal CPU limits, cache, drawable population, authored fidelity, motion,
and ray-tracing paths are unchanged. A cold frame cannot reuse a previous
palette that doesn't exist. Camera visibility alone cannot determine which
characters contribute to shadow or ray passes.

The kernel accepts the same validated immutable 44-byte bind vertices,
48-byte eight-influence skin weights, and column-major four-column matrices
as the reference path. All nonzero weights participate. Normals use the
inverse transpose of the **blended** basis, with the same weighted-joint
fallback at singularity and strongest-joint fallback when normals cancel.
UV and color bits are copied unmodified. Outputs are posed vertices and a
per-vertex validity word; invalid output must never be submitted as geometry.
The wrapper encodes into the caller's existing command list. The regression
reads back both streams to compare against the CPU reference. That wait and
readback are **not** a proposed per-frame implementation.

Native coverage includes a partially filled threadgroup, all eight weights,
a single full weight, shear/nonuniform scale, singular and cancelling normals,
immutable vertex attributes, and rejection of an invalid joint and aliased
input/output. This does not establish a frame-rate gain, general equivalence
at floating-point singularity thresholds, or full scene integration.

## Gates before integration

1. Upload validated bind/weight buffers once per immutable mesh and upload
   only the palette for a dirty pose. Key the reuse and source topology by
   rig/mesh identity, bind revision, pose and time/blend, articulation
   revision/activation, and restore epoch. No fabricated poses.
2. Allocate per-in-flight current/previous output with monotonic submission
   leases. Keep last presented geometry stable and rotate only after success.
   Reset history to the actual current pose at discontinuities; retain deformed
   rigid attachments separately. Do not overwrite storage referenced by an
   older draw or a live BLAS.
3. Feed the same completed vertex stream to the color, shadow, depth, motion
   and ray-geometry paths. Bind indices, topology and BLAS geometry identity
   remain stable under a pose update. Prove explicit compute-to-vertex and
   compute-to-acceleration-build synchronization on Metal and D3D12.
4. Build conservative per-pose bounds without per-frame GPU-to-CPU readback,
   validated against all deformed vertices. A candidate is a conservative
   union of the transformed per-joint influence boxes accounting for weight
   normalization tolerance and arithmetic error. Invalid/uncertain bounds
   must not cull geometry.
5. Keep validation and capability fallbacks explicit; test missing/invalid
   buffers, unsupported pipelines, device loss, resizing and generation
   transitions. Run complete native scenes (cold, moving, held and restored)
   at equal content and resolution, measure compute, uploads, GPU memory and
   total frame time. No modification of the existing CPU budget is implied.

### Geometry stream consumer contract (experimental, not scene activation)

A mesh has a bounded set of output slots. CPU encoding must reserve a slot against the actual completed submission of the same queue, not a frame number. A changing pose gets new geometry and keeps its last geometry until *both* current and previous reads retire. Cold starts and history resets use current as previous. A repeated pose uses one buffer for both without a redundant dispatch. Exhaustion rejects admission without stalling or overwriting in-flight storage. The caller must keep the owner and all its buffers alive through their final GPU use, and keep palettes, constants and any scratch storage alive and unmodified for their own submissions. The lease is not a multi-queue fence, an entity registry, or a GPU resource allocator.

A separately submitted reader must reserve an earlier published receipt *before* encoding and publish its own submission. The receipt authenticates both storage generations, so an old receipt cannot pin the new occupant of a recycled slot. Cancel only before submission or after an unequivocal submission rejection. No game uses this path by default.

The native fixture encodes three changing poses, two actual raster draws per pose (current and previous), and, when supported, an actual inline ray query on the same current stream. Both BLAS and TLAS are refit in place after the initial frame, and the TLAS custom instance ID remains unchanged. The fixture queues all three poses before a single final readback wait. It checks current center coverage 1,0,1; previous coverage 1,1,0; ray hit/miss/hit; and validity of every vertex. A non-RT device exercises the raster section but does not qualify ray support.

This is a bounded lifetime and transport proof. Remaining production work includes engine-wide mesh/instance lifetime integration, invalid deformation handling before geometry consumption, genuine full-world cache/motion and ray consumers, equal-content timing, and supported-backend validation. No current CPU skin budget or game asset changes.
