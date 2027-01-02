#!/usr/bin/env python3
"""Build and run the fixed planetary-terrain gameplay benchmark matrix."""

from __future__ import annotations

import argparse
import csv
import json
import math
import os
from pathlib import Path
import shutil
import statistics
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT / "examples" / "planetary-terrain-benchmark" / "planetary-terrain-benchmark.viceproj"
GENERATOR = ROOT / "scripts" / "generate_planetary_terrain_benchmark.py"
TIERS = ("low", "medium", "high", "ultra")
SCENARIOS = (
    ("baseline", "0", "0", "spatial"),
    ("ssr", "1", "0", "spatial"),
    ("ssgi", "0", "1", "spatial"),
    ("temporal", "0", "0", "temporal"),
    ("all_on", "1", "1", "temporal"),
)
SUMMARY_FIELDS = (
    "tier", "effective_tier", "variant", "weather", "ssr_enabled", "ssgi_enabled", "volumetric_clouds", "upscaler", "render_scale", "frames",
    "avg_gpu_ms", "p95_gpu_ms", "p99_gpu_ms", "avg_render_ms",
    "avg_device_memory_bytes", "peak_device_memory_bytes",
    "avg_process_peak_rss_bytes", "peak_process_peak_rss_bytes",
)


def percentile(values: list[float], percent: float) -> float:
    if not values:
        raise ValueError("Cannot calculate a percentile from an empty sample")
    ordered = sorted(values)
    position = (len(ordered) - 1) * percent
    low = math.floor(position)
    high = math.ceil(position)
    if low == high:
        return ordered[low]
    return ordered[low] + (ordered[high] - ordered[low]) * (position - low)


def capture_mode_options(capture_images: bool) -> tuple[list[str], dict[str, str]]:
    """Select a safe default (telemetry-only) or explicit image readback mode."""
    if capture_images:
        return [], {"VICE_GAMEPLAY_LINEAR": "1"}
    return ["--timing-only"], {}


def run(command: list[str], *, env: dict[str, str] | None = None) -> subprocess.CompletedProcess[str]:
    print("+", subprocess.list2cmdline(command), flush=True)
    return subprocess.run(
        command, cwd=ROOT, env=env, text=True,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=True,
    )


def build_project(vice: Path, manifest: Path) -> tuple[Path, Path]:
    result = run([str(vice), "project", "build", str(manifest)])
    try:
        response = json.loads(result.stdout)
        data = response["data"]
        runtime_manifest = Path(data["runtime_manifest"])
        runtime_content = Path(data["runtime_content_root"])
    except (json.JSONDecodeError, KeyError, TypeError) as error:
        raise RuntimeError("VICE project build did not return runtime paths: " + result.stdout) from error
    if not runtime_manifest.is_file() or not runtime_content.is_dir():
        raise RuntimeError(
            f"Project build succeeded but staged files are missing: {runtime_manifest}, {runtime_content}"
        )
    print(f"Built project runtime: {runtime_manifest}")
    return runtime_manifest, runtime_content


