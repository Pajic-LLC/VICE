# VICE architectural quality gate

The pavilion is a standalone engine scene with a shaded lounge, a sunlit terrace, a clerestory, coated glazing and finished metal. Its bench, bronze frame and terracotta screen exercise narrow geometry at eye height. The geometry uses evaluated Blender bevels, metre-scale UVs and separately authored glazing thickness. The library includes a modeled leather chair, inlaid table, two botanical models and scanned material inputs. The [download lock](pavilion-assets.json) pins the exact 2K source files. The external assets are CC0. [Plants and furniture](https://polyhaven.com/models), [concrete](https://polyhaven.com/a/smooth_concrete_floor), [mineral plaster](https://polyhaven.com/a/white_plaster_02).

## Run

Use the production project cooker and the native Metal capture binary described in [the suite README](README.md).

```sh
export VICE_DXC=/path/to/dxc
python tools/render_reference/run.py \
  --scene pavilion --size 1280 720 --samples 160 --warmup 36 \
  --vice build/release/tools/vice_cli/vice \
  --capture build/release/tools/render_reference/vice_render_reference \
  --blender /Applications/Blender.app/Contents/MacOS/Blender \
  --scan-cache build/reference-inputs --output build/pavilion \
  --pavilion-probe --save-pavilion-blend

python tools/render_reference/pavilion_checks.py build/pavilion/pavilion build/pavilion-ablation \
  --vice build/release/tools/vice_cli/vice \
  --capture build/release/tools/render_reference/vice_render_reference --streamed
```

The VICE PNG copies the native display buffer. The Cycles preview applies the same fixed exposure and display transfer to the reference EXR. The camera and scene inputs are shared. The reference uses a fixed exposure with bloom, vignette and motion blur disabled in the presented images. The sky is generated from Blender's Nishita atmosphere with a separate authored sun for both renderers. Its HDR image stores directional radiance. Local HDR maps contain a scene-space Cycles bake taken from the center of a reflection volume. Neither map contains an eye-view background plate. The saved .blend is packed and editable. VICE renders live geometry through the normal world and lighting passes.

## Native evidence and gate decision

The pavilion remains below the visual gate. The captures show a dark, sparse interior, unstable fine foliage and rails, and a different transmission response through the glass. The comparison exposes these differences at eye height. Neither a successful cook nor a low average image error is a visual pass.

- The dense cook retained all 750,448 triangles across 46 meshes. Every staged index, position, and primary UV matched the written source. Unit-normal rounding stayed within 1.2 × 10⁻⁷ per component. The instrumented Metal forward pass submitted 750,448 triangles from this pose. These checks apply to this fixture's static handoff.
- At 1280×720 on Apple M2 Pro, median render time was 27.69 ms with a 30.06 ms p95 over 60 warm samples. The separate 24-frame eye-height translation had a 29.35 ms median. One masked plant routed the directional light to raster cascades. No directional rays were executed in this capture.
- The updated view-space depth rule reduced mean frame-to-frame error from 0.00372 to 0.00355 scene-linear luma against the separate 2× raster motion control. The glazing crop improved from 0.00686 to 0.00590 and the furniture crop rose from 0.00231 to 0.00251. The oversampled control uses the same renderer with color TAA disabled, so it is a reconstruction control with remaining lighting-sampling differences.
- The baked local volume reduced the soffit and glazing error slightly against Cycles. It raised the full-frame linear RGB mean absolute error slightly. It establishes that the GPU-driven path can consume scene-space radiance. The volume is an optional fixed-lighting control and the result still needs dynamic hit lighting.
- Staging the screen, one chair and a botanical mesh through v7 did not produce a material image change from the held camera. Cluster candidates fell from 400 to 360, with no instances reported in the active virtual geometry path. Median time was 29.29 ms. This is a staging control. It provides no coverage of forced page eviction or district LOD transitions. The all-streamed cook was stopped while it was still building proxies after more than three minutes.
- The existing staged Redland game module completed a nine-second gameplay capture on the changed runtime. The camera moved 22.7 m between the first and last recorded samples. Brickell and Hialeah's VICE pin were left in place.

[Native VICE](evidence/pavilion/vice-native.png), [Blender Cycles](evidence/pavilion/blender-cycles.png), [native camera translation](evidence/pavilion/vice-camera-motion.png), [sky-only control](evidence/pavilion/vice-sky-only.png), [capture measurements](evidence/pavilion/measurements.json).

## Foliage coverage and shadow controls

VICE accumulates blended coverage in the alpha channel of its scene-linear HDR target. Opaque scene passes write only RGB. TAA reads current and reprojected coverage to lower color-history weight where the blended layer and the opaque motion field disagree. The treatment also sees trailing pixels with historical coverage. It uses one extra history sample in mixed frames and leaves tone mapping unchanged. Offscreen isolation accepts `VICE_REFERENCE_DISABLE=reactive-transparency`. [Reactive mask background](https://gpuopen.com/download/AMD_FidelityFX_Super_Resolution_3-Overview_and_Integration.pdf).

With the same camera, art, executable and 24 native frames at 1280×720, this reduced the foreground plant's motion error against the 2× native control from 0.00600 to 0.00499 scene-linear luma. The whole-frame result changed from 0.00355 to 0.00345. Raw HDR captured 133,971 covered pixels at the sampled moving frame and zero in the opaque-only control. A separate 40-frame run measured 23.95 ms median with the reactive resolve and 23.05 ms with the resolve disabled. The control includes differences from native ray sampling. Its values cannot establish exact transparency motion or photorealism. [Same pose with the coverage resolve disabled](evidence/foliage/control-motion.png), [enabled](evidence/foliage/reactive-motion.png).

Append `--pavilion-geometric-leaves` to the pavilion command to bake opacity contours into indexed leaf geometry. Only mixed regions of the UV atlas subdivide. The rest reuse the original triangles. Cycles and VICE read the resulting same outlines. The variant uses opaque indexed PBR and changes leaf transmission. It exists as a control for the shadow path and its costs.

| 1280×720 on M2 Pro, 60 warm frames | Masked foliage | Baked outlines |
| --- | ---: | ---: |
| Placed triangles in the four plants' leaf meshes | 427,600 | 2,784,892 |
| Frames with active directional rays | 0 | 60 |
| Median render time | 23.36 ms | 31.61 ms |
| p95 render time | 26.55 ms | 34.02 ms |
| Metal allocation | 0.83 GiB | 1.59 GiB |

The contour bake makes the shadow-path dependency measurable. Its triangle, time and memory costs leave it as an opt-in test. Masked plants still choose cascades by default. Accurate coverage in ray shadows, separate transparent motion, convincing foliage shading and glass remain open. The latest Redland smoke walked 22.7 metres on the changed runtime. The pavilion still falls short of the visual gate. [Baked-outline motion capture](evidence/foliage/geometric-leaves-motion.png), [measurements](evidence/foliage/measurements.json).

## Architecture audit

| Stage | What VICE does today | What's needed for production fidelity |
| --- | --- | --- |
| Asset authoring and handoff | The general glTF stage preserves the primary mapped UV, split normals, topology and static transform metadata. The pavilion records each original glTF primitive and checks its staged triangle count and vertex streams. Blender and VICE share the packed linear roughness channels and the declared sRGB color maps. The previous comparison picked Blender color spaces based on a file name. The pavilion also restores the separately published foliage opacity. | Verify evaluated topology and UVs before every cook. Add a tangent contract with authored MikkTSpace and a path for additional UVs or layered materials. Require geometry, texture and silhouette review for production submissions. |
| Mesh and image residency | Dense geometry keeps the authored index stream. Streamed virtual geometry uses proxies and leaf pages behind visibility and residency decisions. Authored texture sizes and mip intent go through offline cooking, which handles sRGB mips in linear light. Repeat-addressed virtual pages reconstruct an isotropic footprint even when the author requests anisotropy. | Record submitted raster and ray detail separately at fixed projected error and memory budgets. Add anisotropic virtual footprints and a calibrated normal-mip and roughness treatment. Test with grazing paving, thin rails and moving foliage. [Nanite technical comparison](https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-technical-details). |
| Native lighting and material response | Indexed forward PBR uses directional and local lights, a perspective depth prepass and a separate signed-normal/roughness guide. The bounded light list and normalized intensities are adequate for the matched fixture. Local opaque probes formerly had no bound samples. The indexed path now consumes up to two spatial radiance volumes and evaluates their weighting per pixel. | Scale beyond globally selected slots with spatially clustered probe lists and stable transitions. Calibrate the direct and atmospheric light units, supported areas and intensity mapping. Test camera exposure from shaded interiors to daylight using measurable illuminance and EV100. [Exposure reference](https://dev.epicgames.com/documentation/en-us/unreal-engine/auto-exposure-in-unreal-engine). |
| Indirect diffuse and reflection | Rays intersect off-screen geometry, but previously visible HDR color is the only dynamic radiance source at an opaque hit. Missing history is common in deep shade and behind camera occlusion. Local volumes now replace a bounded share of indirect lighting and reflection within their authored boxes and remain available through disocclusion. | Implement a world-space dynamic hit-radiance cache with invalidation and visibility. Static probe boxes still leak at geometry boundaries and need a new bake after daylight or construction changes. Rough and multilayer specular need lobe sampling, independent history and refraction. [Lumen hit lighting and surface cache](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-technical-details-in-unreal-engine). |
| Directional shadows and foliage | A fully opaque scene can trace the sun disc. A masked caster selects cascades for the whole sun path. Thin leaves and legacy blended surfaces still have coverage and motion limits. | Evaluate alpha-aware ray visibility or independent coverage-aware shadow composition. Stabilize penumbras and contact features in the signal before they reach color TAA. Add transmission and per-material foliage diagnostics. [Production shadow techniques](https://dev.epicgames.com/documentation/en-us/unreal-engine/shadowing-in-unreal-engine). |
| Temporal resolve and transparency | Native resolution TAA uses motion, Catmull–Rom history sampling and the current color neighborhood. The update rejects opaque history in view-space metres using the receiver's previous projected distance. Legacy masked receivers without a motion sample still use current view depth as a fallback. Transparent color still inherits the underlying opaque motion. | Add explicit transparent and alpha-tested coverage, reactive history weighting, and visibility-based per-effect histories. Quantify ghosting against matched camera steps and rotations before tuning any upscaler. [Temporal Super Resolution](https://dev.epicgames.com/documentation/en-us/unreal-engine/temporal-super-resolution-in-unreal-engine), [NRD signal requirements](https://github.com/NVIDIA-RTX/NRD). |
| Frame scheduling | Capture renders at the requested size and waits for GPU completion. The renderer has culling, indirect batches and separate Metal/D3D12 backends. Runtime timing includes a per-frame synchronization point. | Profile real swapchain scheduling with explicit lifetimes and multiple frames in flight. Make readback optional in diagnostic modes, then budget passes separately under scene and streaming pressure. Benchmark at native 1080p or above before adopting temporal upscaling. |

The forward PBR and native resource infrastructure can be retained. The dynamic transport architecture, shadow treatment for mixed coverage, temporal visibility and frame scheduling are material production blockers. The current static local-probe implementation is a useful architecture control at fixed lighting. It does not prove dynamic open-world parity. Keep Brickell expansion gated until a visually approved benchmark can sustain a representative native camera path and frame budget.
