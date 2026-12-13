# VICE Rendering Reference and Validation Suite

The suite cooks small fixtures through the ordinary VICE project pipeline and renders them with the runtime frame graph on Metal. Blender Cycles reads the same authored triangles, split normals, UVs, texture color spaces, materials, environment, sun and camera. The runner saves scene-linear HDR frames, native lighting inspection buffers, common-transform previews and measurements. The suite has no game project or game code dependencies.

## Run the suite

Use macOS with a hardware Metal device, DXC, Metal Shader Converter, Blender 4.5.2 LTS and Python 3.11 or later. From the VICE root, configure a Release build with `VICE_BUILD_PLAYER` and `VICE_BUILD_TOOLS` enabled. Set `VICE_DXC_EXECUTABLE` and `VICE_METAL_SHADER_CONVERTER_EXECUTABLE` at configure time if they are outside your search path.

```sh
cmake --preset release
cmake --build --preset release --target vice_cli vice_render_reference
python3 -m venv build/reference-python
build/reference-python/bin/python -m pip install -r tools/render_reference/requirements.txt
build/reference-python/bin/python tools/render_reference/run.py \
  --vice build/release/tools/vice_cli/vice \
  --capture build/release/tools/render_reference/vice_render_reference \
  --blender /Applications/Blender.app/Contents/MacOS/Blender \
  --baseline tools/render_reference/metal-baseline.json \
  --output build/reference-$(git rev-parse --short HEAD)
```

Use a new output directory for each run. `--scan-cache` points to a reusable SHA-256-verified cache for the Poly Haven scan. `--scene cornell --scene temporal` runs a subset, including the analytic lighting guards. `--analytic-only` runs the original normal-incidence Fresnel, direct diffuse and direct specular fixtures. On machines without native Metal capture, `--generate-only` writes all nine authored fixtures for validation and review. Hosted CI runs fixture generation and tests the report and threshold logic. The native and Cycles image gates run on a Metal workstation.

The M2 Pro engineering target is 1920 × 1080 output at 60 FPS. Add
`--size 1920 1080 --target-fps 60` to a fresh run to gate steady-state
capture-render p95 at 16.67 ms. Qualify the same budget with windowed
presentation and fixed-input gameplay on a representative district.

The checked-in profile uses 320 × 180, 64 fixed-seed CPU Cycles samples per pose, 32 native history warmup frames and 12 translation poses for the temporal sequence. Use `--size` and `--samples` for higher-resolution or lower-variance investigations and capture a matching baseline before comparing results. Every native frame uses the authored clock and explicit exposure. The display check sets bloom and vignette strength to zero, compares presentation to the fitted VICE curve followed by sRGB encoding and leaves scene-linear comparisons unaffected. There is no denoising on the Cycles reference. Keep raw and temporally resolved output when reviewing thin detail.

### Native radiometric regressions

Configure `VICE_RENDER_REFERENCE_PYTHON` with the interpreter from the reference
environment to enable the native Metal CTest. It cooks the analytic controls
through the ordinary player content pipeline. It checks direct diffuse and
specular response, the water Fresnel term, the split-sum LUT endpoint, and
unit-radiance tests for the indexed, forward and probe materials. The white
dielectric checks grazing-angle energy. The colored metal checks that the
shader applies the metal's base color once.

```sh
cmake --preset release -DVICE_RENDER_REFERENCE_PYTHON="$PWD/build/reference-python/bin/python"
cmake --build --preset release --target vice_cli vice_render_reference
ctest --preset release -R vice_native_render_math_tests
```

For failure evidence, invoke `native_regressions.py` with `--vice`, `--capture`
and `--output` pointing to a new directory. Use `--shaders` to repeat the furnace
controls with another revision's material shaders.

## Fixture catalog

