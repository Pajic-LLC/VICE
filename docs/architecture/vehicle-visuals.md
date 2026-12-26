# Authored vehicle visual projection SDK

The optional header `vice/runtime/vehicle_visuals.hpp` projects reviewed render-only children from actual vehicle telemetry. A game supplies a distinct instance carrier and explicit child identities/bases, role, wheel slot and rest suspension, and existing physical radius, steering and travel. Never derive these values from another car or a sample.

Use the canonical outgoing carrier → child relationship and the existing public
Vehicle render part or Steering column **relation** payload. A child's entity
component is not a relation payload. Unconfigured, unknown, physics-bearing
or ambiguously owned children are not projected. The adapter validates all
pages (up to 256 children, 64 per existing SDK page), unique identities,
payload schemas, revision consistency and exclusive owner before admission.
Multiple authored material pieces may share a wheel/caliper slot; steering
pieces use their explicit local axis, signed ratio and maximum angle.

The adapter reads solved wheel telemetry only, projects each fixed part,
suspension displacement, steering and signed observed chassis-speed roll.
It never owns the vehicle solver. Tire slip and per-wheel roll are not exposed
by this ABI; the signed chassis estimate is not exact wheel contact dynamics.
The optional module callback may run before physics, so rendering can lag by
one fixed tick. Native vehicle appearance and controller feel require separate
consumer verification. Typed lamp projection has its own render-snapshot
ownership; do not add those emitters to this follower.

Call `Follower::bind` after scene roles validate and `update` on the existing
writable 120-Hz update, one instance per admitted carrier. Preserve the
existing solver, listener, camera and input ownership. Do not use engine
defaults or a historical game's child IDs. A failed setter attempts best-effort
rollback and disables that follower; the host API has no multi-entity
transaction. Header-only; no new ABI or deployment asset format.
