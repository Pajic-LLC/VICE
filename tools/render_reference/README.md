# VICE Rendering Reference and Validation Suite

The suite cooks small fixtures through the ordinary VICE project pipeline and renders them with the runtime frame graph on Metal. Blender Cycles reads the same authored triangles, split normals, UVs, texture color spaces, materials, environment, sun and camera. The runner saves scene-linear HDR frames, native lighting inspection buffers, common-transform previews and measurements. The suite has no game project or game code dependencies.

## Focused sky-response checks

For a quick scene-linear check, run `fallback_irradiance_gate.py` and
`foliage_irradiance_gate.py` here with `--vice`, `--capture`, and a fresh
`--output` directory for each. Both use small synthetic scenes and the ordinary
native cook/render path. The first compares GPU PBR, traditional surfaces, and
vertex colors under full, dim, black, and unauthored skies. Unauthored skies
use the runtime procedural atmosphere IBL rather than a constant hemisphere. The second checks
thin leaves transmit sky light from the back without glowing in the dark or
gaining diffuse energy under uniform illumination. Neither gate measures a
particular game's character, materials, or level.

## Run the suite

Use macOS with a hardware Metal device, DXC, Metal Shader Converter, Blender 4.5.2 LTS and Python 3.9 or later. From the VICE root, configure a Release build with `VICE_BUILD_PLAYER` and `VICE_BUILD_TOOLS` enabled. Set `VICE_DXC_EXECUTABLE` and `VICE_METAL_SHADER_CONVERTER_EXECUTABLE` at configure time if they are outside your search path.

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

The checked-in profile uses 320 × 180, 64 fixed-seed CPU Cycles samples per pose, 32 native history warmup frames and 12 translation poses for the temporal sequence. Use `--size` and `--samples` for higher-resolution or lower-variance investigations and capture a matching baseline before comparing results. Every native frame uses the authored clock and explicit exposure. The display check sets bloom and vignette strength to zero, compares presentation to the fitted VICE curve followed by sRGB encoding and leaves scene-linear comparisons unaffected. There is no denoising on the Cycles reference. Keep raw and temporally resolved output when reviewing thin detail.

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

### Comparing full and alternating gameplay samples

The optional `VICE_GAMEPLAY_RENDER_PROFILE=interleaved` keeps the standard
shadow, reflection, resolution and post-processing settings. GI and AO trace
opposite checkerboard phases. Each traces half the eligible receivers per
frame plus the unpaired column for odd widths. AO stores negative values
for missing samples in R32F and removes them from the spatial filter's
denominator. The fallback for an isolated unsupported pixel is open visibility.
Missing AO filter support selects full AO sampling. Use matching player and
cooked kernels. Standard remains the default.

For matched gameplay comparisons, use the same staged project, content,
executable and input tape. Set CAPTURE to vice_render_reference. Use the
Python dependencies in this directory's requirements file.

```sh
for profile in standard interleaved; do
    mkdir "$profile" || exit 1
    VICE_GAMEPLAY_LINEAR=1 VICE_GAMEPLAY_RENDER_PROFILE="$profile" \
        "$CAPTURE" "$MANIFEST" "$CONTENT" "$profile" 1920 1080 12 18 0 1 0 \
        --gameplay "$TAPE" 120 || exit 1
done
python3 compare_gameplay_profiles.py standard interleaved > comparison.json
```

This samples 18 one-second checkpoints. Use a smaller tick stride for
adjacent-frame tests. The report rejects changed sky, camera, world time,
ray instance count or directional ray state. Raw and resolved errors use
scene-linear RGB. Display errors use 8-bit code values. Change error measures
the mean absolute difference between the two luma changes at each pixel.
These are differences relative to standard, not ground-truth errors.
Keep native window timings separate from capture and image readback.

### Quarter sampling and detail checks

Set `VICE_GAMEPLAY_RENDER_PROFILE=quarter` with the matching player and cooked
kernels. Each 2×2 block sends one diffuse ray and one AO ray on opposite
corners, rotating over four frames. Partial blocks clamp the selection per
axis. Missing AO taps are excluded from the wider 7×7 bilateral filter.
Sun visibility, reflections, surface shading and output remain full size.
This mode trades temporal stability and fine indirect detail for GPU time.