| Fixture | Controlled inputs and comparisons |
| --- | --- |
| Materials | Dielectric and metal spheres with known roughness under a common radiance panorama and sun. A sphere with a deterministic normal pattern measures microstructure. |
| Cornell | Opaque red and green walls, two occluding blocks, black environment and one emissive ceiling panel. Inspect color bleed and indirect response in the back wall and shadow regions. |
| Daylight | An architectural canopy and pillars at several depths under a shared daylight panorama and sun. Inspect sunlit pixels, contacts and shadow visibility during a camera hold. |
| Foliage | Seeded dense masked leaf cards with shared alpha and albedo, backlighting and visible ground receivers. Cycles traces indirect light and transmission through overlapping leaf layers. |
| Coverage | Thin opaque bars and a separately masked stripe panel at subpixel frequencies. Compare resolved and raw edge contrast against Cycles. |
| Water | The same three surface patches, stepped beds, submerged markers, extinction parameters, sky and reflected target. Cycles uses a closed dielectric medium and traces local reflection and refraction. VICE applies Beer attenuation to the nearer surface and samples the environment for reflection. |
| Photogrammetry | Poly Haven's Namaqualand Boulder 03 at LOD0, with authored normals, UVs and pinned 1K albedo, normal and roughness maps. Use the signed normal and material views to diagnose filtering and tangent-space discrepancies. [CC0 scan and credits](https://polyhaven.com/a/namaqualand_boulder_03) |
| HDR | An asymmetric HDR panorama and five emission steps at fixed exposure. Check highlight response, exposure and the actual native display transform. |
| Temporal | The coverage fixture translated by 0.017 m per pose, plus an equal-length stationary run. Subtract the Cycles frame-to-frame signal to distinguish valid camera changes from reconstruction error. |

Cycles uses a Principled dielectric or metal for opaque materials. Its leaf approximates hemispherical reflection and transmission with independent closures, using the same leaf silhouette, texture, authored sun and geometry. VICE's masked raster path uses coverage-preserving mips and falls back to cascades for directional visibility. The panorama is a deterministic diffuse daylight or studio source. The daylight fixture can reveal absent distance cues. It does not provide a calibrated volumetric atmosphere match.

## Architectural isolation

Pass `--scene architectural` for the neutral concrete, steel and glass portico. VICE and Cycles read the same mesh data, camera, HDR sky and authored sun. Use 96 or more Cycles samples for visual comparisons in the shaded bay. Cycles traces the dielectric through the closed glass mesh. VICE uses a thin forward blend with angle-dependent reflection from prefiltered probes.

Set `VICE_REFERENCE_DISABLE` to a comma-separated list of `gi`, `gi-history`, `reflections`, `reflection-history`, `ao`, `ray-shadows`, `taa` and `blending`. The ray-shadow setting selects raster cascades. The TAA setting disables jitter and color history blending. It preserves the color output needed by other passes. Run independent processes at the same camera and exposure. For opaque-only diagnostics, the blend control also removes foliage and water that use the blend path.

Set `VICE_REFERENCE_GI_INTERLEAVE=1` to profile the optional alternating diffuse GI trace on the same cooked inputs. It traces one pixel per horizontal pair, switches the selected pixels per row and frame, and reconstructs through the full-size spatial and temporal buffers. Earlier cooked shader packages continue to trace at full rate. Full-rate tracing is the default because interleaving can increase visible variance on shaded surfaces.

The capture view argument selects linear HDR data. Use 1 for base color, 2 for signed normals, 3 for roughness, metallic and material AO in RGB, 4 and 5 for direct diffuse and specular, 6 for directional visibility, 7 and 8 for ray GI and diffuse environment fallback, 9 for ray AO, 10 for specular lighting, 11 for device depth, 12 for total indirect diffuse on indexed PBR, and 13 for the actual ray reflection buffer. Capture diagnostic views after warming beauty frames. For extra buffers, set `VICE_REFERENCE_BUFFERS=1`. The capture saves final motion vectors, the reflection surface guide and the resolved GI buffer when available. Motion Z stores previous view distance and A identifies valid geometry. Resolved GI alpha stores the effective history sample count. Shading uses prefiltered irradiance and AO as a fallback while newly visible surfaces accumulate enough GI samples.

