# Planetary worlds and continuous space

VICE's spatial authority remains double-precision `GlobalPosition` in metres.
Simulation and rendering consume region-local coordinates, and rendering
subtracts the camera origin before converting to float. A planet system must
extend this contract; it must not introduce a second world-position authority.

## Celestial time and observer

The World clock is the only simulation-time source. Astronomical calculations
consume its integer ticks plus an explicit UTC Unix epoch. Observer latitude
and longitude are authored in the optional astronomy line in a `.viceproj`
manifest and validated by the project loader:

```
astronomy <epoch_unix_seconds> <latitude_degrees> <longitude_degrees> [planetary_radius_m scale_height_m]
```

The first optional pair sets reference radius and atmospheric scale height. The
second optional triple sets signed sidereal rotation period, axial tilt, and the
body-fixed prime meridian at J2000. Omit them to use Earth-reference defaults.
Hosts may also supply `RuntimeAstronomySettings` directly when launching
Runtime. The host machine's wall clock, time zone, IP address, and current
geolocation are never sampled.

For example, a South Florida project can author:

```
astronomy 1735732800 25.86 -80.28 6371000 8500 86164.0905 23.439291 280.46061837
```

This makes the simulation epoch 2025-01-01 12:00:00 UTC at an observer near
Hialeah, with an Earth-sized reference body, an 8.5 km atmospheric scale height,
Earth's sidereal rotation, 23.439291-degree axial tilt and J2000 prime-meridian
orientation; World ticks advance from that instant.

The first Runtime implementation derives a low-precision Sun and Moon
ephemeris, lunar illumination and angular radius, local sidereal rotation, and
a deterministic procedural star field. The observer frame supports a configured
spin period, axial tilt and prime meridian, but the current solar orbital path
and lunar satellite elements remain Earth-oriented approximations; this is not
yet an ephemeris for arbitrary real Solar System planets. It is a visual system,
not a navigation or flight-planning ephemeris. Authored directional lighting remains
authoritative. An authored HDR global environment remains authoritative for
the sky background and suppresses automatic Moon/star overlays.

## Planet body frames and reference shape

The first body-coordinate contract is implemented in
`vice/world/planetary_body.hpp` and `planetary_body.cpp`:

- `PlanetaryBodyDesc` carries a stable body ID, double-precision global
  centre, oblate reference radii, equatorial-axis orientation, prime-meridian
  angle and epoch, signed sidereal rotation period, and gravitational
  parameter.
- `PlanetaryBodyPose` evaluates deterministic body-to-global and inverse
  rotations at an explicitly supplied Unix simulation time. Positive periods
  mean prograde/eastward spin; negative periods mean retrograde spin.
- Geodetic latitude/longitude/height convert to and from the oblate
  body-fixed surface frame, then to the engine's double-precision
  `GlobalPosition`. The body-local axes are +Y north, +X at the prime
  meridian, and +Z west; positive east longitude grows toward -Z.
- Global surface normals are computed from the ellipsoid normal and transformed
  through the body pose.
- A point-mass Newtonian gravity query returns acceleration in m/s² from the
  global centre and configured gravitational parameter.

The API keeps body transforms separate from entity identity and does not
replace `GlobalPosition`. It is not yet wired into entity attachment, the
rigid-body solver, or the renderer. Gravity is point-mass only (no J2 or
terrain mass distribution); oblate geometry does not imply an oblate gravity
field. The current contract admits oblate or spherical reference bodies.
Tides, precession, triaxial shapes, multi-body gravity and body-to-world
streaming remain separate increments.

## Elliptic orbital propagation

`vice/world/planetary_orbit.hpp` provides deterministic two-body propagation
from osculating elliptic elements: semi-major axis, eccentricity, inclination,
ascending node, argument of periapsis and mean anomaly at an explicit epoch.
It returns parent-relative position and velocity in metres and metres per
second. Callers can supply an explicit Unix timestamp or a `WorldClock` plus
the simulation's Unix epoch; no host wall clock is sampled.

The inertial reference pole is +Y, and a zero-inclination prograde orbit moves
from +X toward -Z. The propagator is deliberately a Kepler two-body solver:
it does not model N-body perturbations, precession, non-spherical gravity,
atmospheric drag, thrust or time-varying orbital elements. Hosts compose
parent-relative states into the global ephemeris and remain responsible for
source element accuracy. It is a simulation building block, not a flight
navigation ephemeris.

`vice/world/planetary_system.hpp` composes these parent-relative states into a
hierarchy of roots, planets, moons and other elliptic children. Every child
inherits the parent's global position and velocity, then adds its evaluated
relative orbit; body spin is independently evaluated from each body's own
rotation epoch and period. Evaluation accepts arbitrary input order, detects
duplicate IDs, missing parents, incomplete orbit definitions and cycles, and
returns body descriptors with global centres and poses in input order.
A root uses its authored global centre as a fixed inertial anchor; multiple
independent roots are supported. The system evaluator is suitable for a
deterministic visual/gameplay solar-system approximation, but is not an
N-body barycentric integrator.