Run both comparisons with temporary capture storage. Only CSV and JSON
measurements survive a completed sweep. Use a fresh output directory.

```sh
python3 gameplay_sweep.py "$CAPTURE" "$MANIFEST" "$CONTENT" "$TAPE" motion
python3 gameplay_sweep.py "$CAPTURE" "$MANIFEST" "$CONTENT" "$TAPE" route \
    --warmup 12 --frames 18 --stride 120
```

The default motion sweep advances 20 fixed ticks per image. This simulates
a 6 Hz sampling interval at 120 Hz physics. It does not measure player FPS.
Display edge RMSE compares horizontal and vertical luma differences where
the standard frame changes by at least 16 codes between adjacent pixels.
No qualifying edges yields null. This supplements full-image and center
errors and does not establish physical accuracy.

### World lighting experiments

The point shadow cache is on by default. It compares the projection and
visible light-relative mesh transforms, geometry generations and draw ranges
for each face. Failed submissions invalidate affected faces. To measure reuse,
capture once with VICE_REFERENCE_DISABLE=point-shadow-cache and once with the
variable unset. Compare point_faces_rendered and point_faces_reused in
frames.csv. An empty face must clear when its last caster leaves.

The optional world-space bounce experiment needs the new world trace and
history kernels from the same build. Set VICE_WORLD_RADIANCE=1 at process
startup to opt in. Default GI and reflection dispatches use their existing
kernels and allocate no cache. The experiment still traces the same rays.
It can supply missing diffuse hit radiance when screen reprojection fails.
It cannot replace direct lighting, evaluate unseen light sources or guarantee
view-independent diffuse shading.

Two alternating 131072-slot GPU banks consume 8 MiB. Each cell spans 6.25 cm.
A successful opaque reprojection can seed one sample per hash slot using an
atomic first-writer election. On the next frame the current hit is rebased
into that bank's camera-relative coordinates. A surface tag combines the
persistent instance ID, triangle and side. The stored tag must match and
positions must be within 4 cm. Cached values expire after one frame and never
seed another entry. History invalidation clears the table before reuse.
Winners can vary with GPU scheduling. Hash aliasing, moving geometry,
changing local illumination and view-dependent history are limitations.
Keep this path opt-in pending independent reference checks.

For a fixed profile, use two new capture directories and the same input tape.
Do not enable pass-level profiling while collecting cadence measurements.

```sh
for mode in 0 1; do
    mkdir "world-$mode" || exit 1
    VICE_GAMEPLAY_LINEAR=1 VICE_GAMEPLAY_RENDER_PROFILE=interleaved VICE_WORLD_RADIANCE="$mode" \
        "$CAPTURE" "$MANIFEST" "$CONTENT" "world-$mode" 1920 1080 12 18 0 1 0 \
        --gameplay "$TAPE" 120 || exit 1
done
python3 compare_gameplay_profiles.py world-0 world-1 --reference-profile interleaved --profile interleaved
```

### Fixed gameplay camera for matched material review

Set `VICE_REFERENCE_FIXED_CAMERA` to ten space-separated numbers:
`x y z qx qy qz qw vertical_fov_degrees near far`. Position is VICE world
space, rotation is a unit quaternion, and lens values are validated. Use the normal fixed-tick `--gameplay` tape for each
authored sky, a zero camera step and positive explicit exposure. The
capture keeps gameplay lights and materials, locks exposure adaptation
off, and restores the authored gameplay camera after drawing. Realtime
capture and the player do not use this diagnostic.

The executable reports `VICE fixed camera and exposure contract: 2`
and records the requested pose in each rendered frame's CSV alongside
the active sky and offscreen timings. With `VICE_GAMEPLAY_LINEAR=1`, keep
display and linear buffers as distinct evidence. These samples are not
native-window cadence, nor do they establish visual quality without review.

### Material aerial perspective (native Metal)

