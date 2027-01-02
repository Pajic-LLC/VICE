# Reality Matrix macOS ARM64 evidence run

The hosted macOS CI verifies compilation and tests, but its timings are not a substitute for a measurement on the target M2 Pro. This runner collects reproducible local evidence from an Apple Silicon Mac.

## Run

From a clean checkout of the Reality Matrix branch:

```sh
python3 scripts/run_reality_matrix_m2pro_validation.py
```

By default it configures the Release preset, builds the native night-sky, water-surface and Metal pipeline tests plus the developer CLI/reference capture tool, runs those three native tests, copies the generated PPM sky witnesses, and runs the existing Medium-tier planetary-terrain GPU benchmark matrix (five variants, 72 measured frames per variant after warmup, 1280x720 output scale 0.67).

The output folder includes:

- `hardware-and-build.json`: CPU model, RAM, OS, engine commit and run settings.
- `sky-witnesses/`: real Metal-rendered day, lunar-night and rainbow frames.
- `gameplay-gpu-matrix/summary.csv` and per-variant frame telemetry: GPU mean/p95/p99, render time and device/process memory.

To run a more complete quality-tier sweep:

```sh
python3 scripts/run_reality_matrix_m2pro_validation.py --tier all --frames 120
```

To avoid the cooked gameplay benchmark when shader-cooker dependencies are unavailable, run native tests and sky captures only:

```sh
python3 scripts/run_reality_matrix_m2pro_validation.py --no-gameplay-benchmark
```

Optional gameplay image readback is enabled with `--capture-images`; it increases disk and memory use and is not enabled by default.

## Interpretation

Keep the generated directory with the engine SHA and hardware JSON. Compare results only against runs made with the same engine commit, Mac model, resolution, quality tier, weather and benchmark variant. Do not infer a performance improvement from CI runner timings or from a different Mac model. This benchmark measures the existing planetary-terrain gameplay workload; the separate sky witnesses provide visual evidence for the Reality Matrix sky and atmospheric optics. No M2 Pro parity claim is valid until the generated images and timing CSVs have been reviewed.
