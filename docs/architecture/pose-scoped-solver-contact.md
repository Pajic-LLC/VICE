# Optional pose-scoped solver contact

Use a rig-bound, pose-sampled projection when a normal animated character needs a
physical interaction with an already admitted articulated character. This is not a
damage, balance or recovery system. It never requests a fall, applies an impulse,
or identifies a particular target by native body ID.

The content host binds a bounded slot to an authored actor and cooked rig, exact
clip name/index/duration, time interval, two node indices and a between-node
fraction. A content cooker must verify that the contact representative remains
inside the actual deformed mesh throughout that interval. Supply the minimum
true surface clearance: the cube's corner must fit, not just its side. The
simulation does not infer a decorative mesh's physical volume or certify the
cooker measurement. Unknown/unsupported clips remain unbound.

At the first authored tick the game may request that slot for one admitted
target actor. Every subsequent request must advance **both** playback and the
fixed 120 Hz solver by one tick. The host evaluates the two actual clip samples
in the attacker's current rigid pose; there are no module-supplied endpoints,
force vectors, body handles or reaction flags. The nonlooping clip must play
at normal speed and unblended. This initial version is deliberately limited to
a grounded, unmounted stationary attacker and an active target in the same
full-fidelity region. Missing support, alignment/recovery, actor replacement,
clip changes, erased links or an incompatible pose refuse contact.

Immediately before the Jolt solve, the host rechecks the world, playback,
physical target activation and attachment. The tiny kinematic is visible only
to that target's exact live dynamic body generations, never to scenery, peers,
queries or walking capsules. Immediately after the solve the projection is
destroyed. Renewal is optional; never carries across an interrupted step.
Cancel on input/focus loss or withdrawal of a game action. Mount/dismount also
cancels, including within one fixed tick. A one-step receipt reports only
whether a Jolt manifold existed; a lack of contact cannot produce a reaction.

Neutral native tests cover a selected body and nearby bystander, same-public-ID
replacement, empty/duplicate allowlists, query invisibility and retirement.
Physical outcomes and performance must be qualified separately per authored
game rig; there is no implicit enablement on any existing character.


## Module ABI (explicit opt-in)

Export both `vice_enable_active_articulation_v1` and
`vice_enable_module_clip_contact_v1`. Other markers, including the vehicle
audio/cabin slots and the spring/alignment/support extensions, are independent.
Module initialization may bind content profiles; only a positive-delta update
may request or cancel one. The target must be a puppet **registered and active
in this module**, and the attacking actor and profile must still belong to the
bound World, simulation epoch and entity generation. The game receives no
solver body ID, force or reaction command. Loss of window focus clears pending
requests even if game code does not; reacquiring focus cannot resume an attack
mid-clip. Stopping the module (including failed startup) forgets the profiles.
A missing marker, older host, other callback phase, stale binding or disabled
authored physics cannot silently substitute a hit.