## Spherical terrain and LOD

The first cube-sphere tile foundation is implemented in
`vice/world/planetary_terrain.hpp` and `planetary_terrain.cpp`:

- Six consistently oriented cube faces map to normalized body-fixed sphere
  directions. Shared face edges evaluate the same cube-space rays.
- A tile ID is `(body PersistentId, face, level, x, y)`, with validated
  integer coordinates and a bounded hierarchy depth.
- The tile builder samples a shared geodetic elevation callback, generates
  double-precision ellipsoid/height vertices, terrain-aware finite-difference
  normals, indexed triangles and radial skirts. Skirts hide mixed-level edge
  cracks. Vertex count and input heights are bounded.
- The selector uses projected geometric error, camera FOV, viewport height,
  nearest tile distance, a maximum depth, a per-face tile budget, horizon
  visibility and split/merge hysteresis. The source's conservative level-zero
  geometric error is an explicit setting, not silently guessed.

The asynchronous runtime cache is implemented in
`vice/runtime/planetary_terrain_streaming.hpp`:

- Tile build callbacks run through the existing `jobs::Scheduler` worker lane.
- Parent tiles are requested before descendants. If a requested child is not
  resident, the renderer-facing draw list returns its nearest resident parent.
- When a sibling is missing, an ancestor is chosen for that entire subtree;
  resident children beneath that fallback are suppressed, avoiding overlap.
- Completed meshes wait for resident capacity. Individual tile size,
  outstanding task count, completed pending bytes, tracked entries, resident
  bytes and per-pump publication count are bounded.
- Eviction is LRU among tiles not needed by the active fallback draw set.
  Parent fallback remains resident until the replacements can be admitted.

This is a CPU-side cache and draw selection contract, not a GPU uploader or
renderer integration. The caller supplies a thread-safe source builder and
must keep the `jobs::Scheduler` alive longer than the streamer. A transition
requires enough headroom for the old parent and replacement children to
coexist until the visible child set is ready.

Near-field collision admission is implemented in
`vice/world/planetary_collision.hpp`. Resident terrain tiles can be converted
to conservative bounds and collision-only memory/triangle estimates. Radial
skirts are excluded from the collision surface prefix. The nearest patches are
selected under distance, patch-count, triangle-count and byte budgets. This is
an admission plan only: the physics backend still needs to cook/submit
region-local static collision and retain the source tile residency. The Jolt
rigid-body solver is not modified by this increment.



## Atmosphere and space boundary

The current altitude transition uses spherical horizon geometry and an
exponential reference density. The next atmospheric increment should use
camera-to-receiver ray integration with wavelength-dependent Rayleigh and Mie
scattering, ground/planet occlusion, and consistent solar visibility. The
existing per-pixel approximation is a transition baseline, not a physically
complete atmosphere.

Space rendering must keep depth precision and culling independent of planetary
terrain LOD. Bodies are rendered by angular size at great distance, while the
near planetary limb comes from the streamed terrain/body surface. Stars use an
inertial/equatorial reference so their directions remain fixed as the observer
rotates; the current procedural star field is a temporary visual catalogue.
Solar and lunar discs must use the same ephemeris as directional lighting.

## Required validation before promotion

- deterministic replay: identical World clock and astronomy settings produce
  identical solar/lunar directions and star transform
- location checks across equator, mid-latitudes and poles; UTC date boundaries
- lunar new/full/quarter phase and distance-dependent angular size
- horizon dip and planetary occlusion at sea level, aircraft altitude and orbit
- cube-face seams, child/parent edge agreement, LOD hysteresis and fallback
- hard memory-budget enforcement while tiles are requested, decoded, uploaded
  and evicted
- macOS ARM64 and Windows x64 native render captures, with actual measurements

## Delivery sequence

1. Deterministic World-clock astronomy and the initial visual Sun/Moon/stars (implemented).
2. Explicit project-authored observer/body settings and persistence (implemented).
3. Planetary body frames, reference shape and point-mass gravity query (implemented).
4. Deterministic elliptic two-body orbit propagation from WorldClock or explicit simulation time (implemented).
5. Cube-sphere CPU tile generation, screen-space-error LOD and bounded asynchronous CPU cache (implemented).
6. Near-field collision patch selection and conservative budgets (implemented as an admission plan only); Jolt static-body submission and region handoff remain.
7. GPU tile upload/render integration, full atmospheric transport, planet occlusion and space-scale rendering.

A later phase does not silently float an engine dependency or bypass native
consumer validation. Game projects pin an exact validated VICE revision.
