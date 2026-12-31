# ADR 0054: Deterministic planetary-terrain rendering benchmark

- Status: Accepted
- Date: 2026-12-31
- Owners: VICE Runtime and Rendering

## Context

The M2 Pro 16 GB qualification matrix needs a heavy, repeatable scene that
exercises the real planetary terrain, weather, atmosphere, sun-shadow and
opaque GPU-PBR paths together. The existing rendering fixtures are small, and
the `PlanetaryTerrainWorld` streaming controller was previously constructed
only by tests. A benchmark must run through both the ordinary player and
`vice_render_reference` without borrowing game-repository assets or relying on
external art and DCC tooling.

The reference tool already captures authored gameplay projects and emits
`frames.csv`, including render wall time, GPU completion time, render pass
timings and device allocation. However, its timing-only path rejected a
camera list and its platform-specific implementation only accepted Metal.

## Decision

### Engine-owned project and assets

The benchmark project is generated under
`examples/planetary-terrain-benchmark` by
`scripts/generate_planetary_terrain_benchmark.py`. The generator authors a
first-party cube mesh, four GPU-PBR materials and their one-pixel PPM source
textures. It creates a 20 × 20 deterministic prop field (400 opaque mesh
instances), a receiver platform, a production vehicle body and a directional
sun. No external asset URL, Blender invocation, game-repository reference or
floating dependency pin is required.

The project manifest owns the astronomy profile. Its game target is the
stable opt-in identifier `planetary-terrain-benchmark`; unrelated projects
do not allocate the terrain streamer or change their weather state.

### Normal runtime terrain path

`PlanetaryTerrainBenchmarkScene` is an engine runtime adapter constructed by
both the native player and `vice_render_reference` when the project game
target matches. It owns a scheduler and the regular `PlanetaryTerrainWorld`
controller. Each frame it reads the primary camera pose, lens and WorldClock,
updates screen-space LOD, asynchronous tile streaming and GPU residency, then
submits the resident draw cover through `RuntimeSceneRenderer`.

The adapter does not replace the scene frame graph or create a second terrain
renderer. The existing planetary terrain pass consumes the shared
scene-owned atmosphere LUT cache and the scene's sun-shadow, cloud-shadow and
volumetric-cloud resources. Ordinary GPU-PBR opaque instances remain in the
normal opaque path, so depth, SSR and SSGI see real receivers and the shared
cloud composite remains depth-aware.

### Weather, clock and camera determinism

The generated World starts at WorldClock tick zero. The game module configures
the clock at the standard fixed 120 Hz gameplay cadence. The camera path and
vehicle controls are derived only from WorldClock ticks. The camera descends
from a high fly-over into a near-ground drive segment; the vehicle follows a
fixed throttle/steer/brake sequence. There is no random seed or wall-clock
input in the placement or camera calculations.

Overcast is the default weather preset and exercises the volumetric cloud
path on tiers where volumetric raymarching is enabled. The
`VICE_PLANETARY_TERRAIN_WEATHER=clear` preset provides a clear-sky comparison.
The runtime quality policy is not bypassed: Low uses the analytic weather
fallback without volumetric raymarching, and Medium/High/Ultra use their
existing cloud quality budgets.

### Capture and matrix

`vice_render_reference` accepts a timing-only camera path and keeps its
ordinary per-frame output. The capture backend must match the native platform:
Metal on macOS, Direct3D 12 on Windows. Windows peak process working set and
macOS `ru_maxrss` are recorded as process memory. The generic
`device_allocated_bytes` field is added; the older
`metal_allocated_bytes` column remains as a compatibility alias.

`scripts/run_planetary_terrain_benchmark.py` builds the project with the VICE
CLI and runs the full four-tier by five-variant matrix:

1. baseline,
2. +SSR,
3. +SSGI,
4. +temporal upscaler,
5. all-on.

Each run writes its native `frames.csv`. One `summary.csv` aggregates average,
p95 and p99 GPU milliseconds, average render milliseconds, and average/peak
device and process memory. It supports a short headless smoke mode for CI.
CI builds and runs that smoke path on macOS ARM64 and Windows x64.

The renderer's existing hardware policy remains authoritative. A request for
High or Ultra can resolve to Medium on a device without hardware ray tracing;
the requested tier in the matrix directory name must not be mistaken for the
effective tier. The per-frame telemetry records the effective tier.

## Consequences and known limits

- The workload is an engine stress fixture, not a content benchmark for a
  shipped game. Its 400 box-based props are original, repeatable opaque
  receivers; they are intentionally not photogrammetry or production vehicle
  art.
- The default weather uses the existing overcast preset. The clear preset is
  useful as a controlled reference but does not exercise volumetric cloud
  cost.
- Low tier intentionally omits volumetric raymarching under the existing
  runtime quality contract.
- Hardware without the engine's ray-tracing feature set may resolve High and
  Ultra to Medium. The matrix preserves the request but reports the effective
  tier in `frames.csv`.
- `process_peak_rss_bytes` measures macOS peak RSS and Windows peak working
  set; it is platform-local evidence, not identical cross-platform accounting.
- GPU time is meaningful only for the same backend, driver, device, resolution,
  weather, warmup and frame count. Native Metal and D3D12 values are not
  cross-platform comparisons.
