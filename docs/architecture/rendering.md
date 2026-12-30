# Rendering

## Spotlights

An authored world spotlight uses `light spot R G B intensity range half_angle axis_x axis_y axis_z origin_offset enabled`. The half-angle is in degrees, and the origin offset is in world meters along the normalized beam axis. The axis follows the entity rotation, including simulation updates for rigged fixtures. A spot fades across its outer cone and uses the local-light shadow budget.

Point lights and spotlights draw shadow casters separately for each cube face.
The renderer tests current mesh bounds in light-relative coordinates and
keeps casters that touch a face boundary. Empty faces still clear their depth
maps, so lighting never samples a previous occupant of the shadow slot.

VICE owns its rendering hardware interface. The first backends are Metal on macOS and Direct3D 12 on Windows.

## Project texture sources

Project texture manifests accept PNG and PPM sources. Set `color_space srgb` for
sRGB albedo and `color_space linear` for data maps such as normal and packed
occlusion, roughness, and metalness. PNG import preserves alpha, and the current
runtime texture payload stores eight bits per channel. Preserve higher-precision
artwork in source control or the project's asset store.

## Environment backgrounds

A global `.venv` can set `background_intensity` to a positive linear scale to display its HDR panorama. The background uses mip zero of the environment's specular map, so `specular_size` also sets its resolution. The background and reflections share `rotation_degrees`, while `intensity` controls the environment lighting separately. A missing or zero `background_intensity` selects the procedural atmosphere.

The procedural atmosphere is altitude-aware. Runtime measures camera height above
`fog_base_height` in world metres, attenuates atmospheric scattering by an
exponential density profile (8.5 km reference scale height), and lowers the
visible horizon using the spherical-planet tangent angle
`acos(R / (R + h))` (6,371 km reference radius). These are Earth-reference
defaults exposed through `RuntimeAtmosphereSettings`, not a game-specific map
assumption. The solar disk remains a directional radiance source as the air
thins, so a high-altitude view naturally approaches a dark sky with the sun
still visible. The global environment IBL remains evaluated at reference ground
level; camera movement alone never triggers a new IBL bake. Runtime computes the
two altitude terms once per frame and uploads them with the existing sky
constants, adding no geometry, shadow pass, texture, or per-pixel exponential or trigonometric operation.
This is an atmospheric/horizon transition, not a planetary terrain renderer or
an astronomical ephemeris.

The default procedural world can also derive a low-precision solar/lunar
ephemeris from the authoritative World simulation clock. Hosts provide a UTC
Unix epoch and observer latitude/longitude in `RuntimeAstronomySettings`;
latitude and longitude are not inferred from the computer or IP address. This
produces local tangent directions in the right-handed VICE frame, a lunar phase
and angular radius, local sidereal rotation, twilight star visibility, and a
stable procedural star field. Pause, restore, or scale World time and the sky
reproduces the same state. A generated directional Sun drives shadows and direct
lighting unless the project authors its own directional light. Authored HDR
backgrounds remain authoritative and suppress the procedural Moon/stars.

The Moon is currently a visual sky body only; it is not yet a physical terrain
body or a direct source of ground illumination. The lunar orbit is a low-
precision visual ephemeris, without topocentric parallax, atmospheric refraction,
full perturbation terms, or navigation-grade accuracy. It must not be used for
flight/navigation calculations. The star field is deterministic procedural
sampling, not an identified catalogue or an astrometric reference. The diffuse
and specular IBL bake follows the solar direction in approximately one-degree
steps, while the visible Sun moves every simulation frame; this avoids rebuilding
the environment maps continuously. This does not yet implement a complete
planetary system, streamed spherical terrain, planetary rings, or spaceflight
world streaming.

An optional `aerial_density_per_meter` on the camera's **global** environment sets the ground-level aerial extinction (nonnegative inverse metres) for receivers that already support atmospheric transport. Omit it to retain the default (0.00045/m); `0` disables only that transport. Runtime then integrates exponential height fog, so density falls as camera or surface height rises, and adds Henyey-Greenstein sun glow to the in-scattered sky color. It does not change material roughness, sky brightness, sky disk, exposure, or local reflection probes, and it does not add a post pass. Only authored overrides cook as V4: legacy V1–V3 environments remain readable and unchanged source still cooks identically. A distant silhouette still needs distant geometry.

For rough reflections, the cooker filters the input panorama over the solid angle represented by each sample. This lets bright sources such as the sun contribute to soft highlights while preserving the sharp background in mip zero.

