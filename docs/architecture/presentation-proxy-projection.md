# Ephemeral presentation-proxy projection

## Scope

This page describes the standalone registry baseline. The subsequent real native
host integration is described in [Native opt-in presentation proxy session](native-presentation-proxy-session.md); those previously outstanding runtime/ABI items are now implemented as a separate layer. Native GPU and game asset qualification remain open.


This generic runtime source lane is based on the reviewed VICE development
commit `55153195d4e5131e89c7f8927c7768152c91abe8`. It adds no asset,
world/save format, physics, rig topology, public module ABI tail, or actual
game-specific scene. The existing renderer call remains unchanged unless
a future reviewed host explicitly supplies a proxy registry. This is not a
native or visual qualification, stable engine pin, or a complete dynamic
entity system.

The intended first use is a small pre-authored presentation pool: hide/show
nonphysical costume/accessory props, pick up/drop through a game-owned
inventory, choose a reviewed alternate cooked mesh, and place a rigid
prop on a reviewed node of a currently sampled visual rig. For an existing
skinned garment, only show/hide the already cooked authored rig part;
do not retarget, replace its mesh, alter skin topology or attach another
skeleton at runtime.

## Actual renderer seam

`PresentationProxyRegistry` is separate from `world::World`. Admit one
nonzero, monotonically newer scene activation with an exact reviewed
catalogue (maximum 32 authored proxies, up to four alternate existing
cooked meshes and four authored rigid node targets per standalone proxy).
All admitted proxies begin hidden. A world entity's actual generation,
original mesh resource generation, region and presentation revision bind
the scope. Only an engine-owned cooked mesh catalogue check may qualify an
asset; the provided real catalogue adapter rejects runtime-generated and
empty meshes. A registered resource ID alone is not a cooked mesh.

Nonphysical standalone render meshes may receive a bounded free pose,
reviewed resource variant, or rigid-node projection. Existing authored
rig parts may receive visibility only; their original mesh, rig binding
and skinning path are unchanged. Character, vehicle, physical collision,
camera, light, probe, dependency, animation root, audio and physics-joint
entities are rejected as proxies. Explicit node target must match actual
root/rig identity; no guessed bone index or physical joint. Multiple
different proxy identities may reference the same reviewed visual node
with independently authored local offsets.

The optional `build_runtime_render_resident_scene(world, aspect, proxies,
activation, render_frame, catalogue, final_nodes)` overload calls the
actual current resident scene builder, and then the bounded projection
before downstream resource residency, skinning, virtual geometry or draw
planning. Hidden/unavailable entries are removed from the resident
mesh list; visible entries substitute only the admitted mesh and render
transform. The original `WorldSnapshot` remains untouched. The receipt
contains the actual resulting mesh-list inclusion, transform, resource
and attachment owner/node, not a GPU-completed draw or visible pixels.

This existing call chain is the intended integration point
(`runtime/src/scene.cpp` virtual-geometry wrapper invokes the current
builder, then skinning; `scene_legacy.inc` consumes the resident scene
for resource residency and subsequent rendering). Do not introduce a
second renderer mesh list, culling/shadow-only variant, or mutate the
World just to move or hide a cosmetic prop. Runtime callers not opting
in use the original path without any registry work.

## Custody and failure behavior

- An atomic batch checks all revision-bound proxy requests before
  changing any state. A duplicate target, stale revision, unknown
  resource, incompatible rig part or invalid region refuses the whole
  operation. A released pool slot returns to hidden authored state
  through an explicit hide command; it is not destroyed.
- Current projection is one monotonic render frame of this exact
  registry and activation. A new command, newer projection, clear,
  restore/revision drift, reused entity/resource generation, wrong
  registry or changed sampled pose invalidates the stale result.
  Applying a frame twice is rejected. No old receipt survives a failed
  application.
- Missing final visual node sample, wrong current rig/playback/frame,
  inactive/non-full region or unadmitted cooked replacement hides that
  proxy instead of showing an old or guessed pose. Malformed/stale
  opt-in scope or incompatible mesh list yields a diagnostic and no
  authored-visible fallback. A future runtime host must clear/re-admit
  its pool at scene lifecycle/revision boundaries before another
  interactive frame, and not present a pool on the stock path.
- Rigid placement uses the final engine-owned *root-space visual node*
  pose, not a physical-only or game-calculated skeletal pose. The reader
  must attest this same renderer frame, world presentation revision,
  actual root generation, rig/node and exact current playback. Final
  visual pose composition uses the existing VICE pose composition and
  actual root transform, preserving double-precision world origin.
  With no shared final-pose provider, rigid entries stay unavailable.
- The source does **not** establish pixel visibility, interaction
  geometry, physics collision, or item/gameplay ownership. Game
  applications still own accepted event receipts, exact item revision,
  equip slots, inventory and virtual transaction logic.

## Remaining combined runtime/SDK work (coordinate upstream)

1. Give the real runtime one registry owned by its approved local scene
   lifecycle, call its projection *before* skinning and draw planning on
   the actual local renderer route, and clear it on stop/restore/scene
   loss. Compose with the shared visual-joint lane so node sample and
   skinned/rigid parts all use the same final visual pose/time/revision.
   No new competing HostApi append-tail here.
2. After combined review, negotiate an append-only module capability
   for explicit reviewed pool admission, revisioned whole-batch
   requests, and actual mesh-list readback. Scope calls to an owned
   writable simulation callback; read results with current frame
   identity, no raw pointers or mutable renderer objects. Old modules
   and headless hosts should not enable game presentation by accident.
   Integrate attachment owner/node receipts into the real first-person
   self-visibility path, avoiding near accessory rendering into the
   camera and stale ghost shadows/reflections. Test GPU submission and
   before/after native pixel behavior separately.
3. Pre-authored proxy placements are ephemeral; their actual projected
   pose is NOT the authored `World::spatial_state` reported by
   existing `read_entity`. A future game pickup adapter must read the
   exact projected proxy pose/instance revision and verify current
   reach/LOS/actual presentation. Do not use the old authored hidden
   pool location or assert actual visibility from a logical item.
   Native visual/pickup evidence must come from the qualified engine
   route, not from a command or mesh-list appearance alone.
4. A physically simulated dropped prop or arbitrary new pickup needs
   a separately reviewed generic pooled entity acquisition/retirement
   and collision/resource authority contract. This lane does not
   create or destroy World entities. Likewise, a skinned clothing
   asset must be authored for its intended rig with a distinct unique
   rig part and full deformation validation; no runtime retargeting.
   Existing two ears can use separate rigid proxies with distinct
   approved node IDs or independently authored offsets to an actual
   shared node. Verify the current visual sampler and specific rig
   fit before enabling any actual asset.

## Verification

`tests/runtime_presentation_proxy_tests.cpp` exercises real World
identities, snapshots, restore, region/resource state and actual pose
composition against the generic projection, including byte-identical
serialized World before/after, atomic failure, stale handles/frame,
distinct accessories, missing visual sample and hidden/retired states.
The CMake test additionally calls the actual renderer collector overload.
Portable cloud proof: 13/13 direct actual World/pose/projection cases and
14/14 when linked with the real VICE `scene.cpp`, `render_streaming.cpp`,
`render_residency.cpp` and `visibility.cpp` collector functions (unused
device/rendering code dead-linked, never invoked). New code/tests compile
with strict warnings-as-errors; unchanged upstream World files retain
their normal warnings (existing compiler diagnostics are not altered).
This proves the actual resident mesh collection and receipt in a
GPU-independent synthetic scene. It does not execute GPU rendering;
this lane has no native pass, physical proxy test, private scene or
wearable approval.
