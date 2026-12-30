# ADR 0051: Planetary terrain materials, atmosphere transport and depth-aware clouds

Status: Accepted

## Context

VICE streams cube-sphere planetary terrain independently of the general-purpose opaque PBR mesh path. The terrain pass therefore needs its own physically based material response, scene-consistent sun and cloud shadowing, and atmospheric transport. The planetary renderer must use camera-relative coordinates and local radial up so it remains stable while the camera moves over a spherical body and while world positions are rebased.

The existing weather renderer traces cloud volumes at a reduced resolution and reprojects radiance temporally. Its previous early opaque-depth clamp discarded cloud segments before the full-resolution composite could distinguish a cloud in front of terrain from one behind it. A cloud shell can also intersect a view ray below or around the camera, so cloud ordering must be decided using an explicit cloud sample distance and the opaque scene depth.

The minimum target is an M2 Pro Mac mini with 16 GB unified memory on Medium and no hardware ray tracing. High and Ultra may increase LUT resolution, cloud sampling and render cost without a fixed upper hardware ceiling.

## Decision

### Planetary terrain material and lighting

The dedicated terrain HDR fragment shader uses an original layered material model. Rock, sand, grass and snow weights are derived from height and the angle between the terrain normal and local up. Albedo and roughness are blended from those layer weights. The terrain normal is transformed from the terrain heightfield mesh and gently stabilized with screen-space derivatives. Direct lighting uses a GGX microfacet BRDF and the active sun direction.

Terrain receives the same scene sun cascade matrices, split distances, depth maps and contact-hardening quality parameters used by opaque PBR. Cloud-shadow weather parameters and the weather field remain shared with the existing weather system. Diffuse ambient is supplied as a sky-irradiance input with a local-hemisphere weighting. Existing depth and motion-vector outputs remain in place for screen-space GI, SSR and temporal consumers.

### Planet-aware atmosphere

A new CPU reference implementation produces transmittance and multiple-scattering lookup tables from a spherical-shell atmosphere profile. The transmittance integration includes Rayleigh, Mie and ozone extinction, and stops at the first ground intersection for downward rays. Table dimensions are selected by render tier. LUT generation is profile-cached; per-frame terrain shading samples the tables and does not integrate optical depth or rebuild the tables each frame.

The terrain fragment shader derives camera altitude and local up from the planet centre in camera-relative coordinates. Its aerial-perspective segment uses the camera and terrain-point zenith angles, transmittance lookup, sun direction and the cached multiple-scattering approximation. Normalized weather turbidity in `[0, 1]` is mapped consistently to physical Linke/Mie turbidity in `[1, 8]` across the CPU LUT builder, terrain, opaque PBR and volumetric cloud shaders. Low uses an analytic extinction/scattering path and allocates zero LUT textures (releasing any previously cached LUTs for that upload slot).

Opaque GPU PBR surfaces and volumetric cloud radiance also receive planet-aware Rayleigh/Mie/ozone aerial attenuation using radial altitude and local up. Those two non-terrain paths currently use an analytic approximation, not the terrain LUT resources. Non-planet worlds preserve the existing height-fog path.

The multiple-scattering table is an original compact angular-integration approximation inspired by the class of precomputed atmospheric methods. It is not a port of a third-party shader or a claim of a complete reference-quality Hillaire implementation.

### Depth-aware volumetric cloud composite

Cloud tracing retains the complete cloud-shell interval instead of truncating the raymarch at opaque depth. Trace writes a mean opacity-weighted cloud distance to a separate reduced-resolution target. Full-resolution depth-aware upsampling reconstructs scene distance along the camera ray and attenuates cloud opacity when the cloud mean distance is behind the opaque receiver. A narrow distance transition softens depth edges. Existing radiance temporal reprojection and depth rejection remain enabled; the distance field is current-frame data and is evaluated against current scene depth.

The terrain HDR pass composites its depth-masked cloud volume over terrain radiance. This ensures cloud shells below, around and above the camera are correctly ordered against the planetary terrain depth prepass.