The environment cooker stores diffuse irradiance integrated over the hemisphere. Raster PBR divides those samples by π for the Lambert BRDF. The cosine-weighted ray path samples incoming radiance directly, which already gives the normalized factor. An opaque ray hit keeps a valid zero contribution until history can supply the radiance of the hit surface.

Diffuse GI and reflection ray buffers use scene-linear radiance. The trace
scales environment samples by the authored intensity. Reprojection recovers
already-lit scene color, so it preserves the intensity of direct lights,
emission, and previous bounces when the sky intensity changes.

The indexed PBR path applies ray AO to the diffuse panorama fallback, where
the panorama lacks scene visibility. A valid traced diffuse-GI sample already
contains that visibility. Material occlusion can still describe cavity detail
below the traced geometry's scale.

Indexed PBR and its reflection surface guide orient the geometric normal to
the visible side before applying the normal map. This keeps the ray guide and
forward shading consistent on two-sided surfaces such as leaf cards.

## Directional ray shadows

The native ray path samples one direction on the solar disc per pixel. Each
2×2 pixel group covers the four solar quadrants. Projection jitter cycles
through two radial bands over the temporal antialiasing history so a blocker
can cast a wider penumbra farther from the receiver. With zero projection
jitter, the ray points at the disc center for stable single-frame visibility.

Very short back-facing hits can come from a ray exiting a curved receiver
at the shadow terminator. A hit within 15 mm triggers a retry that ignores
short back-facing hits on the original hit instance. The retry accepts
front-facing hits, any hit on another instance, and farther hits on the
original instance. The ray origin and minimum distance stay the same.

The renderer draws directional raster cascades when ray visibility is
unavailable or a frame has shadow receivers outside the indexed PBR path.
When all receivers use indexed PBR and ray visibility is ready, the frame
needs no directional cascade draws. Point-shadow passes use their own maps.

## Alpha-blended project materials

Author `vice-render-material 5` for surfaces such as windows. Version 5 uses
the direct PBR bindings and the same surface fields as version 3. Its fragment
shader writes straight alpha. The runtime draws these instances back to front
after the opaque draws, using their mesh-part origins as sort points. Give
independently layered panes their own meshes and center those origins on the
panes. Blended draws test the opaque depth buffer. Shadow, ray intersection and
motion passes use the underlying opaque geometry.

## Water surfaces

Use a version 5 material with `vice_surface_vs` and `vice_water_surface_fs` from
`assets/shaders/vice_surface_v3.hlsl`. Assign the material to the water surface,
with opaque submerged meshes underneath and an HDR environment in the scene.
The surface takes water depth in vertex red, where one corresponds to four metres.
Keep the value continuous across each shoreline and across coincident tile edges.
The normal map holds wave slopes, roughness controls the reflection lobe, and
base-color RGB describes the medium's scatter color. Base-color alpha sets an
extinction coefficient from 0 to 4 per metre. The base color map can vary the
medium across the surface.

The shader uses a water index of refraction of 1.333, Fresnel reflection from the
environment probes, and Beer–Lambert attenuation of the opaque color visible
through the surface. Animation uses the existing World clock. The direct
material frame's `atmosphere_secondary.w` supplies a repeating phase with a
64-second period, so pausing and restoring World time also sets the wave phase.
Wave slopes taper through shallow water. To render rain impacts, select
`vice_rain_water_surface_fs` with the same bindings. It adds expanding,
damped capillary rings in the surface UV frame. Keep the UV continuous
across tile edges and use a consistent physical scale. At roughly five
metres per UV unit the impact cells are half a metre wide. Fine rings fade
when the pixel footprint approaches their width. A dry material does not
evaluate these rings.

Version 5 preserves opaque depth for composition. Refracted image displacement
and reflections of local geometry need additional passes. Opaque receivers
can use screen-space reflections when traced reflections are inactive. Misses
keep the existing probe and environment reflection.

## Current RHI

The RHI now covers the first usable resource and draw paths:

- native graphics device creation
- swapchain creation and presentation
- GPU-only, upload, and readback buffers
- buffer writes and readback
- 1D, 2D, and 3D textures
- sampler descriptions
- command-list creation
- buffer copy commands
- shader modules
- graphics pipeline creation
- swapchain render passes
- graphics pipeline binding
- non-indexed draw commands
- presentation recorded on the command list
- submission timeline values
- explicit submission waits and device idle waits
- conservative device capability reporting
- native debug names where supported

