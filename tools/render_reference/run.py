"""Cook and capture matched VICE and Cycles rendering reference fixtures."""

import argparse
import hashlib
import json
import os
import math
from pathlib import Path
import platform
import subprocess
import sys

from metrics import evaluate, inspect_capture, telemetry
from scenes import ROOT, SCENES, TOOL, create, write

VIEWS = {
    "pavilion": {"albedo": 1, "normal": 2, "shadow_visibility": 6,
                 "specular_lighting": 10, "indirect_diffuse": 12},
    "architectural": {"albedo": 1, "normal": 2, "material": 3, "direct_diffuse": 4,
                      "shadow_visibility": 6, "ambient_occlusion": 9, "specular_lighting": 10,
                      "depth": 11, "indirect_diffuse": 12, "reflection_radiance": 13},
    "materials": {"normal": 2, "material": 3, "direct_diffuse": 4, "direct_specular": 5},
    "cornell": {"diffuse_gi": 7},
    "daylight": {"shadow_visibility": 6},
    "foliage": {"shadow_visibility": 6, "direct_diffuse": 4},
    "water": {"specular_environment": 10},
    "photogrammetry": {"normal": 2, "material": 3},
}
TEMPORAL_STEP = .017
TEMPORAL_FRAMES = 12
TIMING_FRAMES = 60


def invoke(command, log, env=None):
    with log.open("w") as stream:
        result = subprocess.run([str(arg) for arg in command], stdout=stream,
                                stderr=subprocess.STDOUT, env=env, check=False)
    if result.returncode:
        raise RuntimeError(f"{command[0]} exited with {result.returncode}. See {log}")


def cook(vice, project, log, env=None):
    invoke([vice, "project", "build", project], log, env)
    result = json.loads(log.read_text())
    if not result["ok"]:
        raise ValueError(f"Project cook failed. See {log}")
    data = result["data"]
    return Path(data["runtime_manifest"]), Path(data["runtime_content_root"])


def capture(binary, manifest, content, output, size, warmup, frames, step, exposure,
            view=0, timing_only=False, env=None):
    output.mkdir()
    command = [binary, manifest, content, output, *size, warmup, frames, step, exposure, view]
    if timing_only:
        command.append("--timing-only")
    invoke(command, output.with_suffix(".log"), env)


def analytic(args, output, env):
    tool = ROOT / "scripts/validate_dielectric_transport.py"
    sys.path.insert(0, str(tool.parent))
    from validate_dielectric_transport import check, create, create_direct

    results = {}
    for fixture, author, views in (("water", create, {"water": 10}),
                                  ("direct", create_direct, {"direct-diffuse": 4, "direct-specular": 5})):
        directory = output / fixture
        author(directory)
        manifest, content = cook(args.vice, directory / "water.viceproj",
                                 directory / "cook.log", env)
        for name, view in views.items():
            target = directory / name
            capture(args.capture, manifest, content, target, (129,129), args.warmup, 1, 0, 1, view, env=env)
            check(target / "0-raw.rgba16f", name)
            results[name] = "pass"
    return results


def hash_inputs(root):
    digest = hashlib.sha256()
    paths = [root / "scene.json", root / "reference.viceproj"]
    paths.extend(path for path in (root / "assets").rglob("*") if path.is_file()
                 and path.parent.name != "shaders")
    for path in sorted(paths):
        digest.update(path.relative_to(root).as_posix().encode() + b"\0")
        digest.update(hashlib.sha256(path.read_bytes()).digest())
    return digest.hexdigest()


def baseline_failures(report, baseline, check_performance=False):
    if report["profile"] != baseline["profile"] or report["blender"] != baseline["blender"]:
        raise ValueError("Baseline requires the same render settings and Blender version")
    if check_performance and report["host"] != baseline["host"]:
        raise ValueError("Performance limits require the baseline hardware and OS")
    failures = []
    for name, scene in report["scenes"].items():
        if scene["input_sha256"] != baseline["scenes"][name]["input_sha256"]:
            raise ValueError(f"{name}: authored input changed")
        checks = baseline["scenes"][name]["limits"]
        if not checks:
            raise ValueError(f"{name}: baseline has no limits")
        if check_performance:
            checks = {**checks, **baseline["scenes"][name]["performance_limits"]}
        for metric, limit in checks.items():
            value = scene
            for part in metric.split("/"):
                value = value[part] if isinstance(value, dict) else value[int(part)]
            if not isinstance(value, (int, float)) or not math.isfinite(value):
                raise ValueError(f"{name}/{metric}: expected a finite measurement")
            if ("max" in limit and value > limit["max"]) or ("min" in limit and value < limit["min"]):
                failures.append({"scene": name, "metric": metric, "actual": value, "limit": limit})
    return failures


