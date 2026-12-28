# Dynamic balance for opted-in articulated characters

The default VICE articulation is passive. A game-independent host can now author
`ragdoll::Profile::active_balance`. This policy commands the existing
bounded Jolt swing/twist joint motors on the **same leased, dynamic bodies**.
It does not pin a root, synthesize contact, teleport a body, infer anatomy from
skin weights, or implement damage.

Author support-part indices, root up/forward axes, motor torques/frequency/damping,
rest and brace poses, and two directional joint-space responses. An actual
completed physics step supplies the parts' measured mass, position and velocity.
Static non-trigger contact patches under the authored supporting parts provide
a support center. Projected COM and body tilt drive bounded changes to each
joint-space target; both hard twist limits and the swing cone are enforced.
A destabilized supported actor can brace and return to quiet balance.
Unsupported or sufficiently tipped assemblies release the motors and fall.
For a fallen assembly, quiet samples plus a fresh support witness on any
part must persist; momentarily slow airborne bodies do not qualify. A
`return_ready` suggestion cannot hand ownership back by itself: existing
ground, capsule, peer, current presentation and recovery-handoff checks remain
in force. Missing ticks, downgraded fidelity, unexpected motor mode and rejected
commands quarantine an active session rather than publishing invented frames.

## Scope and evidence

- Generic mode names and pose targets are not full-body step-planning, motion
  matching, or a stand-up animation. Footstep placement, sloped/moving-platform
  balance, collision-stimulus game authoring and locomotion-to-lease handoff
  remain separate. Other VICE consumers and all passive profiles are unchanged.
- The real Jolt fixture simulates two **unanchored** rectangular blocks on a
  platform, perturbations in both directions, loss of support, passive fall,
  and recovery on a lower floor. A passive negative control verifies zero
  drive impulse. Another real fixture checks World ownership and sampled
  weighted presentation all the way through guarded capsule return.
- A game needs a deliberately calibrated physical profile, valid current-pose
  anchors, compatible current VICE host, and actual native visual checks on
  its own characters. A passing calibration fixture is not a shipped NPC.