Run `python tools/render_reference/aerial_disk_gate.py --tools <build>/tools --out <new-scratch-dir>` with the reference requirements. The neutral black-card comparison isolates the on-axis solar disk from the surrounding aerosol halo at 5 m and 150 m, for material v3 and v4. A fixture-only zero-density shader control checks disable behavior; the visible sky disk must stay unchanged. It checks raw radiance separately from exposure.

### Static hair cards (native Metal)

Run `python tools/render_reference/masked_hair_native_gate.py --vice <cooker> --before <baseline-capture> --after <candidate-capture> --baseline <baseline-source> --blender <Blender> --out <new-directory>`. Use a baseline without the hair-specific shadow route and with the built-in mask-probe motion hook. Checks paired static, moving-camera and moving-object alpha, raw and temporally resolved opaque controls, directional cascade holes, positive/invalid Blender UV, and the opt-in direct-light lobe.

### Inspect a series of gameplay viewpoints

Set `VICE_REFERENCE_CAMERA_LIST` to a text file with exactly one camera per captured frame. Each line contains `x y z qx qy qz qw vertical_fov_degrees near far` in engine coordinates. The quaternion must be normalized. Use fixed-tick gameplay, a zero camera step and positive exposure. Omit `VICE_REFERENCE_FIXED_CAMERA` and `VICE_REFERENCE_REALTIME_SECONDS`. The warmup uses the first pose.

A single scene load serves all viewpoints. Temporal history can survive a cut. Repeat the pose for several frames and inspect the final frame. Use the recorded camera coordinates in frames.csv to check alignment. Test traversal separately with no camera override. Timing-only runs reject a camera list.

#### Isolate foreground material response and shade without contaminating history

For a static fixed-tick gameplay comparison, add
`VICE_REFERENCE_FINAL_FRAME=1` together with the single fixed camera setting. A camera list is deliberately rejected: changing views mid-run does not isolate the history of one pose. Supply
the same sky-only input tape and camera, lens, positive exposure, resolution,
render profile, warmup and frame count in separate processes. Earlier scene
frames remain in beauty mode after any sky selection. The requested lighting
view is applied only on the last frame, so its albedo/debug colors cannot feed
a later diffuse GI or reflection history as if they were scene radiance. Keep
enough beauty frames after the sky changes for history to settle; 24 is a useful
starting check, not a universal convergence threshold.

The capture prints `VICE final frame capture contract: 1` with the final index,
view and exposure. It retains the full frame CSV. View 0 writes final raw and
resolved linear RGB plus a display image. Other views write **raw linear only**;
a TAA-composited display image could mix with beauty history. Read the terminal
frame's sky and pose from the CSV and compare exact build inputs. Don't include
sky, silhouettes, or blended foreground occluders in opaque-surface masks.

Start with view 0 for appearance, 1 (albedo), 3 (roughness, metalness, material
AO), 4 (direct diffuse), 6 (directional visibility), and 12 (total indirect
diffuse on indexed opaque PBR). Add views 7 (traced diffuse), 8 (environment/
probe diffuse), and 9 (ray AO) where indirect dominates the shaded sample.
Compare linear luminance on fixed sunlit and shaded parts of the same matte
material, along with a far and near patch of one nighttime fixture pool.
Directional visibility is not a measurement of spot shadow visibility.
Interpret results before changing any authored lights, material maps or
exposure. This capture mode leaves runtime rendering and defaults unchanged.

### Ground contact: isolate indirect occlusion from directional sunlight

Use new or empty output directories. The contact gate retains the existing
neutral top-down grounded and raised posts and fixed exposure. For gameplay's
balanced profile, compare its full indirect response to AO/GI-off and AO-only
controls without altering the actual game:

```sh
python tools/render_reference/indirect_contact_gate.py \
  --cli build/release/tools/vice_cli/vice \
  --capture build/release/tools/render_reference/vice_render_reference \
  --work /path/to/new-balanced-contact --profile balanced --check
```

Check the direct-light contact separately with an explicit directional sun:

```sh
python tools/render_reference/indirect_contact_gate.py \
  --cli build/release/tools/vice_cli/vice \
  --capture build/release/tools/render_reference/vice_render_reference \
  --work /path/to/new-sun-contact --profile balanced \
  --illumination explicit-sun --sun-contact --check
```

