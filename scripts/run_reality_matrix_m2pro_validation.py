#!/usr/bin/env python3
"""Run native macOS ARM64 Reality Matrix validation and collect M2 Pro evidence."""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build" / "release"
NIGHT_TEST = "vice_runtime_zero_environment_night_sky_tests"
WATER_TEST = "vice_runtime_water_surface_tests"
METAL_TEST = "vice_planetary_terrain_metal_pipeline_tests"


def capture(command: list[str]) -> str:
    try:
        result = subprocess.run(
            command, cwd=ROOT, text=True, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, check=False,
        )
    except FileNotFoundError:
        return ""
    return result.stdout.strip() if result.returncode == 0 else ""


def run_logged(command: list[str], log_path: Path) -> None:
    printable = subprocess.list2cmdline(command)
    print("+", printable, flush=True)
    with log_path.open("w", encoding="utf-8") as log:
        log.write("$ " + printable + "\n\n")
        process = subprocess.Popen(
            command, cwd=ROOT, text=True, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, bufsize=1,
        )
        assert process.stdout is not None
        for line in process.stdout:
            sys.stdout.write(line)
            log.write(line)
        code = process.wait()
    if code != 0:
        raise RuntimeError(f"Command exited with {code}: {printable}")


def machine_evidence() -> dict[str, object]:
    cpu = capture(["sysctl", "-n", "machdep.cpu.brand_string"])
    memory_text = capture(["sysctl", "-n", "hw.memsize"])
    memory_bytes = int(memory_text) if memory_text.isdigit() else None
    sha = capture(["git", "rev-parse", "HEAD"])
    git_status = capture(["git", "status", "--short"])
    return {
        "captured_utc": datetime.now(timezone.utc).isoformat(),
        "platform": platform.platform(),
        "system": platform.system(),
        "machine": platform.machine(),
        "cpu_brand": cpu or platform.processor(),
        "physical_memory_bytes": memory_bytes,
        "physical_memory_gib": round(memory_bytes / (1024 ** 3), 2) if memory_bytes else None,
        "engine_git_sha": sha or None,
        "git_worktree_clean": not bool(git_status),
        "git_status_short": git_status,
        "python": sys.version,
        "cmake_version": capture(["cmake", "--version"]).splitlines()[:1],
        "ninja_version": capture(["ninja", "--version"]),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, help="Evidence directory (must not already exist)")
    parser.add_argument("--tier", choices=("low", "medium", "high", "ultra", "all"), default="medium")
    parser.add_argument("--weather", choices=("clear", "partly_cloudy", "overcast", "storm"), default="partly_cloudy")
    parser.add_argument("--variant", choices=("matrix", "baseline", "ssr", "ssgi", "temporal", "all_on"), default="matrix")
    parser.add_argument("--frames", type=int, default=72)
    parser.add_argument("--warmup", type=int, default=8)
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=720)
    parser.add_argument("--render-scale", default="0.67")
    parser.add_argument("--capture-images", action="store_true",
                        help="Also capture gameplay benchmark frames; increases disk and memory use")
    parser.add_argument("--no-gameplay-benchmark", action="store_true",
                        help="Run native tests and sky captures only; skip the cooked gameplay GPU matrix")
    args = parser.parse_args()

    if platform.system() != "Darwin" or platform.machine().lower() not in ("arm64", "aarch64"):
        parser.error("This evidence runner requires macOS on Apple Silicon (ARM64).")
    if args.frames < 2 or args.warmup < 0 or args.width < 64 or args.height < 64:
        parser.error("Frames, warmup, or capture dimensions are outside the supported range.")

    stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
    output = (args.output or ROOT / "artifacts" / f"reality-matrix-macos-arm64-{stamp}").resolve()
    if output.exists():
        parser.error(f"Evidence directory already exists: {output}")
    evidence = machine_evidence()
    output.mkdir(parents=True)
    (output / "sky-witnesses").mkdir()

    evidence.update({
        "output_directory": str(output),
        "quality_tier": args.tier,
        "weather": args.weather,
        "benchmark_variant": args.variant,
        "benchmark_frames": args.frames,
        "benchmark_warmup": args.warmup,
        "capture_dimensions": [args.width, args.height],
        "render_scale": args.render_scale,
    })
    (output / "hardware-and-build.json").write_text(
        json.dumps(evidence, indent=2) + "\n", encoding="utf-8"
    )

    if "M2 Pro" not in str(evidence["cpu_brand"]):
        print(
            "NOTE: CPU identification did not report 'M2 Pro'. The run is still "
            "valid ARM64 evidence, but do not label it as an M2 Pro baseline.",
            file=sys.stderr,
        )

    started_at = time.time()
    try:
        run_logged(
            ["cmake", "--preset", "release", "-DVICE_BUILD_TESTS=ON",
             "-DVICE_BUILD_LAB=ON", "-DVICE_BUILD_TOOLS=ON"],
            output / "01-configure.log",
        )
        run_logged(
            ["cmake", "--build", "--preset", "release", "--parallel", "4",
             "--target", NIGHT_TEST, WATER_TEST, METAL_TEST, "vice_cli", "vice_render_reference"],
            output / "02-build.log",
        )
        run_logged(
            ["ctest", "--test-dir", str(BUILD), "-C", "Release", "--output-on-failure",
             "-R", f"^({NIGHT_TEST}|{WATER_TEST}|{METAL_TEST})$"],
            output / "03-native-tests.log",
        )

        copied = []
        for ppm in sorted(Path("/tmp").glob("night_*.ppm")):
            try:
                if ppm.stat().st_mtime >= started_at - 2.0:
                    destination = output / "sky-witnesses" / ppm.name
                    shutil.copy2(ppm, destination)
                    copied.append(destination.name)
            except FileNotFoundError:
                continue
        if "night_rainbow_witness.ppm" not in copied:
            raise RuntimeError(
                "The native night-sky test did not produce a fresh rainbow witness. "
                "Check 03-native-tests.log and the environment-debug build setting."
            )

        if not args.no_gameplay_benchmark:
            vice = BUILD / "tools" / "vice_cli" / "vice"
            render_reference = BUILD / "tools" / "render_reference" / "vice_render_reference"
            benchmark_output = output / "gameplay-gpu-matrix"
            # The benchmark generator rewrites its project assets. Stage that
            # project inside the evidence folder so the user's source checkout
            # remains byte-for-byte untouched by a validation run.
            source_project = ROOT / "examples" / "planetary-terrain-benchmark"
            staged_project = output / "benchmark-project"
            shutil.copytree(source_project, staged_project)
            staged_manifest = staged_project / "planetary-terrain-benchmark.viceproj"
            command = [
                sys.executable,
                str(ROOT / "scripts" / "run_planetary_terrain_benchmark.py"),
                "--vice", str(vice),
                "--capture", str(render_reference),
                "--project", str(staged_manifest),
                "--output", str(benchmark_output),
                "--tier", args.tier,
                "--variant", args.variant,
                "--weather", args.weather,
                "--frames", str(args.frames),
                "--warmup", str(args.warmup),
                "--width", str(args.width),
                "--height", str(args.height),
                "--render-scale", args.render_scale,
            ]
            if args.capture_images:
                command.append("--capture-images")
            run_logged(command, output / "04-gameplay-gpu-matrix.log")

        evidence["sky_witnesses"] = copied
        evidence["gameplay_benchmark_run"] = not args.no_gameplay_benchmark
        evidence["completed_utc"] = datetime.now(timezone.utc).isoformat()
        (output / "hardware-and-build.json").write_text(
            json.dumps(evidence, indent=2) + "\n", encoding="utf-8"
        )
        print(f"Reality Matrix evidence: {output}")
        print(f"Sky witnesses: {output / 'sky-witnesses'}")
        if not args.no_gameplay_benchmark:
            print(f"GPU metrics: {output / 'gameplay-gpu-matrix' / 'summary.csv'}")
        return 0
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        evidence["failed_utc"] = datetime.now(timezone.utc).isoformat()
        evidence["failure"] = str(error)
        (output / "hardware-and-build.json").write_text(
            json.dumps(evidence, indent=2) + "\n", encoding="utf-8"
        )
        print(f"Reality Matrix validation failed: {error}", file=sys.stderr)
        print(f"Partial evidence retained at: {output}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
