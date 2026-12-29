# Verified articulation: optional render transition

The default release displays the exact accepted animation immediately. A native host
can call `World::arm_articulated_render_return(root, activation)` during a live,
observed lease when its character will use the visual transition. This operation
does not accept a clip, change a timer, start alignment, relax a physical matching
tolerance, or request capsule restoration.

Only the ordinary, successful verified release can produce a transition. The
last published solver nodes and their matching base sample are retained, even if
no render frame happened during verification. The renderer reconstructs this
sample in the accepted root space, blends toward the advancing one-shot
animation in local joint space, and recomposes the hierarchy. Over 0.2 seconds
of playback at the accepted rate, the quintic weight goes from zero to one.
Weighted skins and rigid attachments see the same result. Gameplay, ordinary
animation readback, the solver and snapshots never see the rendered residual.

The transient state is bounded to eight incoming/active returns per World. Repeat
use requires a fresh active lease and token. An incompatible or interrupted
playback, teleport, rotation, attachment, topology/fidelity change, new lease,
restore, or quarantine cannot reapply an old pose. The feature does not repair
misfit colliders, generate a get-up clip, or guarantee that a fall can recover.