VICE Lab first verifies the buffer path with an upload, GPU copy, and readback check. It then creates vertex and fragment shader modules, builds a graphics pipeline, records a render pass, draws a triangle, and presents the result through the same VICE command interface on both backends.

## Backend boundaries

Public rendering headers contain VICE types only. They do not expose Metal objects, Direct3D interfaces, DXGI types, or platform headers.

Metal owns native resources, shader functions, render pipeline states, command encoders, command buffers, and the `CAMetalLayer` used by the swapchain.

When a Metal compute encoder traces against a top-level acceleration structure,
it declares both the top-level resource and its distinct referenced primitive
structures for GPU reads. The top-level resource retains those dependencies
across command buffers, including after a refit.

Direct3D 12 owns committed resources, root signatures, pipeline state objects, command allocators, graphics command lists, queue submission, fence values, and the DXGI swapchain.

The public API describes intent. Each backend translates that intent into its native resource, pipeline, command, and synchronization model.

## Shader modules

The current source shader path exists to prove the runtime API before the production shader cooker lands.

Metal accepts MSL source and creates a Metal library and function at runtime. Direct3D 12 accepts HLSL source and compiles the development shader before creating the pipeline.

This is not the shipping shader architecture. Issue #16 tracks the production cooker. The intended production path authors HLSL once, compiles it to DXIL with DXC, converts the DXIL to metallib for Metal, and packages both backend artifacts with VICE reflection metadata.

Game code should depend on `ShaderModule` and `GraphicsPipeline`, not compiler details.

## First graphics pipeline

The first pipeline contract supports:

- one vertex shader
- one fragment shader
- one color target
- triangle-list topology
- cull mode
- front-face winding

The first VICE Lab triangle uses vertex IDs to create its three positions directly in the shader. This proves the shader, pipeline, render-pass, draw, and presentation path without forcing vertex-layout or binding decisions into the RHI too early.

Vertex layouts, indexed drawing, material binding, textures, uniforms, and storage resources should be added from real mesh and material requirements.

## Resource memory

Buffers use one of three memory classes:

- `gpu_only` for resources intended to stay on the GPU
- `cpu_to_gpu` for CPU-written upload data
- `gpu_to_cpu` for readback data

The first contract is intentionally strict. CPU-to-GPU buffers cannot be storage buffers or copy destinations. GPU-to-CPU buffers are readback buffers and must be copy destinations.

Textures are GPU-local for now. Texture uploads will use staging buffers and copy commands instead of exposing CPU-mapped texture memory.

## Submission and lifetime

`Device::submit` returns a monotonically increasing submission value. `completed_submission`, `wait_for_submission`, and `wait_idle` define the first synchronization contract.

Metal and Direct3D 12 submit command lists asynchronously. `submit` returns after the backend queues the work. Callers that need finished GPU results use `wait_for_submission` or `wait_idle`. Each backend keeps at most `recommended_frames_in_flight` submissions alive and retains command-list resources until the matching submission completes.

The runtime scene renderer keeps up to three swapchain frames in flight. Per-frame constant buffers are ring-allocated by frame slot, so the next frame waits only when it would reuse a slot whose submission is still running. Offscreen and readback paths still wait before returning.

Resources and pipelines referenced by a command list must stay alive until its submission is complete.

## Capabilities

Capabilities describe what the current VICE backend exposes, not every feature that the physical GPU may support.

`ray_tracing` is true when VICE can build acceleration structures and run ray queries on the current backend. `hardware_ray_tracing` is true only when that path is hardware-accelerated. Apple GPUs before family 9 can report software ray tracing without hardware ray tracing. Direct3D 12 treats a supported ray-tracing tier as hardware ray tracing.

The runtime selects a default graphics quality tier from these flags. Hardware ray tracing defaults to the high tier with ray shadows, ray AO, ray diffuse GI, and ray reflections. Devices without hardware ray tracing default to the medium cascaded tier. `VICE_GAMEPLAY_QUALITY_TIER` can override the automatic choice. An explicit `VICE_GAMEPLAY_RENDER_PROFILE` keeps the existing review-profile behavior.

Ray tracing and mesh shaders remain false until VICE has working public contracts for them. This avoids advertising hardware features that engine code cannot use yet.

The current macOS and Direct3D 12 backends report a conservative 16,384-pixel maximum 2D texture dimension. Newer hardware may exceed that value.

## Next RHI work

The next rendering slices should add:

