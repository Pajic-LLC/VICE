# VICE hybrid light transport

Blender Cycles is the visual reference for matched inputs. The Khronos
fixtures test glTF semantics. Analytic fixtures isolate exact equations and
conservation. The renderer and prospective progressive mode consume the same
authoritative World, materials, lights and camera. Independent shading
references expose errors that CPU and GPU paths might otherwise share.
[Blender Cycles](https://docs.blender.org/manual/en/4.5/render/cycles/index.html) ·
[Khronos Sample Renderer](https://github.com/KhronosGroup/glTF-Sample-Renderer)

## Real-time rendering design

1. Keep raster primary visibility. Resolve ray hits against shared VICE mesh
   and material records using stable instance, primitive and material IDs,
   barycentrics, authored tangent frames and texture footprints. Tag opacity
   coverage and dielectric boundary sides at intersection time. Budget
   immutable geometry, transformed instances and skinned geometry separately.
   Reuse acceleration structures across compatible deformation where supported.
2. Prototype visibility-aware dynamic irradiance probes for diffuse transport.
   Place probes in scrolling grids, with finer cells in partitioned interiors.
   Trace probes against world geometry and store directional irradiance and
   hit-distance moments. Seed from emission and shadowed direct light. Feed
   back the previous world-cache iteration at secondary hits to propagate
   indirect bounces. Update dirty regions after light or geometry changes and
   prioritize newly exposed cells. Validate leakage through thin walls, camera
   cuts and response to switched lights. [DDGI](https://jcgt.org/published/0008/02/01/) ·
   [Production probe scaling](https://jcgt.org/published/0010/02/01/)
3. Sample GGX visible normals for reflected and transmitted rays. Keep sharp
   specular paths tied to world geometry and hit materials. Compare direct hit
   shading with directional radiance caching at rough hit footprints, using
   a Lumen-style surface cache as a reference. Evaluate ReSTIR GI after the
   material and history tests pass, comparing variance, latency and memory
   with the probe and hit-lighting path. [GGX sampling](https://jcgt.org/published/0007/04/01/) ·
   [Lumen](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-technical-details-in-unreal-engine) ·
   [ReSTIR GI](https://research.nvidia.com/publication/2021-06_restir-gi-path-resampling-real-time-path-tracing)
4. Track ordered thin and volumetric interfaces, including entering and exiting
   medium indices and travel distance. Apply dielectric Fresnel, Snell
   refraction and Beer–Lambert extinction in scene-linear units. Distinguish
   cutout coverage, blended coverage and transmission. Validate total
   internal reflection, colored extinction, rough transmission and layered
   visibility before admitting the Khronos assets. [Khronos PBR extensions](https://www.khronos.org/gltf/pbr) ·
   [Dielectric BSDF](https://www.pbr-book.org/4ed/Reflection_Models/Dielectric_BSDF)
5. Keep diffuse, specular and transmission signals independent through
   reconstruction. Reject history using motion, view depth, normals, material
   identity, reactive coverage and hit distance. Guide filtering with luminance
   moments. Measure reacquisition after disocclusion. Evaluate MetalFX temporal
   after validating the lower-resolution color, motion and depth inputs.
   Keep a backend-independent reconstruction contract for Windows.
   [SVGF](https://diglib.eg.org/handle/10.1145/3105762-3105770) ·
   [MetalFX](https://developer.apple.com/documentation/metalfx)

The M2 Pro belongs to Apple8. Metal inline intersection queries work on this
device. Apple9 introduced dedicated ray-tracing acceleration. Keep a full
quality profile and give lower tiers explicit ray, probe update, effect
resolution and history budgets. Use Metal GPU counters or System Trace
to measure occupancy, bandwidth, overlap and synchronization separately
from uninstrumented frame measurements. [Metal GPU feature tables](https://developer.apple.com/metal/Metal-Feature-Set-Tables.pdf) ·
[Apple GPU performance counters](https://developer.apple.com/documentation/xcode/analyzing-apple-gpu-performance-using-counter-statistics)

## Progressive reference mode

Prototype an optional mode in the VICE capture tool. A portable CPU integrator
can reuse VICE's cooked scene data and provide a first reference on Metal and
D3D12 systems. Use fixed-seed progressive accumulation, light and BSDF
importance sampling, multiple importance sampling, throughput-aware Russian
roulette, and medium-aware path state. Reset accumulation when transport inputs
change. Export raw scene-linear EXRs, sample counts and separated lighting
components. Compare convergence against Cycles before attempting a GPU mode.
pbrt-v4 and Open Image Denoise are Apache-licensed candidates for cross-checking
the integrator and evaluating offline denoising, respectively.
[pbrt-v4 guide](https://pbrt.org/users-guide-v4) ·
[pbrt-v4 license](https://github.com/mmp/pbrt-v4/blob/master/LICENSE.txt) ·
[Open Image Denoise](https://github.com/RenderKit/oidn)

## Asset and color contracts

- Extend VICE's cgltf intake with authored tangents, UVs and samplers per
  binding, coverage and exact material channel semantics. Add true glTF
  instance accessors, morph streams and animation support. Keep meshoptimizer
  behind the cooker API and qualify further conditioning with streamed cells.
  [cgltf license](https://github.com/jkuhlmann/cgltf/blob/master/LICENSE) ·
  [meshoptimizer license](https://github.com/zeux/meshoptimizer/blob/master/LICENSE.md) ·
  [Khronos instance extension](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Vendor/EXT_mesh_gpu_instancing)
- Evaluate OpenUSD in the cooker for composed units, nodes, variants, asset
  bindings, point instancers and UsdSkel. Translate a defined MaterialX subset
  to VICE closures and report graph conversions or bakes. OpenUSD uses TOST 1.0
  and MaterialX uses Apache 2.0. [OpenUSD license](https://github.com/PixarAnimationStudios/OpenUSD/blob/release/LICENSE.txt) ·
  [MaterialX license](https://github.com/AcademySoftwareFoundation/MaterialX/blob/main/LICENSE)
- Share GPU-skinned and morphed vertex results across depth, shadows, motion
  and ray geometry. Scale palette updates and BLAS work across crowd counts.
  Qualify skin diffusion, strand or card hair, cloth grazing response and
  leaf transmission under direct light, ambient light, motion and occlusion.
- Use declared scene-linear primaries. Separate texture color and data
  decoding. Calibrate lights, exposure in EV100, reference gray patches and HDR
  output. Evaluate OpenColorIO for reproducible review transforms between
  Blender, USD and VICE. [OpenColorIO](https://opencolorio.org/) ·
  [OpenColorIO license](https://github.com/AcademySoftwareFoundation/OpenColorIO/blob/main/LICENSE)

## Integration gate

Graduate from analytic controls to sparse assets, dense scans, complex interiors,
Brickell and adjoining cells with crowds and streaming. Retain same-source
Cycles captures and Khronos semantic fixtures. Measure important crops and
motion in scene-linear space, including camera cuts, the first visible frame,
layered materials and light changes. Record internal resolution and quality
profile on every run.

The M2 Pro target is 16.67 ms frame-time p95 at 1920 × 1080 output. Native
gameplay admission includes simulation, warm and cold streaming and windowed
presentation. Track draw submission, AS builds and refits, residency and pass
times to explain regressions. Qualify transport, temporal stability, production
asset fidelity and performance before adopting the VICE revision in CRASHOUT
and replacing Brickell production assets.
