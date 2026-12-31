# Planetary-terrain rendering benchmark

The benchmark is an engine-owned reference workload. Its project source is
generated locally from original procedural assets, so no downloaded scans,
external art packages or Blender build step are required.

## Generate and run

Configure and build VICE with Tools, Player and authored rigid-body support
enabled. From the repository root:

```sh
python scripts/generate_planetary_terrain_benchmark.py
vice project build examples/planetary-terrain-benchmark/planetary-terrain-benchmark.viceproj
```

To run the full 20-capture matrix (four requested quality tiers, five effect
variants each) on the native backend:

```sh
python scripts/run_planetary_terrain_benchmark.py \
  --vice build/tools/vice_cli/vice \
  --capture build/tools/render_reference/vice_render_reference \
  --output build/planetary-terrain-matrix
```

The matrix runner first regenerates the project and builds/stages it with the
VICE CLI. It then captures a deterministic gameplay tape at 2560 × 1440 with
a 0.67 render scale, eight warmup frames and 72 measured frames per
configuration. Use a new output directory for every run. The result contains a
separate `frames.csv` for every tier/variant and one `summary.csv` with
average, p95 and p99 GPU time, average CPU render time, average/peak device
allocation, and average/peak process peak RSS.

For a single controlled run, choose one matrix variant and override its effects
with explicit CLI switches. For example:

```sh
python scripts/run_planetary_terrain_benchmark.py \
  --vice build/tools/vice_cli/vice \
  --capture build/tools/render_reference/vice_render_reference \
  --tier medium --variant baseline --ssr on --ssgi on --upscaler temporal \
  --weather overcast --output build/planetary-terrain-custom
```

The summary records the requested tier, the effective tier reported by the
renderer, and the actual SSR/SSGI/upscaler settings. To cook the project's
GPU-PBR material sources for Metal, configure VICE with DXC and Apple's Metal
Shader Converter available (for example through
`VICE_DXC_EXECUTABLE` and
`VICE_METAL_SHADER_CONVERTER_EXECUTABLE`). The source mesh, textures and
materials themselves are generated locally and do not require external assets.

The capture target runs on Metal on macOS and Direct3D 12 on Windows. The same
project, gameplay module, fixed seed, WorldClock start tick and frame cadence
are used on both backends. GPU timings are backend/device measurements and are
not expected to match across platforms.

For a quick native headless acceptance run:

```sh
python scripts/run_planetary_terrain_benchmark.py \
  --vice build/tools/vice_cli/vice \
  --capture build/tools/render_reference/vice_render_reference \
  --smoke --frames 4 --warmup 0 --width 320 --height 180 \
  --output build/planetary-terrain-smoke
```

On Windows, use the Release executables:

```powershell
python scripts/run_planetary_terrain_benchmark.py `
  --vice build/tools/vice_cli/Release/vice.exe `
  --capture build/tools/render_reference/Release/vice_render_reference.exe `
  --output build/planetary-terrain-matrix
```

## Scene content and deterministic path

The generator authors a north-pole tangent-plane world with 400 opaque
GPU-PBR mesh instances using four distinct original materials, a real
physics-backed vehicle, a broad receiver road pad, a directional sun, and a
64-degree gameplay camera. The prop field is seeded by fixed integer formulas;
it does not use a random source. The generated cube mesh, PPM texels, texture
manifests and GPU-PBR material manifests are first-party fixture assets.

The project game module configures a fresh WorldClock at tick zero and advances
it at the normal fixed 120 Hz gameplay cadence. It moves the camera through a
high fly-over and then a near-ground drive segment, while it drives and brakes
the vehicle on the same deterministic timeline. No wall-clock or operating
system time is read by the path.

A runtime adapter is enabled only for the
`planetary-terrain-benchmark` game target. It constructs the ordinary
`PlanetaryTerrainWorld` controller, streams CPU terrain tiles asynchronously,
uploads the resident cover and submits that cover through
`RuntimeSceneRenderer` every rendered frame. Planetary terrain therefore uses
the shared atmosphere LUTs and the scene's cascaded sun shadows and cloud
shadow inputs. The normal opaque GPU-PBR path provides receivers for SSR,
SSGI and the scene-wide volumetric-cloud composite.

The default weather is the overcast preset. Select the clear-sky variant with
`--weather clear` on the matrix runner, or set
`VICE_PLANETARY_TERRAIN_WEATHER=clear` when launching the player directly.
The renderer's normal quality-tier contract is retained: Low disables
volumetric raymarching, while Medium and above use the tier-specific volumetric
cloud budgets.

## Matrix controls

The five variants are baseline, SSR, SSGI, temporal upscaling, and all-on.
The runner sets the same production environment controls consumed by the
runtime:

| Variable | Baseline | Feature enabled |
|---|---|---|
| `VICE_GAMEPLAY_QUALITY_TIER` | low / medium / high / ultra | Selected tier |
| `VICE_SCREEN_SPACE_REFLECTIONS` | `0` | `1` |
| `VICE_SCREEN_SPACE_DIFFUSE_GI` | `0` | `1` |
| `VICE_UPSCALER` | `spatial` | `temporal` |
| `VICE_RENDER_SCALE` | `0.67` | `0.67` |
| `VICE_PLANETARY_TERRAIN_WEATHER` | `overcast` | `clear` for clear sky |

A requested High or Ultra tier may resolve to Medium on devices without
hardware ray tracing, following VICE's existing gameplay quality policy. The
per-frame `frames.csv` records `effective_quality_tier` alongside the
requested tier in the directory name; do not treat requested High/Ultra as
distinct hardware tiers on such devices. SSR and SSGI are on by default on
Medium, High and Ultra and off on Low (ADR 0053 and ADR 0055). Every benchmark
variant sets both variables explicitly, so the baseline disables them and each
feature column isolates one effect. Their GPU work still depends on actual
GPU-PBR receiver coverage and pass eligibility.

## Telemetry interpretation

`frames.csv` retains the reference-capture render, residency, prepare, encode,
submit and GPU timing columns. `device_allocated_bytes` is the native RHI
device allocation counter; the historical `metal_allocated_bytes` column is
retained as a compatibility alias for existing macOS consumers. The
`process_peak_rss_bytes` field is process peak RSS on macOS and peak working
set on Windows, so compare that field within a platform rather than treating
the OS counters as identical accounting definitions.

The summary reports frame-sample GPU percentiles and both average and peak
memory. Warmup samples are rendered but not written to `frames.csv`. Keep the
resolution, weather, frame count, tier, backend and device fixed when
comparing runs. A capture with unsupported MetalFX temporal support or a
quality tier fallback must be interpreted using its logged runtime result, not
only its requested environment variable.
