# ADR 0064: Physical Lunar Disc and Meeus Lunar Ephemeris

- **Status:** Accepted
- **Date:** 2026-12-31

## Context

The engine sky drew the Moon as a smooth Lambert sphere without maria, earthshine or a physically oriented surface. Its position also came from a low-precision lunar orbit, which put the Moon about 21 degrees away from its actual position on 1992 April 12. The Moon is a real object in the engine's space simulation, so its position and appearance must both follow the simulation clock and the observer's location.

## Decision

1. **Single lunar ephemeris.** `astronomy.cpp` now evaluates the Moon with all periodic terms of Meeus, *Astronomical Algorithms* (2nd ed.), tables 47.A and 47.B, including the additive terms. The same evaluation provides the rendered direction, distance and angular radius, synodic phase, illumination and optical libration. The previous lunar orbit calculation is removed. The Sun keeps its existing ephemeris. Illumination remains half of one minus the cosine of the angle between the Sun and Moon, and the synodic phase remains the difference between their ecliptic longitudes.
2. **Procedural albedo.** High relative-albedo highlands (1.15) and dark maria (0.62) are generated in the HLSL and Metal sky shaders. The maria (Oceanus Procellarum, Imbrium, Serenitatis, Tranquillitatis, Crisium, Fecunditatis, Nectaris, Nubium, Humorum, Frigoris, Vaporum, Smythii and Marginis) are smooth ellipses at their real selenographic coordinates, with Tycho as a bright highland region. The distribution follows NASA Lunar Reconnaissance Orbiter and Clementine lunar imagery, which is public domain. No image data is embedded; the outlines are a procedural approximation.
3. **Orientation.** The lunar north pole follows Cassini's laws: ecliptic longitude of the ascending node plus 90 degrees and ecliptic latitude 90 degrees minus 1.54242 degrees. Both pole and Moon are transformed into the observer's local frame with the observer's latitude and local sidereal time, so the same Moon appears tilted differently in Miami, Europe and the southern hemisphere. Lunar east (Mare Crisium) appears toward celestial west. The terminator is where the sphere's surface normal is perpendicular to the real 3D direction of the Sun. The bright-limb and axis position angles are measured from the north celestial pole toward east.
4. **Optical libration.** Meeus chapter 53 gives the selenographic longitude and latitude of the sub-Earth point. The selenographic basis uploaded to the GPU places that point at the centre of the disc. The much smaller physical libration is omitted.
5. **Photometry.** Direct sunlight uses Lommel-Seeliger scattering, `2 mu0 / (mu0 + mu)`, so the full Moon stays nearly uniformly bright out to the limb. An opposition surge multiplies the result near zero phase angle, normalized to 1 at exact full Moon. The direct term is calibrated to 0.0514 so that the integrated full-Moon disc radiance matches the previous disc. The existing phase factor `0.35 + 0.65 * illumination` is retained. The Moon's direct and ambient lighting, moonlit clouds, lunar halo and bloom are unchanged and continue to use the existing moonlight calculation.
6. **Earthshine.** The dark side receives light reflected from Earth. The earthshine factor is the illuminated fraction of Earth as seen from the Moon, one minus the Moon's illuminated fraction. It is strongest near new Moon. At its peak the earthshine is about 1/1000 of the sunlit full-Moon surface brightness. It replaces the previous constant dark-side term, which was much brighter.
7. **Debug output.** The `moon` object in the environment debug JSON, used by `vice runtime env`, `vice runtime env-eval` and the MCP environment tools, adds `libration_lon_deg`, `libration_lat_deg`, `bright_limb_pa_deg`, `axis_pa_deg` and `earthshine_factor`. Position angles follow the effective Sun and Moon directions, including debug direction overrides.

## GPU and CPU Cost

- The existing fullscreen sky pass gains three float4 constants (sky constants grow from 272 to 320 bytes). Only pixels inside the lunar disc evaluate the additional albedo and photometry.
- The CPU evaluates 120 periodic terms once per celestial frame, replacing the previous lunar orbit calculation.

## Tests

- `vice_runtime_moon_disc_tests`: rendered Moon RA/Dec against Meeus on 1992 April 12 and NASA JPL Horizons on 2026 December 29, within 0.1 degree; illumination, distance and phase; libration and position angles against Meeus; latitude-dependent tilt; earthshine maximum near new Moon; debug JSON fields.
- `vice_runtime_moon_disc_render_tests`: narrow-field HDR renders of physical waxing and waning crescents in Miami and Berlin, checking that the lit side faces the Sun.

## Sources

- Meeus, J. (1998), *Astronomical Algorithms*, 2nd edition, chapters 47, 48 and 53.
- NASA JPL Horizons system, geocentric lunar ephemeris, used as an independent test reference.
- NASA Lunar Reconnaissance Orbiter and Clementine lunar imagery (public domain), used only as a visual reference for the procedural maria and highlands.