Use the same render resolution for baseline and candidate captures. The reference capture allocates its opaque depth at 32-bit float and the surface guide, radiance and motion textures at 16-bit float per component. It renders directly to the requested target dimensions.

## Read a report

`report.json` records authored-input hashes, fixture settings, Blender and VICE revisions, run hardware, linear RGB MAE and RMSE, luminance bias, gradient error, regional material response, shadow visibility and temporal error. Each scene directory keeps the raw linear RGBA16F, resolved linear RGBA16F, Cycles float EXR, native display PPM and review PNGs. The native timing pass records 60 warm frames without readback. Render time includes CPU encoding and synchronous GPU completion. Metal allocation reports current device allocation sampled after each frame. Process peak RSS is reported separately.

The capture CSV reports CPU residency, preparation and encoding, and main submission wait. Metal GPU time sums completed command buffers submitted during the render, including streaming submissions. Submit wall time includes CPU wait overhead and overlaps the GPU measurement. Geometry bytes are VICE's residency accounting, texture bytes are resident material mip data, and acceleration-structure bytes are reported separately. Metal allocation and process RSS can overlap on unified memory.

### Detailed Metal capture

Set `VICE_METAL_PASS_PROFILE=1` for an offscreen diagnostic capture. On a Metal
device with stage-boundary timestamps, stderr includes rows prefixed
`VICE_METAL_PASS`, followed by tab-separated submission ID, encoder label,
vertex or compute milliseconds, fragment milliseconds, direct draws, encoded
indirect draws, nonempty indirect draws, submitted instances, submitted
triangles and a readback-valid flag. A negative stage time means it was
unavailable. Samples span each encoder stage and can overlap on the GPU.
Triangles count submitted primitives before GPU clipping and rasterization.
A meshlet is an instance of a cluster in this tally.

Detailed capture adds timestamp samples and copies indirect arguments and
visibility counters. Use a second, uninstrumented run for frame-time
comparisons. The frame CSV also exposes BLAS builds and refits, TLAS builds,
refits and reuses, legacy color draw counts and Hi-Z status. Detailed
visibility starts at the resident render-piece count and records frustum and
Hi-Z survivors separately. These are bounds tests. Transparent legacy draws
use their own conservative camera frustum and do not use Hi-Z.

### Native gameplay

Use the staged runtime manifest and content folder with a build that enables Jolt. The capture loads the project's native game module, sends platform key and mouse events, and advances that module, authored physics and presentation on the 120 Hz World clock. Frames are rendered with the hardware backend offscreen. Each CSV row stores the camera position and World ticks.

```sh
mkdir native-walk
vice_render_reference /path/to/staged/vice.runtime.viceproj /path/to/staged/content \
  native-walk 1280 720 24 120 0 1 0 --gameplay input.txt 4
```

Append `--timing-only` to the gameplay command to skip frame image output. Each tape row is `tick key code pressed` or `tick mouse dx dy`. Tick zero is the first update after the camera warmup. Key codes match `vice::platform::Key`, with pressed equal to zero or one. Mouse values are relative deltas. The final argument controls the number of World ticks per captured frame.

Set `VICE_LEGACY_FORWARD_PROFILE=1` in a separate diagnostic run to write `legacy-forward.csv`. Every row records one successfully encoded direct forward draw, with cooked mesh and material IDs, material version and index count. `starts_masked_run` marks a new consecutive mesh, material and environment binding group for the built-in masked foliage shader. These groups describe a potential order-preserving submission reduction. Collect headline timings without this option.

