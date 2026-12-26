# Explicit shared vehicle instance registry

The common gameplay SDK now has a bounded, header-only selection helper. It does not cook a model, fabricate physics, assign light entities or introduce a new module ABI. Engines and game pins must be reconciled and tested before adoption. Until a game's exact profile list is verified, preserve its existing tested single-vehicle behavior.

## Authoring contract

Each registered instance has a stable vehicle asset identifier and independently verified source/cooked/typed-scene digests, a unique carrier entity, and metric entry, seat, exit and cabin-eye anchors. The importer verifies the authoritative physics carrier's +Z forward basis independently of mesh pivots. A driving-avatar rig digest, exact seated clip and pose receipt are separate proofs: a pose that fits one model is not assumed to fit another. Multiple instances may share one asset revision but must have distinct carrier and lamp entity IDs. Verify the actual scene hash, body/wheel/collision ownership, materials and textures during authoring. The registry is a structural guard, not a mechanism for authenticating source receipts itself.

A stage may explicitly authorize one existing shared listener-relative radio program; its exact output identity is shared intentionally, not copied to each vehicle. It is usable only when the actual character attachment identifies a registered live carrier and the receiver readback succeeds. A silent car is not an on-foot personal-audio route. For per-vehicle physical receivers use a separately reviewed adapter, not an invented ID.

Lamp bindings carry a distinct exact per-car emitter inventory and typed provenance. One caller owns the typed state for each instance (either existing external game wrapper or explicitly selected registry driver). Existing VehicleLampDriver validates authored mode and controls brake/reverse without clobbering current headlamp mode. Keep the existing headlamp-toggle mapping in its one verified owner. Do not make marker/visual evidence a substitute for actual emitter, brake, reverse and headlight tests.

## Runtime selection

Read the real actor and attachment, not a cached selected car. Unknown or inactive attachments grant no driver/camera/radio authority. On foot, select the nearest eligible loaded same-region dynamic vehicle by actual rotated entry anchor; require both entry and seat reach and explicit vehicle speed bound. Stable IDs break equal-distance ties. On a physical Y edge re-read and require the same actor, region, attachment and chosen candidate: a stale or changed target cancels, never redirects to a different car. The host's attach/detach and physics solvers remain authoritative. Verify returned attachment against the requested carrier before choosing vehicle input, cabin camera, pose and radio. Contradictory host transitions never grant driver access; clear only after real recovery. Preserve normal jump, combat and radio modal ownership.

## Qualification

The public tests use synthetic SDK callbacks and intentionally generic IDs. They cover duplicate/missing provenance, borrowed source-text lifetime, deterministic nearest selection and speed/region/body filters, stale selection, unknown attachment, one intentionally shared program and exact typed lamp queries. Each consuming game additionally needs exact native tests with each authored vehicle: accessible approach and one Y entry/exit, seated pose/roof/controls, correct camera/radio and actual independent brake/head/reverse lights. Asset authoring and native proof are separate; do not advertise a particular car until qualified.
