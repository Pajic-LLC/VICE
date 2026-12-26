# Optional measured-chassis chase orbit

VICE's existing standard third-person camera already follows the authoritative
carrier entity when seated. The original camera remains the default for every
consumer; its shoulder view, fixed radius/rise, input ownership, first-person
eye and legacy collision behavior do not change.

Consumers may opt in per exact carrier with a measured visual `VehicleOrbitBounds`
(local min/max before the carrier transform and scale). For the shared vehicle
registry, set its optional `Profile::third_person_orbit` from an independently
verified complete model envelope, in the same chassis basis as seat and cabin
anchors. Do not use the character capsule, driver seat, collision primitive or
unverified file/name guess as a substitute for exterior geometry. Consumers set
`CameraController::configure_vehicle_orbit(actual_carrier, bounds)` when that
explicit profile is selected, and clear it when not selected. Other carrier
identities retain the legacy path.

The frame follows the transformed geometric center, with no driver shoulder
offset and a slightly elevated rear home pitch. The shared camera uses a sphere
enclosing the scaled authored chassis box to derive a distance from the narrower
applied/target vertical lens cone; standard, wide and close modes stay distinct.
In a steady unobstructed landscape view the entire box fits within that cone
for every orbit yaw. Retaining the original smoothed tracking allows temporary
lag during fast chassis movement. The collision arm can retract near obstacles,
so complete framing is not promised inside a confined space.

Right-stick response, angle sign, quiet recentring delay/rate, rear look and
modal ownership retain existing behavior. Only the optional vehicle home pitch
and framing change. Three collision rays originate at the actual smoothed
chassis boom center and exclude the exact carrier; extension remains damped,
while obstacles retract the arm immediately. A collision too close for a usable
eye position rejects the unsafe pose. A carrier/region change resets
the opted-in tracking pivot; exiting returns to the on-foot path. The existing
first-person authored cabin-eye and local view path remain independent.

The profile provides no physics, model import, seat, input mapping or platform
API changes. Portable host-callback tests prove the geometry, complete framing
in clear space, collision contraction/extension, original controls, carrier
isolation and legacy parity. Native camera feel and visual validation remain
consumer-specific.