### Buffer and backend contracts

The terrain fragment shader retains b0 for per-draw frame constants and b1 for weather, cascade and sky constants. Atmosphere tables bind at t0/t1, sun depth cascades at t2-t5, and the cloud volume at t6. Cloud trace/upsample uses t4 and u8 for cloud mean distance; those slots are distinct from existing radiance/depth resources. Metal and HLSL declarations and resource arrays are kept in parity.

The terrain weather block is 688 bytes. Compile-time assertions in C++ validate its size and offsets, as well as the terrain frame and motion constant layouts. Sun shadow cascade matrices are post-multiplied by the camera global translation when populated for terrain so the terrain fragment shader stays camera-relative. On Metal, sun shadow cascades bind as `depth2d<float>` matching `TextureFormat::depth32_float`, and missing sun cascades disable terrain shadow sampling while binding a `depth32_float` fallback texture. Terrain atmosphere LUT textures are cached per in-flight upload slot so a profile change does not overwrite resources that may still be referenced by queued GPU work, and unchanged frames do not rebuild or upload LUTs. Absent or unpublished cloud input binds a 1x1 transparent fallback texture with clamped pixel reads; depth-aware cloud upsampling masks both premultiplied radiance RGB and alpha by cloud visibility.

Weather motion and cloud animation continue to be derived from WorldClock-backed weather frame inputs. LUT content is deterministic for an identical atmosphere profile and tier.

### Render tiers and budget targets

These are design budgets and target sampling configurations, not measured timings. The Medium reference is an M2 Pro Mac mini with 16 GB unified memory at scaled cloud resolution.

| Tier | Atmosphere | Cloud trace | Target atmosphere + terrain cost | Target cloud cost |
| --- | --- | --- | ---: | ---: |
| Low | Analytic; no LUT recompute | No volumetric raymarch | 0.25 ms | 0 ms |
| Medium | 128×32 transmittance, 32×16 multi-scatter | 1/4 resolution, 12 view / 2 light steps | 0.8 ms | 2.0 ms |
| High | 256×64 transmittance, 64×32 multi-scatter | 1/2 resolution, 32 view / 5 light steps | 1.6 ms | 3.8 ms |
| Ultra | 512×128 transmittance, 128×64 multi-scatter | Full resolution, 48 view / 8 light steps | 2.5 ms | 6.0 ms |

High and Ultra are not hardware-capped by this ADR; device policy and runtime memory budgeting remain responsible for selecting supported tiers.

## Validation

The planetary atmosphere regression test covers profile validation, monotonic Beer-Lambert transmittance, zenith/horizon optical-depth ordering, aerial-perspective distance response, cloud-depth ordering, deterministic table generation, turbidity sensitivity and per-tier LUT/resource dimensions. Compile-time assertions cover C++ constant-buffer sizes and offsets. The cloud trace and upsample kernels use matching Metal/HLSL resource slots and ordering logic.

Native Metal and D3D12 shader compilation, runtime image comparison, and M2 Pro frame-time measurements are required CI/device validation; design budgets above must not be interpreted as measured results.

## Consequences and known limits

- Terrain shading uses procedural height/slope material classes rather than authored multi-resolution albedo, normal and roughness texture sets. It is a material foundation, not final art content.
- The compact multiple-scattering table is an approximation; a fully converged multi-order atmospheric solution and ground/sky energy closure remain future quality work.
- Opaque PBR and clouds use analytic atmospheric transport while terrain samples precomputed tables, so subtle radiometric differences can remain between those paths (tracked in #612).
- Cloud depth ordering uses opacity-weighted mean distance at reduced trace resolution. Multiple disjoint cloud layers along one pixel ray are approximated by that representative distance; per-layer depth moments or a layered composite would be more exact.
- The current terrain cloud composite handles terrain receivers. Extending the same cloud color composite consistently over every opaque mesh receiver requires an explicit scene-wide compositing integration (tracked in #613).
- The performance values are unmeasured target budgets. Native backend compilation, GPU validation, M2 Pro profiling and image-based tuning remain release gates.
