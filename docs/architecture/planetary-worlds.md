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
Tides, precession, triaxial shapes, multi-body gravity, orbital mechanics and
body-to-world streaming remain separate increments.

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

This is a CPU mesh builder and deterministic LOD selector. It does not yet
schedule jobs, upload GPU resources, own resident parent/child tiles, decode
height pages, or implement virtual-texture residency. The selector's skirts
are the current transition seam; neighbour balancing and terrain source
metadata remain required before production planetary coverage.

LOD selection uses projected geometric error (screen-space error), camera FOV,
render resolution and distance to the tile. Split/merge thresholds have
hysteresis. The later streamer must request children asynchronously, keep a
resident parent until all required children are ready, and never expose an
uncovered hole. Terrain data, conventional textures and virtual-texture tiles
all count against explicit residency budgets.

Collision is a separate near-field product. Only local, admitted collision
patches enter the rigid-body simulation; far terrain is visual-only. World
entities retain their existing global positions and the near-field solver
must never receive a planet-scale triangle mesh.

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

1. Deterministic World-clock astronomy and the initial visual Sun/Moon/stars.
2. Explicit project-authored observer/body settings and persistence.
3. Planetary body frames, reference shape and point-mass gravity query (implemented).
4. Cube-sphere terrain cooker, hierarchical LOD and bounded asynchronous streamer.
5. Near-field collision patch admission and region handoff.
6. Full atmospheric transport, planet occlusion and space-scale rendering.

A later phase does not silently float an engine dependency or bypass native
consumer validation. Game projects pin an exact validated VICE revision.
