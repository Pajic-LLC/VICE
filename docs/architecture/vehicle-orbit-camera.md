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
In a settled unobstructed landscape view the entire box fits within that cone
for every orbit yaw. The opted-in translational pivot now uses the fresh
chassis observation every fixed simulation update. Absolute world-position
smoothing made the prior aim and obstruction queries trail with road speed
(approximately 3.33 m at 30 m/s with a 120 Hz update and 115 ms time constant).
Only the angular orbit, lens and arm recovery retain intentional damping. The
host still executes ordinary module updates before the subsequent physics tick;
this is not a new render-time interpolation/zero-frame-latency claim. The
collision arm can retract near obstacles, so complete framing is not promised
inside a confined space.

Right-stick response, angle sign, quiet recentring delay/rate, rear look and
modal ownership retain existing behavior. Only the optional vehicle home pitch
and framing/tracking change. Three collision rays originate at the fresh
chassis boom center and exclude the exact carrier; extension remains damped,
while obstacles retract the arm immediately. A collision too close for a usable
eye position rejects the unsafe pose. A carrier/region change resets
the opted-in tracking pivot; exiting returns to the on-foot path. The existing
first-person authored cabin-eye and local view path remain independent.

The profile provides no physics, model import, seat, input mapping or platform
API changes. Portable host-callback tests prove the geometry, complete framing
in clear space, collision contraction/extension, original controls, carrier
isolation and legacy parity. Moving trajectories exercise 30, 60, 120 Hz and
mixed update intervals, hard acceleration, turns, brakes, reversing, manual
look and real callback ray origins; they check the actual fresh chassis aim
and boom (not a simulated replacement camera). Native camera feel and visual validation remain
consumer-specific.