- the production shader cooker from issue #16
- texture upload and texture copy commands
- vertex and index buffer binding
- indexed draws
- resource binding tables or argument layouts
- uniform and storage binding
- compute pipelines and dispatch
- explicit resource state ownership above the Direct3D 12 backend
- asynchronous submission and deferred destruction
- multiple frames in flight
- render-graph integration

These APIs should continue to come from real renderer requirements instead of copying the full surface area of Metal or Direct3D 12.


## Runtime meshes without a render material

The native Runtime shades vertex-colored meshes without an explicit render
material with a built-in opaque dielectric. Vertex color is the linear albedo,
metallic is zero, roughness is 0.5, and the BRDF matches the indexed GPU PBR
direct lobe: GGX distribution, height-correlated Smith visibility, and Schlick
Fresnel with F0 0.04. The selected authored directional light receives the
existing four cascaded shadow maps with 3x3 PCF. Point lights keep the same
range window as the previous fallback. Textures, authored roughness, and
metallic response still require an explicit render material.

When the scene has no cooked global `.venvc`, Runtime builds split-sum IBL from
the same procedural atmosphere the sky pass draws: cosine irradiance, GGX
prefiltered specular mips, and a BRDF LUT. The solar disk is omitted from that
bake so the directional light remains the only direct sun. The visible
background stays the live procedural sky. An authored `.venvc` remains
authoritative for intensity, rotation, panorama backgrounds, night lighting,
and aerial density.

Both ordinary instanced draws and streamed virtual-geometry cluster draws bind
the full lighting frame. Depth-only draws retain the original matrix prefix.
Normals use the inverse transpose of the model basis, including nonuniform and
negative scales. The color vertex shader preserves the depth shader's full
world-position calculation before projection: reconstructing a float4 from its
xyz can change rounding enough to reject fragments against a depth prepass.

`vice_runtime_fallback_lighting_tests` compiles the actual native fallback and
depth shaders, renders through the depth prepass, and reads HDR pixels through
compute. It covers directional orientation, inverse-transpose normals, sun
occlusion, point-light range, default roughness, direct specular, and surviving
interior pixels. `vice_runtime_procedural_sky_ibl_tests` checks that an empty
content root still produces a usable sky IBL binding. Both run on the host's
native RHI; a local Metal pass is not evidence of Windows execution.

## Texture filtering and lighting guides

The texture cooker averages sRGB color mips in linear light and averages
numeric maps in their declared linear space. An optional `alpha_coverage 0.5`
in a texture source weights lower-mip color by alpha and aims to preserve the
fraction of texels that pass the authored cutoff. The cutoff must match the
consuming shader. Coverage is quantized at small mip sizes. The top level stays
byte-for-byte identical to the decoded source. This cook option does not
enable an alpha test or change ray visibility on its own.

Virtual texture sampling honors the authored minification, magnification, and
mip filters for repeat-addressed textures. Clamp and mirror use the conventional
sampler. Virtual mip choice uses an isotropic footprint. The indexed color pass
and the ray surface guide use inverse-transpose instance normals and the same
two-sided, orthonormal tangent frame, including at finely tiled UVs.

## Thin foliage materials

For **modeled, fully covered leaf blades**, opt in to `vice-render-material 6`
(`opaque_thin_foliage` in the Blender mapping). V6 uses the same indexed
`vice_gpu_pbr_vs` / `vice_gpu_pbr_fs` shader contract, mesh batching, opaque
camera depth, motion, ray visibility, and geometry shadow passes as V4.
Only the explicitly selected material changes its diffuse response. V1–V5
assets and their meanings are unchanged; alpha-cutout cards must not use V6.

Use actual geometric front and back surfaces, with appropriate normals; give
bark, stems and mixed blade/rachis parts their own ordinary V4 material. The
linear packed map stores occlusion in red, roughness in green, and normalized
optical thickness in blue (0 thinner, 1 thicker). The material is dielectric
(metallic 0) and opaque (base factor alpha 1); its normal and optical ORM
textures must both be linear. The Blender mapping requires explicit authored
optical thickness and rejects an alpha texture or metallic input. Preserve
albedo pigmentation and texture resolution; vary thickness with authored vein
information instead of interpreting old metallic zero as a thin leaf. The
separate optical fallback is the thickest value if conventional residency
omits the authored map; ordinary ORM fallback behavior is unchanged.

