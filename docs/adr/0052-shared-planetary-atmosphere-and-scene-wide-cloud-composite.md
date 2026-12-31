# ADR 0052: Shared Planetary Atmosphere and Scene-Wide Cloud Composite

- Status: Accepted
- Date: 2026-12-30
- Owners: VICE Rendering

## Context

ADR 0051 introduced planetary transmittance and multi-scatter lookup tables (LUTs), a terrain aerial-perspective model, and a depth-aware volumetric-cloud composite. The original LUT cache lived inside the planetary-terrain renderer, so opaque PBR materials, fallback materials, the sky, and cloud lighting could not consume the exact same GPU resources. Cloud output was also only consumed by selected atmospheric paths, leaving ordinary opaque scene meshes without the same depth-aware contribution.

The renderer must keep Metal and Direct3D 12 resource declarations aligned, preserve the terrain weather constant buffer at b1, retain upload-ring safety, and preserve the Low-tier analytic/no-LUT contract.

## Decision

### One scene-owned atmosphere LUT cache

A single `PlanetaryAtmosphereGpuCache` is owned by the runtime scene. It contains one transmittance/multi-scatter texture pair per in-flight upload slot. The active slot is updated through the existing LUT builder and `render::frame_upload_slot()`; terrain no longer owns or generates a second pair. Consumers receive non-owning pointers to the current slot's pair.

The cache key includes planet radius, mapped turbidity, and quality tier. Normalized weather turbidity is clamped to [0, 1] and mapped to the atmosphere model's [1, 8] domain as `1 + 7 * turbidity`. LUT contents do not depend on the instantaneous sun direction, so sun motion changes shader inputs but does not force LUT regeneration. Repeated frames with an unchanged profile reuse their slot's pair.

Low tier and non-spherical scenes use the analytic path. The cache releases its GPU LUT pairs and owns zero LUT textures in this mode. Cloud raymarching remains disabled at Low tier.

### Shared aerial-perspective model

Terrain, GPU PBR, fallback materials, sky, and volumetric-cloud lighting consume the same transmittance and multi-scatter textures and the same camera-relative spherical-atmosphere conventions:

- Planet centre is represented relative to the camera.
- Camera up is the normalized vector from the planet centre to the camera; surface/cloud local up is radial from the planet centre.
- View rays and points remain camera-relative until the relevant radial altitude and LUT coordinates are evaluated.
- Transmittance from camera to point is evaluated as the ratio of the camera-to-top and point-to-top LUT values, clamped to [0, 1].
- Mie phase uses `dot(ray, sun_direction)`, with the shared g=0.76 phase term.
- Normalized weather turbidity is mapped into [1, 8] as `1 + 7 * turbidity` and divided by 2.0 (clamped to [0.25, 8.0]) for the Mie density scale, matching `planetary_atmosphere.cpp` across every consumer.
- Multi-scatter is sampled from the same atmosphere LUT and added to the single-scattering aerial term.

The non-spherical and Low-tier analytic fallbacks remain available. Low tier uses an analytic spherical aerial model for opaque materials and clouds; it does not allocate or sample planetary LUTs.

### Scene-wide cloud composite

The volumetric-cloud pass runs after the opaque depth prepass and before the sky and opaque color passes so every opaque material path can composite clouds in a single main color pass. The depth prepass is gated strictly on `cloud_quality.raymarch` (zero prepass cost from clouds on Low tier). On Medium/High/Ultra where SSR, SSGI, or ray AO are enabled, the prepass is already active and reused with zero additional geometry pass; when all other depth consumers are disabled while volumetric clouds are enabled, the depth-only prepass runs once so early-Z can also reject overdraw in the main opaque color pass. Cloud trace receives that full-resolution scene depth, current motion vectors, and the two scene-owned atmosphere LUTs, preserving existing temporal reprojection and rejection rules. Opaque GPU-PBR and fallback cloud compositing is gated on `cloud_quality.raymarch && volumetric_clouds.published() && volumetric_clouds.output() != nullptr` so unpublished cloud states never sample a fallback environment texture.

The full-resolution cloud output stores premultiplied cloud radiance masked by scene-depth visibility:

`cloud.rgb = cloud_radiance * visibility`

`cloud.a = cloud_opacity * visibility`

The opaque GPU-PBR and fallback-material paths sample this single scene-wide cloud buffer after their surface lighting and existing SSR/SSGI contributions, then composite `cloud.rgb + surface * (1 - cloud.a)`. Terrain and sky retain their corresponding path-specific composition. This keeps the cloud contribution behind opaque vehicles, buildings, props, terrain, and other scene meshes from leaking through their surfaces.

Cloud resources are sampled before the temporal upscaler resolves the scene, so the temporal-upscaler path consumes the same composited opaque color. Current motion-vector and history resources are preserved. SSR and SSGI bindings are not repurposed.

## Resource binding map

All entries are shader-resource slots unless otherwise stated.

