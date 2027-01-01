# ADR 0064: Physical Lunar Sphere, Meeus Ephemeris, and Distant Celestial Geometry

- **Status:** Accepted
- **Date:** 2026-12-31

## Context

The engine sky drew the Moon as a smooth angular mask with no maria, earthshine or physically oriented surface. Its position also came from a low-precision lunar orbit, which put the Moon about 21 degrees away from its actual position on 1992 April 12. A more credible Moon must have a single astronomical state for position, distance, angular size, phase, orientation, illumination and visible surface.

The Sun must follow the same geometry rule. A flat angular mask is convenient, but it hides the fact that both bodies are spherical objects at finite distances.

## Decision

1. **Single lunar ephemeris.** `astronomy.cpp` evaluates the Moon with the periodic terms of Meeus, *Astronomical Algorithms* (2nd ed.), tables 47.A and 47.B, including additive terms. The same evaluation provides geocentric position, topocentric observer-relative direction and range, distance-derived angular radius, synodic phase, illumination and optical libration. The observer's geocentric position is subtracted from the lunar and solar position vectors before projection into the local tangent frame. The geocentric lunar direction remains available for phase/reference calculations, while the rendered Moon direction and apparent size use the topocentric range. The Sun's apparent radius is likewise derived from its ephemeris distance. The previous low-precision lunar orbit is removed.

2. **Actual distant sphere, not a planar disc.** HLSL and Metal intersect each camera ray with a sphere whose normalized radius is one and whose centre is placed at
   `direction / sin(apparent_angular_radius)`. This preserves the ephemeris-derived apparent radius and is the exact ray/sphere solution in observer-relative coordinates. The hit point yields the true spherical surface normal. A derivative-width edge coverage term antialiases the limb; it does not replace the geometric intersection. There is no quad, flat card, tangent-plane surface reconstruction or tessellated sphere.

3. **Lunar albedo.** High-relative-albedo highlands (1.15) and dark maria (0.62) are generated in both sky shaders. Named maria and Tycho use procedural selenographic regions based on NASA Lunar Reconnaissance Orbiter and Clementine imagery, which is public domain. The outlines remain an approximation, not a high-resolution elevation/albedo dataset.

4. **Topocentric geometry.** The Moon's geocentric equatorial position is converted to a kilometre-space vector. The observer position is formed from Earth radius, observer latitude, local sidereal angle and camera altitude; subtracting it yields the topocentric Moon vector. The local east/up/south direction and observer-to-Moon range come from that vector. The Sun receives the same observer subtraction (its parallax is much smaller). Phase illumination uses geocentric Sun/Moon directions, while visible positions and angular radii use topocentric ranges. The frame exposes both ranges and geocentric directions for validation and future world-space body placement.

5. **Orientation.** The lunar north pole follows Cassini's laws: ecliptic longitude of the ascending node plus 90 degrees and ecliptic latitude 90 degrees minus 1.54242 degrees. The pole and Moon are transformed into the observer's local frame with observer latitude and local sidereal time. Lunar east (Mare Crisium) appears toward celestial west. The terminator is computed from the true spherical normal and the Sun direction.

6. **Optical libration.** Meeus chapter 53 gives the selenographic longitude and latitude of the sub-Earth point. The selenographic basis places that point at the centre of the visible hemisphere. The much smaller physical libration is omitted.

7. **Photometry.** Direct sunlight uses Lommel-Seeliger scattering, `2 mu0 / (mu0 + mu)`, so the full Moon stays nearly uniformly bright toward the limb. An opposition surge multiplies the result near zero phase angle. Earthshine is strongest near new Moon and replaces the former overly bright constant dark-side term.

8. **Physical solar photosphere.** The visible Sun uses the same distant ray/sphere intersection with its ephemeris-derived apparent angular radius. A simple wavelength-integrated limb-darkening curve makes the photosphere brighter near the centre and dimmer near the limb. The atmospheric single/multiple-scattering source and directional shadow light continue to use the same astronomical Sun direction; they are not separate decorative lights.

9. **Performance and LOD.** These bodies are sub-degree sources at normal planetary-surface viewpoints. The far-field path therefore uses analytic ray/sphere intersections rather than submitting a high-poly sphere: the shader rejects rays outside a narrow angular bound, and only pixels in the visible body footprint evaluate the surface shading. This avoids mesh vertices, draw calls, new render targets and geometry residency. Procedural surface features must remain band-limited to their projected pixel footprint. If an observer approaches the Moon closely enough that terrain parallax and surface detail become visible, the near-field representation must transition to the engine's planetary-body/terrain streaming and screen-space LOD path. That close-range lunar terrain hookup is a separate remaining task; this ADR does not claim it is already present.

10. **Debug output.** The `sun` and `moon` objects in the environment debug JSON, used by `vice runtime env`, `vice runtime env-eval` and MCP environment tools, expose observer-to-body distance and apparent angular radius. The `moon` object also adds `libration_lon_deg`, `libration_lat_deg`, `bright_limb_pa_deg`, `axis_pa_deg` and `earthshine_factor`.

## GPU and CPU Cost

- No new draw call, mesh upload, texture, render target or staging copy is introduced. The constant buffer adds one float4 carrying physical Moon/Sun ranges and radii.
- The ray/sphere intersection is evaluated only for rays in the body’s angular footprint plus a one-pixel antialias margin.
- Moon surface shading is evaluated only on the Moon’s covered pixels. Solar limb shading is evaluated only on the Sun’s covered pixels.
- The CPU evaluates the lunar periodic terms and topocentric vector transforms once per celestial frame.

These are structural cost expectations, not a substitute for a native M2 Pro GPU capture. CI shader compilation and the existing native sky render test must pass before the change is promoted.

## Tests

- `vice_runtime_moon_disc_tests`: rendered Moon RA/Dec against Meeus on 1992 April 12 and NASA JPL Horizons on 2026 December 29, within 0.1 degree; geocentric references, topocentric parallax and range, apparent angular sizes, phase, libration, position angles, location-dependent orientation, earthshine and debug JSON.
- `vice_runtime_moon_disc_render_tests`: narrow-field HDR renders of waxing and waning crescents in Miami and Berlin, checking that the lit side faces the Sun.
- HLSL and Metal sky shader compilation validates parity of the distant sphere path. Native visual comparison and GPU timing remain required; no performance number is claimed here.

## Sources

- Meeus, J. (1998), *Astronomical Algorithms*, 2nd edition, chapters 47, 48 and 53.
- NASA JPL Horizons system, geocentric lunar ephemeris, used as an independent test reference.
- NASA Lunar Reconnaissance Orbiter and Clementine lunar imagery (public domain), used only as a visual reference for procedural maria and highlands.
