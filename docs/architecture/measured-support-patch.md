# Measured support contact patch

`rigid_body::Domain::body_contact_patch` is an opt-in narrow-phase query: it asks
Jolt for the contacting shape faces and clips them to the actual overlapping
patch at the selected tolerance. A narrow ledge supplies its contact area only,
not the full footprint of a shoe, body, or box. A curved/degenerate contact
may legitimately be a single point. Use the appropriate static/dynamic, trigger,
participant, separation and surface-normal policies for your domain. The existing
`body_contacts` retains its prior single representative per collision hit.

The independent `support::ContactFootprint` helper collects a conservative XZ
support polygon (16 directional extrema of supplied measured points, no invented
extent). `evaluate` returns both the distance vector beyond that hull and the
horizontal vector from the area centroid. No points or a nonfinite query returns
no observation. This geometry does not claim a stable balance target, center of
pressure or correct joint policy, and it is not used automatically by any game
or motor. A resting actor may have a preferred COM well away from midfoot.

Native fixture: freely simulated box above full platform vs a narrow ledge.
The prior contact query reports one deepest point; the opt-in query reported four
actual face intersections on both fixtures. The planted central sample is inside
the first but approximately 10 cm beyond the ledge. Excluding/removing the target
returns no patch. Neutral polygon tests include point/line support, duplicates,
input order, nonfinite samples and an offset triangle.