The versioned baseline caps selected HDR and temporal errors and limits drift in shadow, normal and material response. Those bounds guard the measured version's quality. They are not Cycles parity targets. Add `--check-performance` on the baseline hardware and OS to enforce frame-time and memory ceilings. Copy a run's report and logs into the review when changing bounds. If an authored fixture changes, explain the input hash change and establish a new measured baseline.

## Initial renderer findings

- The original ray history paired camera-relative TLAS hits with a world-space projection and compared depth differences in nonlinear device units. It could fetch radiance from a different surface. The history now uses a camera-relative projection and a perspective-relative depth test.
- TAA previously fed projection jitter back into its color history. It now reprojects resolved color using scene motion and keeps the original jittered reprojection for depth validation.
- Inspect opacity coverage and motion separately from roughness and normal maps. Masked and blended surfaces still lack independent temporal motion/depth, local specular rays still use a mirror direction on rough surfaces, and the diffuse path still relies on screen-visible hit radiance. The tests show these gaps along with foliage transmission, water refraction, and the need for dedicated shadow and atmospheric reference work.

## Pavilion quality gate

Use [PAVILION.md](PAVILION.md) for the full native pavilion workflow, matched lighting controls, asset audit and renderer architecture review.

## Progressive cooked-scene reference

Build the CPU reference beside the real-time Metal capture. Both open the
same cooked runtime project and content directory. The progressive tool reads
the World camera, authored lights and mesh instances, the cooked material
textures, and the top level of the selected cooked HDR panorama. It traverses
the geometry independently of Metal or D3D12. The integrator samples glossy
and diffuse scattering, combines environment and scattering samples with
multiple importance sampling, and accumulates scene-linear radiance. It
uses no temporal history, exposure or display transform.

```sh
cmake --build --preset release --target vice_cli vice_render_reference vice_trace_reference
build/release/tools/render_reference/vice_trace_reference \
  "$MANIFEST" "$CONTENT" /absolute/path/to/new-samples 1920 1080 48 8 12 8
```

The numeric arguments after the output path are width, height, samples per
pixel, maximum depth, checkpoint interval and CPU threads. A checkpoint
stores the cumulative beauty estimate. Final files use RGB float32 with
a single ASCII header of width, height and samples, then tightly packed RGB
rows. Direct diffuse and specular are the first surface's light connections.
Indirect lobes are classified by the first scattering event. The
via-transmission buffer attributes energy from any sampled path that crossed
a supported pane. It overlaps the beauty lobes. Sky visibility reports a
cosine-distributed hemispherical open-sky test when looking at an opaque
receiver. It measures a different quantity than short-range ray AO.

Current support covers static indexed opaque PBR and smooth
plane-parallel legacy glass panes with neutral extinction. Directional
lights and VICE's range-limited point light model are supported. The tracer
samples base texture resolution and uses cooked HDR texels. It samples
emissive triangles by area and emission strength, and combines those samples
with BSDF continuation. Full glTF transmission and volumes
require cooked optical parameters. Dynamic skinning, arbitrary shader
graphs, mip footprints, spot lights and participating media require further
work. Unsupported material pipeline variants are rejected. Compare results
at several sample counts before treating noisy interior pixels as ground
truth. Independent Blender output remains the external reference.

Pass `--passes` to external_cycles.py for named scene-linear Cycles layers
in a multilayer EXR. The `--opaque` variant sets Principled transmission to
zero while retaining the original geometry, textures and camera. Use
`--frames` and `--step` for fixed world-X translations on the same path as
VICE's capture tool.

Use `--disable-emission NAME` to measure the transport contribution of a
named imported emitter while holding the rest of the Cycles scene fixed.
This is an ablation control. The VICE reference reads the original cooked
emissive textures and factors.

The real-time diffuse GI trace reads exact constant emission for indexed PBR
hits with a uniform one-texel emissive map. This part of incoming radiance is
available without a previous frame. The history pass can retain a brighter
verified hit rather than adding its emission again. Textured emission,
reflected hit radiance and higher-bounce cache updates still require a
material-aware world-space solution.
