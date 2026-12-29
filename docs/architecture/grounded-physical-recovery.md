# Grounded physical pose alignment (experimental, opt-in)

The C++ host may make **one** bounded motor attempt per already-fallen, settled, physically owned active articulation. This is a transition toward the **first frame** of a reviewed get-up clip, not an authored get-up generator. It does not compute a walking trajectory, choose a clip, or infer a skeleton. No game-module ABI, project resources, controller defaults, gravity, global contact slop, body transforms, or collision limits change.

1. The World host verifies actor, epoch through the active lease, activation, full region, active profile, live pose and presentation binding. Supply a nonlooping time-zero return clip on the same rig and a nearby candidate standing base. Support is ray-measured at the base and the standing capsule and peer space must be clear. The actor must also have actual supporting contact, and all current bodies must be quiet. Sampling respects the actual actor rotation and explicit body-to-joint offsets.
2. The input is a complete root-domain pose; the solver may publish only states obtained from the real rigid bodies. A goal with an infeasible hinge swing/twist, mismatched anchor, stale activation or incorrect node is rejected **before** any motor command. A small numerical exception applies only to the **observed** rest orientation used to initialize a command: if outside authored travel by at most 0.02 rad and at most the current target slew, the first valid orientation may be used. Its angular change spends the same slew budget. This never changes a body or legalizes an illegal clip.
3. The free-root solver only targets relative joint rotations. Drive torque, command rate and lead are bounded; the runtime checks current static support, physical readbacks, all-node pose error, movement and deadline. Missing support stops the motors. Expiry/refusal cannot restore the character or start a second attempt. Terminal unload/discard is a separate explicit host lifecycle operation.
4. The goal must pass the independent full-rig quiet window and consecutive pose matches. Truth is checked again for each node against the clip at the actual grounded candidate before the original lease transition. Unacknowledged capsule/presentation status stays reserved. Selecting a different clip or using the old permissive return API cannot force the handoff.

`vice_grounded_pose_alignment_tests` exercises a real two-body free apparatus, an unreachable common translation, and physical floor removal. `vice_grounded_pose_world_tests` runs a native world with a real loaded rig, shows the original return is blocked before the physical match, then verifies acknowledged playback and restored controller. These are neutral fixtures. A successful calibration object does not certify a particular character, room, direction of fall or authored clip.

## Optional loadable module path

A module which exports both `vice_enable_active_articulation_v1` and `vice_enable_grounded_articulation_alignment_v1` can opt into an additional, appended host table. The independent physical-spring marker is needed only for opt-in SI profile binding; it is not implied by requesting alignment. Prior cabin, base physical actor, and spring extents are unchanged.

During startup only, bind the actor's reviewed physical profile, then register one to four distinct return clip indices on that rig with `bind_puppet_return_catalog`. The host rejects unknown clips, duplicate indices, nonzero unused slots, duplicate catalog bindings and invalid policy bounds. No path or cooked asset is supplied by a running module. During a positive-time update, pass the live activation, candidate global position and registered **slot** to `align_puppet`. The game chooses the slot, and must abstain if no authored choice makes sense. The engine does not infer a safe pose from facing alone. A successful motor request pins only the **choice of clip and candidate**, not the root body. `observe_puppet_alignment` reads the observed state and largest all-joint errors. Once matched, `recover_puppet` for the very same global candidate executes the strict handoff. A new actor generation, stale token, post-reset call, unregistered choice or invocation from event/frame phases is rejected.

`vice_active_puppet_module_tests` loads authentic shared libraries with old and new extent markers. It runs positive and negative authored World cases for all three actor capability generations and checks that an invalid content target cannot take the actor out of physics.

### Optional clipped support for a planted actor

For a physical rig whose support bodies represent feet, a single collision witness can
jump between a heel and a toe on an otherwise flat, wide collider. A module may export
`vice_enable_active_articulation_v1` and `vice_enable_clipped_puppet_support_v1`,
bind its physical profile, then call `use_clipped_puppet_support(actor)` **during
startup**. This changes only that actor's balance measurement. Each supporting body's
horizontal center is clamped to the current clipped footprint, including partial
ledge contacts. Missing floor, triggers and steep surfaces provide no support. The
controller adds no force, pose override, floor proxy, or new recovery permission.
Older modules and unselected actors keep their existing behavior. No car, audio, or
earlier physical-actor ABI slot changes.

## Optional measured heading for a settled get-up

The default still compares against the fixed authored entry. A native consumer may predeclare an ordered triplet of distinct, reviewed physical parts (pelvis, left and right hip) in the one-shot alignment policy. It is meaningful only when the actor has a sufficiently separated horizontal hip baseline. This is not a general fit or an animation retarget: upright-axis heading is limited to 20 degrees and the pelvis to 25 cm of horizontal registration. Vertical position, each joint and the actual solver graph never move to satisfy the test.

A frame may be locked **once**, during a settled solver tick, only if its unchanged shape already matches **all** live physical links within the existing 7.5 cm / 15 degree tolerances. Subsequent confirmation uses that same frozen frame. Motor target rotations, support and obstruction handling, the full quiet window, whole-rig recheck, original capsule clearance and ownership verification still apply. The C++ completion call requires the same activation, clip and bound landmarks. No gameplay-module ABI change or automatic actor admission. Wrong/degenerate, fast, unsupported and incompatible poses continue to refuse; no universal get-up coverage is implied.

When a verified return changes heading, the last genuine render pose retains its captured heading, including undriven bones; the published new root and its rig parts are staged together. This is an orientation correction at handoff, not a character-controller rotation while ragdolled.