| Pass | Constant buffers | Textures |
|---|---|---|
| Terrain | frame b0; weather b1 | transmittance t0; multi-scatter t1; sun-shadow depth t2-t5; cloud composite t6 |
| Sky | frame b0 | panorama t0 (panorama variant); cloud composite t1; transmittance t2; multi-scatter t3 |
| Cloud trace | frame b0 | scene depth t0; motion t1; history radiance t2; history depth t3; mean distance t4; output UAV u5-u8; transmittance t9; multi-scatter t10 |
| Fallback opaque | frame b0 | shadows t3-t6; environment t7-t9; SSR t10; transmittance t11; multi-scatter t12; cloud composite t13 |
| GPU PBR opaque | scene frame b0 | existing material/lighting/SSR/SSGI and point-shadow slots t0-t29 unchanged; cloud composite t33; transmittance t34; multi-scatter t35 |

The terrain weather block remains at b1. The added resource slots are distinct from the pre-existing SSR/SSGI inputs. Metal declarations use `depth2d<float>` for depth attachments and the same texture indices as HLSL. The GPU-PBR HLSL source is the common shader source compiled for the Metal backend; there is no separately maintained PBR Metal shader file.

## ABI and synchronization

Constant-buffer layouts are guarded with C++ `static_assert` size and field-offset checks for the touched cloud, sky, fallback, GPU-PBR, and terrain weather layouts. Metal and HLSL structures append the same 16-byte lanes in the same order.

LUT textures are owned per in-flight slot and only the active slot is updated. Consumers bind the current slot after its upload-ring slot has been selected. The cache does not reuse a texture from another slot while that slot may still be in flight. Cloud history remains independently ping-ponged and rejected by motion/depth disagreement.

## Validation

The planetary-atmosphere test suite covers deterministic LUT output, identical shared aerial-perspective reference inputs at a fixed distance, single-owner LUT pair reuse and invalidation, zero LUT allocations in Low tier, and zero premultiplied cloud radiance/alpha behind an opaque receiver. Shader compilation and native rendering validation are required on both Metal and D3D12 CI targets.

## Consequences and known limitations

- The LUT cache allocates at most one transmittance and one multi-scatter texture per in-flight slot; it allocates none on Low tier.
- Cloud lighting and all opaque material paths now share the same atmosphere LUT resources, but shader parity and rendered image quality still require native backend validation.
- The atmosphere LUT profile currently tracks planet radius, quality tier, and turbidity. Sun direction is a per-frame lighting input and does not rebuild the LUTs.
- The common GPU-PBR source is HLSL and is compiled to Metal by the existing shader pipeline; maintaining a separate second PBR source would invite drift.


## Amendment: authored environments and weather-driven clouds

Clouds are dictated by the weather, so any real-world scenario can be recreated, from clear skies to doomsday overcast. An authored sky panorama must never silently drop clouds.

- The `vice-environment 1` source accepts an optional `weather <preset>` line on a global sky: `clear`, `partly_cloudy`, `overcast`, `storm`, or `doomsday`. It is cooked into environment asset version 5. Versions 1 through 4 stay readable and carry no weather.
- Each frame, the active global environment's weather preset feeds the same weather frame as `set_weather_state`, unless something has called `set_cloud_weather`, `set_weather_state`, or `set_weather_transition`. Runtime weather calls win over the environment preset.
- An authored panorama with no weather line keeps the engine default weather (stratocumulus coverage 0.52), which has clouds. Existing panorama-only environments keep their clouds without any game change.
- Volumetric clouds are skipped only when the raymarch tier is off or the effective weather has no visible cloud coverage. Whether the sky is an authored panorama is not part of the decision. This replaces the #626 rule that skipped clouds under an authored panorama without explicit weather calls.

## Amendment: engine-owned sky, single simulation

The global sky is always owned by the engine's unified physical simulation (sun, moon, atmosphere, stars, volumetric clouds, aerial haze, and procedural sky IBL). Games do not supply their own global sky panorama.

- Global `.venv` assets remain loadable for backward compatibility, and non-sky fields such as `weather` and `aerial_density_per_meter` (plus local reflection probes and `sky_environment` probe matching) continue to apply.
- Authored global panorama images are ignored for visible sky radiance and global sky IBL, with a one-time deprecation warning on load.
- Physical moonlight, starlight, sun, and debug overrides always drive the sky, volumetric clouds, and aerial haze. Surface sun/moon directional lighting is suppressed only when the scene authors its own directional light (logged once, preferring the engine celestial light) to avoid double counting.

## Amendment: weather-only global environments

A global `vice-environment 1` source may omit its `image` line. The cooker then writes a neutral placeholder panorama so the cooked `.venvc` stays a valid environment asset. `color_space` is optional when there is no image. Local reflection probes still require an image, and `lighting_sun_disk` still requires an HDR image. Existing sources that include an image cook exactly as before.

A `weather` line on a global environment is an explicit scenario override, not the source of ordinary weather. The engine weather simulation owns evolving weather from location, season, and time. The `.venv` weather preset, the runtime weather API, and the debug weather controls apply only when a scenario or debug override is requested. Until that simulation lands, an environment preset still feeds the existing weather frame as an override path.

