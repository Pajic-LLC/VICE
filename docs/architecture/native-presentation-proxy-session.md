# Native opt-in presentation proxy session
The earlier projection registry is now connected to the real local runtime
scene collector. The generic standalone registry remains independently
usable. The local host owns one optional session per loaded scene.

A module explicitly exports `vice_enable_presentation_proxies_v1`. The
append-only ABI supplies `admit_presentation_proxies`,
`apply_presentation_proxies`, and `read_presentation_proxy` at extent 768.
Existing ABI extents 712 (legacy), 720 (camera), 728 (controller), and 744
(visual joints) remain exact. The host never offers intervening callbacks
unless separately requested by the module. The bounded context helpers also
fail unavailable on older/smaller hosts.

## Authored pool and lifecycle
Before module start, native runtime freezes an exact bounded pool whose
explicit authored schema and enabled boolean tag already exist in the
actual World. It records entity generation, mesh identity/resource
generation, rig-part identity and tag/schema. A tag written during module
start cannot enroll an entity. The actual tag/schema and topology remain
checked on each live admission/use, readback and collection; revoked or
replaced entries fail the opted-in route closed, with no stock-visible
fallback. The normal scene collector remains unchanged for non-opted-in
modules. One session activation, startup admission, atomic revisioned
commands in allowed writable callbacks, and current render-list projection
before residency/skinning/draw are required. Stop clears the session;
restore/topology revision invalidates stale scope.

Only pre-authored nonphysical mesh instances pass the stock registry
checks, or explicitly authored existing rig parts with *visibility only*.
Alternate mesh IDs supplied by a module at admission must be valid,
non-generated existing cooked catalogue meshes. This is a bounded immutable
per-admission allowlist, not separately authored per-item alternative
authorization. The game-specific scene binding must pin the exact intended
mesh IDs and actual rigid-node bindings and calibrated local offsets. No
runtime creation/physical collision or arbitrary post-admission replacement
is available. Invalid node/mesh/inactive region hides or fails closed as
appropriate rather than reusing stale visuals.

## Readback and evidence
The receipt attests the actual resident mesh-list result, original
authoritative presentation revision, current root visual pose revision
where relevant, and matching per-instance command revision, render frame
and world ticks. It is not a GPU-completed draw, pixel visibility, physically
simulated dropped collision or gameplay ownership. For
`authored_rig_part==1`, the position is the pre-skinning list transform,
not final cloth vertex position. The consumer may observe the previous
render tick; it must await a matching current command revision and recent
actual render-list receipt, and separately establish fresh world reach and
LOS from the projected location rather than a pool's authored position.
First-person local self-visibility recognizes actual projected attachment
owner/node without changing the World. No pose or frame fallback is
permitted for missing current samples.

The real CPU World/System/collector fixture covers authored freeze,
startup forged-tag rejection, post-admission revocation with no fallback,
atomic visibility/free-pose/rigid-node requests, previously cooked skinned
rig part visibility, and actual World snapshot byte identity. Portable
registry/actual collector fixture also checks stale visual-joint revision.
The previous gamepad boundary test now checks exact 727/728 and optional
larger ABI sizes. Native rendering, hardware input, actual game-world
authoring and wearable mesh fit are separate qualification gates.