The indexed fragment uses the existing thin-sheet pigment/attenuation model,
subtracts its transmission share from the front diffuse response and adds
shadowed diffuse transmission from the opposite side. Point/spot range,
cones, and all directional/point shadow visibility remain in force. The
remaining front GI and specular use the original path. The back diffuse
hemisphere uses the global/local probe irradiance with the existing spatial
weights and opaque contact AO; it is an irradiance approximation, not a new
opposite-hemisphere ray trace. Uniform irradiance conserves diffuse energy,
while thinner optical maps transmit more light. No new texture binding,
record size, or per-leaf direct draw is required.

The legacy direct `vice_surface_vs` + `vice_thin_foliage_fs` path remains
available; existing Blender `thin_foliage` and `masked_foliage` mappings
retain their prior V5 blended contracts. For an actual native V6 material
witness use `tools/render_reference/foliage_irradiance_gate.py --indexed`
with qualified built tools. It tests uniform/back/black illumination and
front/back directional diffuse energy plus a real opaque shadow blocker. The
six fixtures use balanced/cascaded sunlight; the same three cooked sun fixtures
also run under standard/ray shadows. Each direct path must actively render;
a silent cascaded fallback does not qualify rays. Every measured HDR receiver
pixel must be finite.
Portable codec/material tests and shader compilation do not substitute for
this native render measurement.

## Sky-matched local radiance

A reflection-probe entity can also reference a `sky_environment`. Its local
radiance is eligible when that resource matches the active global sky.
Unqualified probes are available under any sky. This allows a clear-day
capture to leave the reflection and irradiance selection as a game switches
to an overcast or evening look. The direct forward path selects probe weights
at the world bounds of each shaded draw, including glass exported with its
pivot at the district origin. A fixed radiance capture represents one
lighting state and remains distinct from dynamic scene transport.

Use `VICE_REFERENCE_DISABLE=local-probes` in a native reference capture to
compare the same scene and exposure against the global path.

### Opt-in conventional texture startup ledger

The runtime texture library indexes every cooked texture's canonical identity,
mip/tile metadata and complete content fingerprint, streaming validation
through a bounded scratch block without retaining RGBA payloads. Existing
explicit eager catalog tools still decode full assets. The residency planner
charges the exact complete authored texel byte count, not index memory.
Conventional GPU uploads decode only newly admitted resources, compare the
indexed file extent, fingerprint and layout, retain the original mip/color
space and resampling behavior, and release CPU pixels after each synchronous
upload. A changed or corrupt admitted source fails rather than silently using
the residency fallback. Virtual texture tiles continue to use canonical
metadata and the independently validated tile archive. This removes the
persistent CPU texel catalog, not the GPU budget or other startup allocations;
actual process-memory savings require a matched native measurement.


Set the process-local environment variable `VICE_TEXTURE_STARTUP_MEMORY=1`
for loading diagnostics. Each texture library initialization emits at most
one tab-separated row to stderr, after its first successful, nonempty
conventional texture residency update. It is off by default. A failed observed
phase emits no completion row; a row does not indicate that the entire game
has finished loading. It does not measure FPS, trace virtual texture streaming,
or capture names, paths, addresses, or asset IDs.

After the tag `VICE_TEXTURE_STARTUP_MEMORY`, schema 2 emits numeric fields in
the following order:

1. Schema version; committed texture count; encoded file input bytes.
2. Maximum observed encoded-vector capacity; retained texel capacity; retained
   mip/tile descriptor capacity; witnessed catalog-plus-decode capacity peak.
3. Completed conventional mip writes; maximum CPU conversion-vector capacity.
4. Native staging availability and maximum padded staging request.
5. Device-wide allocation before catalog load, after catalog load, and after
   first residency, each as an availability/value pair.
6. Counter saturation flag; completed native staging observations; availability
   and maximum sampled device-wide allocation during those native observations.

With the indexed runtime path, committed input bytes are the logical file
extent validated once per catalog record, not conventional decode I/O.
Retained texel capacity is zero; retained descriptor-vector capacity and
temporary conventional admission decode vectors remain measured. The fixed
streaming checksum scratch block is not an encoded vector and is not included
in the vector-capacity peak.

All sizes are bytes. A value with an availability flag of zero is unavailable,
not a measurement of zero. Metal records a staging request while its backing
buffer is live and counts it only if the synchronous mip upload succeeds.
Device-wide allocation samples, CPU vector capacities and staging requests have
different scopes and may overlap on unified-memory systems. Do not add them,
interpret them as process physical footprint, or use them as direct evidence
of reduced memory pressure. Other backends may leave native fields unavailable.
