# ADR 0055: Default screen-space reflections after planetary M2 Pro qualification

Status: Accepted. Updates the default recorded in ADR 0045 and ADR 0053.

## Context

ADR 0053 enabled screen-space diffuse GI by default on Medium and above, but
kept screen-space reflections opt-in based on measurements of light scenes.
In those earlier measurements SSR cost about +2.8 ms at full resolution and
about +0.7 ms at 0.67 scale. The planetary-terrain benchmark from #621 adds a
heavier workload: streamed planetary terrain, 400 GPU-PBR props using four
materials, a vehicle, a receiver deck, and a deterministic fly-over and drive
path.

The measurements below were taken on December 31, 2026 on an Apple M2 Pro with
16 GB, running macOS 27.0.1, on AC power. The Release build was based on main
`eee019fb` plus the two local Metal fixes for the planetary terrain shaders:
building the normal-transform 3x3 matrix from the first three columns, and
using Metal vertex attributes 11 through 13. Those fixes are now merged in
#622. The unmodified build crashed on Metal before rendering.

Each run rendered 2560x1440 output with 8 warmup frames and 72 measured
frames, once per configuration. The benchmark runner explicitly disabled SSR
and SSGI in the baseline and temporal runs, so the +SSR runs isolate SSR. The
Mac load average was about 5 during these measurements, so small differences
between runs should be treated with caution.

The M2 Pro does not meet the engine's hardware ray-tracing requirement, so
High and Ultra resolve to Medium on this machine. SSR at the High and Ultra
full-resolution settings on hardware with ray tracing was not measured.

## Decision

Screen-space reflections are enabled by default on Medium, High and Ultra,
including when the automatic tier selects one of them, and disabled on Low.

`VICE_SCREEN_SPACE_REFLECTIONS` overrides the tier default in either
direction. The values `1`, `true` and `on` force SSR on, including on Low. Any
other value, such as `0`, `false` or `off`, forces SSR off. When set, the
variable also takes precedence over the renderer's diagnostic setting. As
before, SSR runs only when ray-traced reflections are inactive.

MetalFX temporal upscaling remains opt-in through `VICE_UPSCALER=temporal`.
At 0.67 scale it was slower than the native baseline in this scene and nearly
doubled peak process RSS.

## Timing results

Times are in milliseconds. CPU is the `render_ms` column of `frames.csv`.
Peak device memory is the peak Metal device allocation.

| Run | GPU p50 | GPU p95 | CPU p50 | CPU p95 | Peak device mem | Peak RSS | Effective tier |
|---|---|---|---|---|---|---|---|
| Medium overcast baseline (1.0) | 5.12 | 5.62 | 6.25 | 6.88 | 412.7 MiB | 30.0 MiB | medium |
| Medium overcast +SSR (1.0) | 5.61 | 6.01 | 6.67 | 7.16 | 468.9 MiB | 30.7 MiB | medium |
| Medium overcast MetalFX temporal (0.67) | 5.47 | 5.97 | 6.61 | 7.17 | 457.3 MiB | 56.9 MiB | medium |
| Medium clear baseline (1.0) | 4.61 | 4.90 | 5.63 | 5.94 | 412.7 MiB | 31.0 MiB | medium |
| Medium clear +SSR (1.0) | 5.29 | 5.58 | 6.29 | 6.60 | 468.9 MiB | 30.8 MiB | medium |
| Medium clear MetalFX temporal (0.67) | 5.39 | 6.52 | 6.54 | 7.65 | 457.3 MiB | 57.0 MiB | medium |
| Low overcast baseline (1.0) | 3.62 | 4.23 | 4.58 | 5.18 | 377.9 MiB | 31.1 MiB | low |
| High overcast baseline (1.0) | 4.90 | 5.11 | 5.89 | 6.12 | 412.7 MiB | 30.4 MiB | medium |

## Summary CSV data

These are the aggregated values written to each run's `summary.csv`.

| Run | SSR | SSGI | Volumetric clouds | Upscaler | Frames | GPU avg | GPU p95 | GPU p99 | CPU render avg |
|---|---|---|---|---|---|---|---|---|---|
| Medium overcast baseline (1.0) | 0 | 0 | 1 | spatial | 72 | 4.86 | 5.62 | 5.89 | 6.06 |
| Medium overcast +SSR (1.0) | 1 | 0 | 1 | spatial | 72 | 5.24 | 6.01 | 6.23 | 6.32 |
| Medium overcast MetalFX temporal (0.67) | 0 | 0 | 1 | temporal | 72 | 5.40 | 5.97 | 7.05 | 6.56 |
| Medium clear baseline (1.0) | 0 | 0 | 1 | spatial | 72 | 4.39 | 4.90 | 5.17 | 5.41 |
| Medium clear +SSR (1.0) | 1 | 0 | 1 | spatial | 72 | 4.94 | 5.58 | 5.87 | 5.94 |
| Medium clear MetalFX temporal (0.67) | 0 | 0 | 1 | temporal | 72 | 5.42 | 6.52 | 6.70 | 6.56 |
| Low overcast baseline (1.0) | 0 | 0 | 0 | spatial | 72 | 3.51 | 4.23 | 4.39 | 4.48 |
| High overcast baseline (1.0) | 0 | 0 | 1 | spatial | 72 | 4.63 | 5.11 | 5.17 | 5.63 |

## Analysis

- SSR at full resolution added 0.49 ms to GPU p50 overcast (0.39 ms average) and 0.68 ms to GPU p50 clear (0.55 ms average). It added about 56 MiB of peak device memory, from 412.7 to 468.9 MiB.
- With SSR, Medium GPU p95 was 6.01 ms overcast and 5.58 ms clear, well within the 16.6 ms budget for 60 fps.
- MetalFX temporal at 0.67 scale added 0.36 ms to GPU p50 overcast and 0.78 ms clear compared with the native baseline. Peak RSS rose from about 30 to about 57 MiB.
- Low disabled volumetric clouds. Requested High resolved to effective Medium, and the summary recorded that effective tier.
- The default configuration now runs both SSR and SSGI on Medium and above. Their combined cost on this planetary scene was not measured separately in this run.