The latter checks **signed, metric bands** below the grounded post, the
separate cast shadow of the floating post, the light-facing sides, and open
floor. Directional visibility and raw direct-diffuse readback must agree,
and AO/GI-on versus off must not change either direct-light measurement.
All comparisons verify the actual reported review profile, directional
shadow path, static camera, World ticks and identical TLAS instance count.
An unavailable/mismatched capture is not a pass. These are neutral fixture
checks, not proof of a particular game scene's appearance or performance.
For actual gameplay A/B, hold the camera, exposure, actor pose and world
revision fixed; capture beauty, directional visibility (6), AO (9), indirect
diffuse (12) and AO-disabled controls using the existing native inspection
path. The per-case capture CSV retains the native timing measurements; one
diagnostic frame is not a performance benchmark. Report matched timing
alongside visual evidence before enabling any additional contact technique.

The [December 27 Metal measurements](evidence/ground-contact/metal-balanced-20261227.json) record both balanced test runs on one fixed engine revision. They show which kinds of visibility were present without adding extra occlusion.

### Stock Lab material: directional contact across cascades

The stock VICE Lab world binds the older V2 `vice_lab_surface.vmat`. Its former depth bias was a fixed normalized offset, so the equivalent receiver displacement increased with the cascade span. The V2 directional receiver now uses the same metric, receiver-plane-corrected 3×3 PCF as the V3/V4 materials. It does not change those newer materials, their AO, the ray-shadow path, or any world's authored lighting.

For a local A/B, supply the original V2 shader from base revision `ec2019d32979d8db9b15df10ec2b0e449675c19e` to `legacy_contact_bias_gate.py --baseline-shader <original.hlsl> --cli <vice> --capture <vice_render_reference> --work <fresh-output>`. The test cooks the shipped Lab material and checker texture in a neutral receiver scene. Open-floor and zero-sun captures isolate direct visibility at the same pixels; the measured grounded, raised and open controls must all pass. This is not a zoo beauty capture.


### Opt-in traced diffuse reception on ordinary opaque forward materials

With the existing V3 material version and stock `vice_surface_vs` vertex entry,
choose `fragment vice_opaque_bounce_fs` only for an opaque surface that should
receive the scene's traced diffuse bounce. It retains the ordinary dielectric
BRDF and metal, normal, roughness and AO maps. It does **not** select skin wrap,
transmission, or a stylized rim. With diffuse GI disabled, an unavailable
receiver guide, or insufficient history it falls back to the stock sky/probe
estimate. Existing `vice_surface_fs`, skin, transparency, and indexed V4
materials are not opted in.

The opt-in records one extra depth-equal guide draw for each visible opted-in
mesh when GI is enabled. It shares the existing opaque normal/roughness guide
and diffuse GI history and creates no additional GI image or ray dispatch
when that path is already active. It is not a free or global quality toggle.
Qualify both appearance and frame cost in the actual consumer before adoption.

Neutral native test (same Metal host for stock and opted in, linear HDR). The current reference host requires Metal; a Windows build or shader cook is not a D3D12 pixel comparison:

```sh
python tools/render_reference/opaque_forward_bounce_gate.py --phase cook --tools build/tools --work /tmp/vice-forward-bounce
python tools/render_reference/opaque_forward_bounce_gate.py --phase capture --tools build/tools --work /tmp/vice-forward-bounce
python tools/render_reference/opaque_forward_bounce_gate.py --phase timing --tools build/tools --work /tmp/vice-forward-bounce
```

For a longer paired cost check, set `--timing-size 1280 720 --timing-frames 64 --timing-blocks 2`
on a fresh timing run. This alternates ABBA/BAAB blocks with 48 warm-up frames per run.
The no-light control explicitly disables airlight on its own global sky: a black panorama
alone does not remove the downward atmospheric ground term. Both stock and receiver
were exactly black across 3,224 receiver pixels on the M2 Pro. With an emissive red floor,
the receiver's 75th-percentile linear HDR RGB was (0.1761, 0.00176, 0.00176); the
stock traced diffuse view stayed black. These are neutral fixture results, not game FPS
or an asset recommendation.
