# Optional visual local joint rotation offsets (ABI v1)
A game may supply a bounded, model-local secondary-motion rotation per named
rig node (for example flexible trim, soft ears, or an accessory joint). This
is **presentation only**. It is not a physics constraint, a new animation
clip, a root transform, a simulation state, a save component, or proof of a
rendered pixel. It must not be used as contact or authoritative physical pose.

A module explicitly exports `vice_enable_visual_joint_offsets_v1` to receive
the append-only two-callback tail: `set_visual_joint_offsets` and
`read_visual_rig_node`. Previous modules retain their old 712-byte ABI,
720-byte camera opt-in and 728-byte gamepad opt-in; offering this new 744-byte
tail alone does not offer either camera or gamepad. Clients use Context's
sized/nullable helpers and handle unavailable on older hosts. The host
accepts writes only in an opted-in focused positive-delta update callback,
never in start, event, frame or stop. Readback is available only during a
valid live callback when the presentation service has the actual matching
rig and world. The visual readback has `physical=0` and is a derived sample;
the existing physical/base rig-node query remains unchanged.

Each update starts a fresh ephemeral epoch. A missed submission on the next
update samples base pose, identical current submissions reuse the same
per-root visual revision, and stop/focus loss clears overlays. No persistent
or device state changes. Batches are atomic, at most 32 distinct nodes on
each of 64 simultaneously retained roots. Every delta is a finite near-unit
quaternion with a bounded 90-degree rotation; parent-local composition is
`base_local_rotation * delta`. Root nodes, a node with an authored physical
rig binding and its ancestors are never eligible. Valid rig, current live
entity/resource binding, full-region simulation fidelity, and bounded pose
are required. Any later topology mismatch fails closed to the shared base
sample, not cached visual data. Empty batch explicitly clears one root.

CPU renderer palette evaluation and rigid rig-part render-instance
transforms consume the same `sample_world_visual_pose` as the opt-in
visual-node readback. Base animation, physical pose, authored world rig-part
transforms, solver state and snapshots do not receive offsets. Full-fidelity
instances see an actor's pose-revision changes; unaffected skin instances
need not reevaluate. Any attachment system consuming the visual sample must
use the same render frame and compare both authoritative world
presentation revision *and* the root's `visual_rotation_revision` between
sample and mesh-list consumption. No stale, physical-only or independently
calculated rig-node fallback is valid for a claimed visual attachment.

The portable fixture checks actual World/snapshot behavior and the shared
pose source, actual dynamic host marker/update/focus negotiation, and CPU
skinning/rigid-instance projection on an original synthetic rig. It does
not exercise a native GPU render, a hardware input device, a private
character, or real accessory placement. Independent source review, native
qualification and game-authored model-specific axes/weights remain
separate gates.
