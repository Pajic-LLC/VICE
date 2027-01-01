# ADR 0062: Milky Way and Airglow in the Engine Night Sky

- **Status:** Accepted
- **Date:** 2026-12-31

## Context

The engine sky already places the sun, moon, the Yale Bright Star Catalog stars (ADR 0059) and the naked-eye planets (ADR 0061) from the unified planet/space simulation. The diffuse Milky Way band and the natural airglow of the upper atmosphere were still missing, so a dark moonless night lacked the faint structure that makes a real sky read as real. Like the stars, both must be real objects or emissions fixed to the sky or the atmosphere, driven by the simulation clock, latitude and weather.

## Decision

1. **Galactic frame fixed to the celestial sphere.** The Milky Way is evaluated in galactic coordinates using the IAU J2000 north galactic pole (RA 192.85948 deg, Dec +27.12825 deg) and the galactic centre at l = 0, b = 0 (RA 266.4051 deg, Dec -28.936175 deg), which points toward Sagittarius A*. Each sky pixel's view ray is transformed into the J2000 equatorial frame with the same latitude and local sidereal transform the star pass uses (`celestial_star_transform`), then into galactic longitude and latitude. The band therefore rotates with sidereal time and tilts with observer latitude exactly like the stars.
2. **Procedural band, no texture.** The band is generated in the shader, so there is no image asset and no licensing question:
   - a Gaussian band about the galactic plane, brightest toward the galactic centre in Sagittarius and fading toward the anticentre;
   - a central bulge around the core;
   - smooth longitudinal structure plus two octaves of value noise for star-cloud mottling;
   - the Great Rift dust lanes, a darker lane slightly north of the plane running from Cygnus through Aquila to Sagittarius;
   - a faint, wide halo toward the galactic poles.
3. **Physical surface brightness through the star path.** The core is set to 20.6 mag/arcsec^2 (within the requested 20-21.5 range). Surface brightness converts to engine radiance with the star magnitude-to-flux law, `0.045 * 109430 * 10^(-0.4 * SB)`, where 0.045 is the star pass flux scale and 109430 arcsec^2 is the solid angle of one pixel in the 1280x720, 60 degree night-sky witness view. The reference pixel area keeps the band brightness independent of resolution and field of view, matching how star peaks are resolution independent. The core lands near 2.8e-5 HDR radiance, comparable to the dim night background, so it shows under dark-sky adaptation without glowing.
4. **Visibility.** The Milky Way is multiplied by `star_visibility^2` (twilight and daylight, ADR 0057/0059 inputs) and by a moonlight contrast term `1 / (1 + 3600 * max(moon_ambient - 0.0012, 0))`, where 0.0012 is the moonless starlight floor of the moonlight ambient. It is 1 on a moonless dark night and about 0.03 under a high full moon, matching the fact that the diffuse band disappears in moonlight while bright stars remain. Kasten-Young airmass extinction and the horizon fade are the same as the stars, and the band is added before analytic and volumetric cloud compositing, so clouds occlude it.
5. **Airglow.** A natural emission layer at about 95 km with zenith brightness 22.0 mag/arcsec^2 in V, tinted green (557.7 nm oxygen line) with a slight red component. It brightens toward the horizon through the van Rhijn factor for a thin layer, about 5x at 5 degrees elevation, capped at 6x. Because the emission sits inside the atmosphere, only half of the starlight extinction is applied. It fades with `star_visibility`. A small deterministic variation from the Julian day (about +/-0.25 mag, an ~11-year solar-cycle term plus a seasonal term) is used on the CPU for debug output; the shader uses the 22.0 nominal value.
6. **Sky brightness budget for light pollution.** `evaluate_night_sky_brightness` sums airglow, the Milky Way toward the zenith, and a moonlit-sky term into a zenith sky brightness in mag/arcsec^2. It takes an optional `bortle_added_radiance` that a later Bortle/light-pollution PR can fill in, so light pollution adds on top without changing this model.
7. **Debug output.** The environment debug snapshot JSON used by `vice runtime env`, `vice runtime env-eval` and the MCP environment tools gains:
   - `milky_way`: `galactic_center_alt_deg`, `galactic_center_az_deg` (compass azimuth), `core_surface_brightness_mag_arcsec2`, `visibility` (0-1 factor) and `core_radiance`;
   - `airglow`: `zenith_mag_arcsec2`, `zenith_radiance` and `zenith_sky_brightness_mag_arcsec2`.

## GPU Cost Notes (Apple M2 Pro, Medium Tier, 1440p)

- No new pass, pipeline, buffer or texture. The band and airglow are evaluated in the existing fullscreen sky fragment shader (HLSL and Metal).
- Daylight pixels (`star_visibility <= 0.001`) and pixels below the horizon return immediately. Night pixels above the horizon add one equatorial transform, a few exponentials and two noise octaves, only when the Milky Way factor is non-zero. Estimated well under 0.05 ms GPU at 1440p, and 0 during the day.

## Tests

`vice_runtime_night_sky_tests` checks:
- the galactic centre alt/az at Miami (25.77 N, 80.19 W) for five epochs against an independent IAU/GMST reference, within 1 degree;
- core surface brightness within 20-21.5, a fainter anticentre, a darker Great Rift and a faint polar halo;
- the Milky Way factor on moonless dark nights, under a high full moon, and in daytime, scanned hourly over 2026;
- airglow zenith brightness range and the van Rhijn profile.

## Sources

- Galactic coordinate definition: IAU 1958 system, J2000 pole and centre as listed by NASA/IPCC and standard references (public astronomical constants).
- van Rhijn, P. J. (1921), on the brightness of the airglow layer with zenith distance.
- Leinert et al. (1998), "The 1997 reference of diffuse night sky brightness", for Milky Way and airglow surface brightness ranges.
- No third-party texture or catalog data is embedded; the band is fully procedural.
