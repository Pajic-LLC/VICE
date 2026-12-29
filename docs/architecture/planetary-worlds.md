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
astronomy 1735732800 25.86 -80.28 6371000 8500 86164.0905 23.439291 280.46061837 86164.0905 23.439291 280.46061837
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

## Planet body contract

A future `PlanetaryBodyDesc` must be stable authored data with:

- persistent body identity and an inertial/global centre position
- a spherical or ellipsoidal reference shape and mean/equatorial radii
- spin-axis orientation, rotation period, and prime-meridian epoch
- optional atmosphere profile, ground datum, and gravitational parameter
- terrain source identity and bounded geometric/texture residency budgets

A body's rotation defines a body-fixed frame. Geodetic latitude/longitude/height
are converted to a body-fixed surface frame, then to the engine's global frame.
World entities retain their existing persistent IDs and global positions;
body attachment is an explicit relationship, not an alternate transform store.

The first body should be spherical with a documented Earth-like preset. More
complex ellipsoids, tides, precession, multi-body gravity and orbital mechanics
must be separate increments with independent validation.

## Spherical terrain and LOD

Planetary terrain must use a cube-sphere or equivalently seam-managed hierarchy,
not a single giant mesh or a flat map projected around the camera. The proposed
tile identity is `(body_id, face, level, x, y)`. Adjacent faces and parent/child
tiles need deterministic edge coordinates and matching height sampling.

LOD selection uses projected geometric error (screen-space error), camera FOV,
render resolution and distance to the tile. Split/merge thresholds have
hysteresis. The streamer requests children asynchronously, keeps a resident
parent until all required children are ready, and never exposes an uncovered
hole. Terrain data, conventional textures and virtual-texture tiles all count
against explicit residency budgets.

Collision is a separate near-field product. Only local, admitted collision
patches enter the rigid-body simulation; far terrain is visual-only. Entering or
leaving a high-fidelity region uses the existing World region ownership and
handoff contracts. Planet-scale triangle meshes must never be handed to the
near-field solver.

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
3. Planetary body frames, reference shape and gravity contracts.
4. Cube-sphere terrain cooker, hierarchical LOD and bounded asynchronous streamer.
5. Near-field collision patch admission and region handoff.
6. Full atmospheric transport, planet occlusion and space-scale rendering.

A later phase does not silently float an engine dependency or bypass native
consumer validation. Game projects pin an exact validated VICE revision.