def frame_budget_failures(scenes, target_fps):
    maximum_ms = 1000 / target_fps
    failures = []
    for name, scene in scenes.items():
        measured = scene["steady_state"]["p95_render_ms"]
        if not math.isfinite(measured) or not 0 < measured <= maximum_ms:
            failures.append({"scene": name, "p95_render_ms": measured,
                             "max_p95_render_ms": maximum_ms})
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--scene", choices=(*SCENES, "architectural", "pavilion"), action="append")
    parser.add_argument("--generate-only", action="store_true")
    parser.add_argument("--vice", type=Path)
    parser.add_argument("--capture", type=Path)
    parser.add_argument("--blender", type=Path, default=Path("blender"))
    parser.add_argument("--dxc", type=Path)
    parser.add_argument("--size", nargs=2, type=int, default=(320, 180))
    parser.add_argument("--samples", type=int, default=64)
    parser.add_argument("--warmup", type=int, default=32)
    parser.add_argument("--scan-cache", type=Path)
    parser.add_argument("--pavilion-probe", action="store_true",
                        help="bake and bind a view-independent Cycles reflection volume for the pavilion")
    parser.add_argument("--pavilion-geometric-leaves", action="store_true",
                        help="bake masked leaf outlines into real geometry in the pavilion control")
    parser.add_argument("--save-pavilion-blend", action="store_true",
                        help="save the editable, packed pavilion reference scene")
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--target-fps", type=float, help="Fail if steady-state render p95 exceeds one frame")
    parser.add_argument("--check-performance", action="store_true")
    parser.add_argument("--analytic-only", action="store_true")
    args = parser.parse_args()
    if (args.pavilion_probe or args.save_pavilion_blend or args.pavilion_geometric_leaves) and (
            args.scene != ["pavilion"] or args.generate_only or args.analytic_only):
        parser.error("Pavilion-specific options require --scene pavilion and a native render")
    if args.check_performance and not args.baseline:
        parser.error("--check-performance requires --baseline")
    if min(*args.size, args.samples, args.warmup) < 1:
        parser.error("Size, sample count and warmup must be positive")
    if args.target_fps is not None:
        if not math.isfinite(args.target_fps) or args.target_fps <= 0:
            parser.error("--target-fps must be finite and positive")
        if not math.isfinite(1000 / args.target_fps):
            parser.error("--target-fps is outside the supported range")
    if (args.generate_only or args.analytic_only) and (args.baseline or args.target_fps is not None):
        parser.error("--baseline and --target-fps require scene rendering")
    if args.generate_only and args.analytic_only:
        parser.error("Choose either --generate-only or --analytic-only")
    if not args.generate_only and not (args.vice and args.capture):
        parser.error("--vice and --capture are required for native capture")
    output = args.output.resolve()
    output.mkdir(parents=True)
    env = {**os.environ, "PYTHONDONTWRITEBYTECODE": "1"}
    if args.dxc:
        env["VICE_DXC"] = str(args.dxc.resolve())
    if args.generate_only:
        for name in args.scene or SCENES:
            create(output / name, name, args.scan_cache or output / "scan-source")
        return
    cpu = subprocess.check_output(["sysctl", "-n", "machdep.cpu.brand_string"], text=True).strip()
    report = {"version": 1, "profile": {"size": list(args.size), "samples": args.samples,
                                        "warmup": args.warmup, "temporal_step_m": TEMPORAL_STEP,
                                        "temporal_frames": TEMPORAL_FRAMES,
                                        "timing_frames": TIMING_FRAMES},
              "host": {"platform": platform.platform(), "cpu": cpu,
                       "model": subprocess.check_output(["sysctl", "-n", "hw.model"], text=True).strip()},
              "engine_revision": subprocess.check_output(
                  ["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
              "engine_dirty": bool(subprocess.check_output(
                  ["git", "status", "--porcelain", "--untracked-files=no"], cwd=ROOT)),
              "scenes": {}, "failures": []}
    report["analytic"] = analytic(args, output / "analytic", env)
    if not args.analytic_only:
        report["blender"] = subprocess.check_output([args.blender, "--version"], text=True).splitlines()[0]
        for name in args.scene or SCENES:
            print(f"Rendering {name}", flush=True)
            root = output / name
            fixture = create(root, name, args.scan_cache or output / "scan-source",
                             geometric_leaves=args.pavilion_geometric_leaves)
            if name == "pavilion":
                invoke([args.blender, "--background", "--factory-startup", "--python-exit-code", 1,
                        "--python", TOOL / "finish_pavilion.py", "--", root],
                       root / "finish.log", env)
            if args.pavilion_probe:
                from pavilion import PROBE_CENTER, bind_probe
                radiance = root / "lounge.hdr"
                invoke([args.blender, "--background", "--factory-startup", "--python-exit-code", 1,
                        "--python", TOOL / "bake_probe.py", "--", root, root / "probe-faces", radiance,
                        "--position", *PROBE_CENTER], root / "probe.log", env)
                bind_probe(root, radiance)
            manifest, content = cook(args.vice, root / "reference.viceproj", root / "cook.log", env)
            cycles = root / "cycles"
            cycles.mkdir()
            frames, step = (TEMPORAL_FRAMES, TEMPORAL_STEP) if name == "temporal" else (1, 0)
            capture(args.capture, manifest, content, root / "native", args.size,
                    args.warmup, frames, step, fixture.exposure)
            cycles_args = [args.blender, "--background", "--factory-startup", "--python-exit-code", 1,
                           "--python", TOOL / "cycles.py", "--", root, cycles, *args.size,
                           args.samples, frames, step]
            if args.save_pavilion_blend:
                cycles_args += ["--save-blend", root / "pavilion.blend"]
            invoke(cycles_args, root / "cycles.log", env)
            if name == "temporal":
                capture(args.capture, manifest, content, root / "hold", args.size,
                        args.warmup, frames, 0, fixture.exposure)
            result = evaluate(root, *args.size, frames)
            capture(args.capture, manifest, content, root / "benchmark", args.size, args.warmup,
                    TIMING_FRAMES, 0, fixture.exposure, timing_only=True)
            result["steady_state"] = telemetry(root / "benchmark", TIMING_FRAMES)
            result["input_sha256"] = hash_inputs(root)
            if name == "pavilion":
                capture(args.capture, manifest, content, root / "walk", args.size,
                        args.warmup, 24, .0335, fixture.exposure)
                capture(args.capture, manifest, content, root / "held", args.size,
                        args.warmup, 12, 0, fixture.exposure)
                result["walk"] = telemetry(root / "walk", 24)
                result["source_geometry"] = json.loads((root / "source-triangles.json").read_text())
            result["inspection"] = {}
            for label, view in VIEWS.get(name, {}).items():
                directory = root / label
                capture(args.capture, manifest, content, directory, args.size,
                        args.warmup, 8 if label == "shadow_visibility" else 1, 0,
                        fixture.exposure, view)
                result["inspection"][label] = inspect_capture(directory, *args.size,
                    {"frame": [0,0,1,1], **fixture.regions}, visibility=view == 6)
            report["scenes"][name] = result
            if result["tonemap_max_error_levels"] > 2:
                report["failures"].append({"scene": name, "tonemap_max_error_levels":
                                           result["tonemap_max_error_levels"]})
    if args.baseline:
        baseline = json.loads(args.baseline.read_text())
        report["failures"].extend(baseline_failures(report, baseline, args.check_performance))
    if args.target_fps is not None:
        report["frame_budget"] = {"target_fps": args.target_fps, "max_p95_render_ms": 1000 / args.target_fps}
        report["failures"].extend(frame_budget_failures(report["scenes"], args.target_fps))
    write(output / "report.json", json.dumps(report, indent=2, allow_nan=False) + "\n")
    if report["failures"]:
        raise SystemExit(f"Reference checks failed. See {output / 'report.json'}")


if __name__ == "__main__":
    main()
