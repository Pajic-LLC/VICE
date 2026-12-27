# Explicit game-module active articulation

The optional v1 extension is negotiated only by a native project module exporting
`vice_enable_active_articulation_v1` on a host with authored physics. The module loader
checks marker presence, not its return value. It does not confer code signing, change other
capabilities or enable a single entity by itself. Existing HostApi offsets/extents are unchanged.

1. During module startup, call `Context::bind_puppet(actor, profile)` for an exact persistent
   actor and cooked rig. Provide 2–16 topologically ordered, independently reviewed collider/COM
   offsets, constraint frames and limits, motor bounds, explicitly supporting parts, model axes
   and a return clip. The host checks the real actor capsule, rig, node count and clip catalog.
   Boxes use half extents XYZ. Sphere uses radius X (Y,Z=0). Capsule uses half-cylinder height X,
   radius Y (Z=0). Dimensions are in metres, local rotations are unit XYZW. Each link frame is
   in its corresponding body COM; body-to-node transforms go from that body's COM to the rig
   joint. In this version shape mass derives from native geometry/default material. Do not
   synthesize mass from a clothing surface or guess shapes from skin weights. Up to 16 actors
   may register per module lifetime. Binding never transfers motion ownership.
2. Call `begin_puppet(actor)` in a positive-delta update only when the game's normal motion
   owner intends to relinquish it. The engine independently checks the exact live character,
   full fidelity, calibrated visible node transforms and pivot agreement, stationary grounding,
   peer clearance, and exclusive actor/region leases; it allocates all native IDs. A failed
   admission must not replace an actor with a visual approximation. Read `observe_puppet`
   after begin for the owning activation, current solver tick and physical phase. Camera/event,
   zero-delta, stop or out-of-callback writes are not accepted.
3. When the controller reports `return_ready`, pass its actual activation and a candidate
   global capsule base to `recover_puppet`. Do not treat 'ready' as restoration. At the
   **solver's actual supported root**, before destroying any graph, the engine compares all
   admitted solved nodes with the first sample of the exact bound recovery clip. Every node
   must match within 7.5 cm / 15 degrees, all positions and rotations must be finite, and
   ordinary support, capsule-overlap and peer clearance must still pass. A fallen actor with
   only a standing idle clip stays physical. An artist can register an appropriate get-up clip
   whose first pose is genuinely reachable. This API does not generate such a clip, plan
   footfalls, steer the character to it, or switch hard to it just because somebody requested
   it. If the native handoff needs its existing presentation verification, repeat the *same*
   candidate with the *same* activation on a subsequent update. Accept only `success`; the
   host restores the ordinary capsule, publishes the correct return clip, and releases the
   graph only through the existing World/Presentation ownership machinery.

A binding is scoped to the exact World, native physics object and nonreusable reset epoch,
entity generation and rig. It cannot recover another owner, be replayed after reset or
adapt an unrelated model. This v1 is a trusted game-module capability with validated inputs,
not a sandbox for untrusted native plugins. There is no arbitrary impulse or damage API.

`vice_active_puppet_module_tests` loads an actual shared library, binds a neutral weighted
two-link model, invokes Jolt and publishes solved World poses. The matching clip restores
the capsule, a deliberately mismatched clip does not, and stale generation/activation and
wrong callback phases fail closed. No production character, get-up animation, game, GPU
capture or platform not actually tested is implied.

## Optional physically dimensioned drives

A module exporting *both* the active-articulation extension and
`vice_enable_articulation_physical_springs_v1` may register an explicit
`PuppetPhysicalSprings` record alongside the unchanged base profile in the same startup call.
The nonempty bit mask indexes physical links, not skeleton nodes or body IDs.
Only the selected entries may carry nonzero data. Stiffness and damping have SI angular spring units;
the per-link torque limits and joint angular stops still apply. The source uses the same
physical stiffness/damping scaled by the existing brace-strength factor while bracing.
The addition does not change the previously released cabin callbacks or the v1 puppet profile/table.
An older host or a module without the extra opt-in does not silently register a substituted drive.
