"""Run an interleaved gameplay timing comparison against one staged World."""
import argparse
import csv
import hashlib
import json
import math
import os
from pathlib import Path
import shlex
from statistics import median
import subprocess

CAPTURE_FRAMES = 98
TICKS_PER_FRAME = 60
CLOCK_UNITS_PER_FRAME = 500_000  # Half a second at the runtime clock's microsecond scale.
ROUTE_FIELDS = ("world_ticks", "camera_x", "camera_y", "camera_z")
METRICS = ("render_ms", "gpu_ms", "encode_ms", "game_update_ms", "metal_allocated_bytes",
           "legacy_color_draws")


def digest(path):
    result = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1 << 20), b""):
            result.update(chunk)
    return result.hexdigest()


def percentile_summary(values):
    values = sorted(values)
    if any(not math.isfinite(value) or value < 0 for value in values):
        raise ValueError("Capture returned invalid timings or counters")
    return {"median": median(values), "p95": values[math.ceil(len(values) * .95) - 1]}


def compare(args):
    stage, tape = args.stage.resolve(), args.tape.resolve()
    content = (stage / "content").resolve()
    manifest = stage / "vice.runtime.viceproj"
    fields = {}
    for line in manifest.read_text().splitlines():
        tokens = shlex.split(line, comments=True)
        if tokens and tokens[0] in {"id", "startup_world"}:
            key, value = tokens
            if key in fields:
                raise ValueError(f"Duplicate {key} in {manifest}")
            fields[key] = value
    world = (content / fields["id"] / Path(fields["startup_world"]).with_suffix(".vworldc")).resolve()
    if not world.is_relative_to(content):
        raise ValueError("The frozen World must be inside the staged content directory")
    captures = {name: path.resolve() for name, path in (
        ("baseline", args.baseline), ("candidate", args.candidate))}
    expected_inputs = {world: args.world_sha256, tape: args.tape_sha256}

    def verify_inputs():
        for path, expected in expected_inputs.items():
            if digest(path) != expected:
                raise ValueError(f"Frozen input hash mismatch: {path}")

    verify_inputs()
    output = args.output.resolve()
    if output.is_relative_to(stage):
        raise ValueError("Write replay evidence outside the frozen stage")
    output.mkdir(parents=True)
    env = os.environ.copy()
    for key in ("VICE_METAL_PASS_PROFILE", "VICE_LEGACY_FORWARD_PROFILE"):
        env.pop(key, None)
    settings = ["1280", "720", "24", str(CAPTURE_FRAMES), "0", "1", "0"]
    order = ("baseline", "candidate", "candidate", "baseline")
    samples = {name: [] for name in captures}
    route = None
    runs = []
    for index, name in enumerate(order, 1):
        dest = output / f"{index}-{name}"
        dest.mkdir()
        subprocess.run([captures[name], manifest, content, dest, *settings,
                        "--gameplay", tape, str(TICKS_PER_FRAME), "--timing-only"], check=True, env=env)
        verify_inputs()
        with (dest / "frames.csv").open(newline="") as stream:
            rows = list(csv.DictReader(stream))
        if len(rows) != CAPTURE_FRAMES:
            raise ValueError(f"Expected {CAPTURE_FRAMES} measured frames: {dest}")
        current = [tuple(row[key] for key in ROUTE_FIELDS) for row in rows]
        expected_ticks = [index * CLOCK_UNITS_PER_FRAME for index in range(1, CAPTURE_FRAMES + 1)]
        if [int(frame[0]) for frame in current] != expected_ticks:
            raise ValueError(f"Unexpected World ticks: {dest}")
        if route is not None and current != route:
            raise ValueError(f"Replay camera or World ticks diverged: {dest}")
        route = current
        samples[name].extend(rows)
        runs.append({"run": dest.name, "render_ms": percentile_summary(
            float(row["render_ms"]) for row in rows)})
        print(runs[-1], flush=True)

    report = {
        "world_sha256": expected_inputs[world],
        "tape_sha256": expected_inputs[tape],
        "capture_sha256": {name: digest(path) for name, path in captures.items()},
        "width": 1280,
        "height": 720,
        "warmup_frames": 24,
        "measured_frames_per_run": CAPTURE_FRAMES,
        "ticks_per_frame": TICKS_PER_FRAME,
        "runs": runs,
        "measurements": {
            name: {metric: percentile_summary(float(row[metric]) for row in frames)
                   for metric in METRICS}
            for name, frames in samples.items()
        },
    }
    (output / "comparison.json").write_text(json.dumps(report, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("baseline", "candidate", "stage", "tape", "output"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--world-sha256", required=True)
    parser.add_argument("--tape-sha256", required=True)
    compare(parser.parse_args())


if __name__ == "__main__":
    main()