def summarize_frames(frames_csv: Path) -> dict[str, float | int | str]:
    with frames_csv.open(newline="", encoding="utf-8") as stream:
        rows = list(csv.DictReader(stream))
    if not rows:
        raise RuntimeError(f"Capture produced no frame samples: {frames_csv}")

    def numeric(row: dict[str, str], name: str, alternate: str | None = None) -> float:
        value = row.get(name, "")
        if not value and alternate:
            value = row.get(alternate, "")
        if not value:
            raise RuntimeError(f"{frames_csv} is missing the {name} metric")
        return float(value)

    gpu = [numeric(row, "gpu_ms") for row in rows]
    render = [numeric(row, "render_ms") for row in rows]
    device = [
        numeric(row, "device_allocated_bytes", "metal_allocated_bytes")
        for row in rows
    ]
    process = [numeric(row, "process_peak_rss_bytes") for row in rows]
    def stable_flag(name: str) -> str:
        values = {row.get(name, "") for row in rows}
        if len(values) != 1 or not next(iter(values)):
            raise RuntimeError(f"{frames_csv} does not report a stable {name} setting")
        value = next(iter(values)).strip().lower()
        if value not in ("0", "1", "false", "true"):
            raise RuntimeError(f"{frames_csv} reports an invalid {name} setting: {value}")
        return "1" if value in ("1", "true") else "0"

    effective_tiers = {row.get("effective_quality_tier", "") for row in rows}
    if len(effective_tiers) != 1 or not next(iter(effective_tiers)):
        raise RuntimeError(f"{frames_csv} does not report one stable effective quality tier")
    return {
        "effective_tier": next(iter(effective_tiers)),
        "ssr_enabled": stable_flag("ssr_enabled"),
        "ssgi_enabled": stable_flag("ssgi_enabled"),
        "volumetric_clouds": stable_flag("volumetric_clouds"),
        "frames": len(rows),
        "avg_gpu_ms": statistics.fmean(gpu),
        "p95_gpu_ms": percentile(gpu, 0.95),
        "p99_gpu_ms": percentile(gpu, 0.99),
        "avg_render_ms": statistics.fmean(render),
        "avg_device_memory_bytes": statistics.fmean(device),
        "peak_device_memory_bytes": max(device),
        "avg_process_peak_rss_bytes": statistics.fmean(process),
        "peak_process_peak_rss_bytes": max(process),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vice", type=Path, required=True, help="Built VICE developer CLI")
    parser.add_argument("--capture", type=Path, required=True, help="Built vice_render_reference executable")
    parser.add_argument("--project", type=Path, default=PROJECT)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--weather", choices=("overcast", "clear", "partly_cloudy", "storm"), default="overcast")
    parser.add_argument("--tier", choices=("all",) + TIERS, default="all")
    parser.add_argument(
        "--variant", choices=("matrix", "baseline", "ssr", "ssgi", "temporal", "all_on"),
        default="matrix", help="Run the full five-variant matrix or one named variant",
    )
    parser.add_argument("--ssr", choices=("on", "off"), default=None)
    parser.add_argument("--ssgi", choices=("on", "off"), default=None)
    parser.add_argument("--upscaler", choices=("spatial", "temporal"), default=None)
    parser.add_argument("--frames", type=int, default=72)
    parser.add_argument("--warmup", type=int, default=8)
    parser.add_argument("--ticks-per-frame", type=int, default=30)
    parser.add_argument("--width", type=int, default=2560)
    parser.add_argument("--height", type=int, default=1440)
    parser.add_argument("--render-scale", default="0.67")
    parser.add_argument("--smoke", action="store_true", help="Run one short Medium/baseline headless capture")
    parser.add_argument("--capture-images", action="store_true",
                        help="Also write raw/resolved HDR and display frames (intended for short review captures)")
    args = parser.parse_args()

    vice = args.vice.resolve()
    capture = args.capture.resolve()
    manifest = args.project.resolve()
    output = args.output.resolve()
    if not vice.is_file() or not capture.is_file():
        parser.error("--vice and --capture must name existing executables")
    if args.variant == "matrix" and any(value is not None for value in (args.ssr, args.ssgi, args.upscaler)):
        parser.error("--ssr, --ssgi and --upscaler require a single --variant, not --variant matrix")
    if args.frames < 2 and not args.smoke:
        parser.error("--frames must be at least 2 for a full benchmark")
    if args.frames < 1 or args.warmup < 0 or not (1 <= args.ticks_per_frame <= 120):
        parser.error("Invalid frame, warmup, or gameplay tick count")
    if args.width < 64 or args.height < 64:
        parser.error("Capture dimensions must be at least 64 x 64")
    if output.exists():
        parser.error(f"Output already exists; choose a fresh path: {output}")
    output.mkdir(parents=True)

    run([sys.executable, str(GENERATOR), "--project-dir", str(manifest.parent)])
    runtime_manifest, runtime_content = build_project(vice, manifest)

    tape = output / "empty-input.tape"
    tape.write_text("# no wall-clock input; the project module owns its fixed camera path\n", encoding="ascii")

    if args.smoke:
        tiers = ("medium",)
        scenarios = (SCENARIOS[0],)
        frame_count = min(args.frames, 4)
        warmup = min(args.warmup, 1)
    else:
        tiers = TIERS if args.tier == "all" else (args.tier,)
        if args.variant == "matrix":
            scenarios = SCENARIOS
        else:
            defaults = {scenario[0]: scenario[1:] for scenario in SCENARIOS}
            default_ssr, default_ssgi, default_upscaler = defaults[args.variant]
            ssr = ("1" if args.ssr == "on" else "0") if args.ssr else default_ssr
            ssgi = ("1" if args.ssgi == "on" else "0") if args.ssgi else default_ssgi
            upscaler = args.upscaler or default_upscaler
            scenarios = ((args.variant, ssr, ssgi, upscaler),)
        frame_count = args.frames
        warmup = args.warmup

    base_env = os.environ.copy()
    # Remove inherited overrides that could silently alter this workload.
    for key in (
        "VICE_REFERENCE_DISABLE", "VICE_REFERENCE_GI_INTERLEAVE",
        "VICE_REFERENCE_FIXED_CAMERA", "VICE_REFERENCE_CAMERA_LIST",
        "VICE_GAMEPLAY_RENDER_PROFILE", "VICE_GAMEPLAY_RESIDENCY",
        "VICE_EXPERIMENTAL_SOFTWARE_RAY_TRACING",
        "VICE_GAMEPLAY_LINEAR",
    ):
        base_env.pop(key, None)

    summaries: list[dict[str, object]] = []
    for tier in tiers:
        for variant, ssr, ssgi, upscaler in scenarios:
            destination = output / f"{tier}-{variant}"
            destination.mkdir()
            env = base_env.copy()
            env.update({
                "VICE_GAMEPLAY_QUALITY_TIER": tier,
                "VICE_SCREEN_SPACE_REFLECTIONS": ssr,
                "VICE_SCREEN_SPACE_DIFFUSE_GI": ssgi,
                "VICE_UPSCALER": upscaler,
                "VICE_RENDER_SCALE": args.render_scale,
                "VICE_PLANETARY_TERRAIN_WEATHER": args.weather,
            })
            capture_args, capture_env = capture_mode_options(args.capture_images)
            env.update(capture_env)
            command = [
                str(capture), str(runtime_manifest), str(runtime_content), str(destination),
                str(args.width), str(args.height), str(warmup), str(frame_count),
                "0", "1", "0", "--gameplay", str(tape),
                str(args.ticks_per_frame),
            ]
            command.extend(capture_args)
            result = run(command, env=env)
            print(result.stdout, end="", flush=True)
            metrics = summarize_frames(destination / "frames.csv")
            summaries.append({
                "tier": tier,
                "variant": variant,
                "weather": args.weather,
                "ssr_enabled": ssr,
                "ssgi_enabled": ssgi,
                "upscaler": upscaler,
                "render_scale": args.render_scale,
                **metrics,
            })

    summary_path = output / "summary.csv"
    with summary_path.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, fieldnames=SUMMARY_FIELDS)
        writer.writeheader()
        writer.writerows(summaries)
    print(f"Summary: {summary_path}")
    for row in summaries:
        print(
            f"{row['tier']:>6} (effective {row['effective_tier']}) {row['variant']:<9} "
            f"GPU avg/p95/p99 {row['avg_gpu_ms']:.2f}/{row['p95_gpu_ms']:.2f}/{row['p99_gpu_ms']:.2f} ms "
            f"device peak {row['peak_device_memory_bytes'] / (1024 * 1024):.1f} MiB"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
