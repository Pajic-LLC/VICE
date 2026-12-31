#!/usr/bin/env python3
"""Sweep a grid of time-of-day x weather (and optional moon phases) using vice_render_reference."""

from __future__ import annotations

import argparse
import csv
import json
import os
import subprocess
import sys
from pathlib import Path
from typing import Any

DEFAULT_TIMES = [
    "2026-06-21T02:00:00Z",  # deep night
    "2026-06-21T06:00:00Z",  # dawn
    "2026-06-21T12:00:00Z",  # noon
    "2026-06-21T17:30:00Z",  # golden hour
    "2026-06-21T20:00:00Z",  # dusk
]

DEFAULT_WEATHERS = [
    "clear",
    "partly_cloudy",
    "overcast",
    "storm",
    "doomsday",
]


def sanitize_tag(value: str) -> str:
    return "".join(ch if ch.isalnum() or ch in ("-", "_") else "_" for ch in value)


def build_sweep_cases(
    times: list[str],
    weathers: list[str],
    moon_phases: list[float | None],
) -> list[dict[str, Any]]:
    cases: list[dict[str, Any]] = []
    for utc in times:
        for weather in weathers:
            for phase in moon_phases:
                tag = f"{sanitize_tag(utc)}__{sanitize_tag(weather)}"
                if phase is not None:
                    tag += f"__moon_{phase:.2f}".replace(".", "p")
                cases.append(
                    {
                        "tag": tag,
                        "utc": utc,
                        "weather": weather,
                        "moon_phase": phase,
                    }
                )
    return cases


def build_case_env(base_env: dict[str, str], case: dict[str, Any], tier: str) -> dict[str, str]:
    env = dict(base_env)
    env["VICE_DEBUG_TIME_UTC"] = str(case["utc"])
    env["VICE_DEBUG_TIME_PAUSED"] = "1"
    env["VICE_DEBUG_WEATHER"] = str(case["weather"])
    if case["moon_phase"] is not None:
        env["VICE_DEBUG_MOON_PHASE"] = str(case["moon_phase"])
    if tier:
        env["VICE_GAMEPLAY_QUALITY_TIER"] = tier
    return env


def run_sweep(args: argparse.Namespace) -> list[dict[str, Any]]:
    output_root = Path(args.output)
    output_root.mkdir(parents=True, exist_ok=True)
    moon_phases: list[float | None] = (
        [float(x) for x in args.moon_phases] if args.moon_phases else [None]
    )
    cases = build_sweep_cases(args.times, args.weathers, moon_phases)
    summary_rows: list[dict[str, Any]] = []

    for case in cases:
        case_dir = output_root / case["tag"]
        case_dir.mkdir(parents=True, exist_ok=True)
        cmd = [
            str(args.renderer),
            str(args.project),
            str(args.cache),
            str(case_dir),
            str(args.width),
            str(args.height),
            str(args.warmup),
            str(args.frames),
            str(args.camera_x_step),
            str(args.exposure),
            str(args.view),
        ]
        if args.timing_only:
            cmd.append("--timing-only")
        env = build_case_env(dict(os.environ), case, args.tier)

        row: dict[str, Any] = {
            "tag": case["tag"],
            "utc": case["utc"],
            "weather": case["weather"],
            "moon_phase": "" if case["moon_phase"] is None else case["moon_phase"],
            "output_dir": str(case_dir),
            "status": "dry_run" if args.dry_run else "ok",
            "sun_elev_deg": "",
            "moon_elev_deg": "",
            "moon_direct": "",
            "moon_ambient": "",
        }
        if not args.dry_run:
            proc = subprocess.run(cmd, env=env, capture_output=True, text=True, check=False)
            if proc.returncode != 0:
                row["status"] = f"error:{proc.returncode}"
                (case_dir / "stderr.log").write_text(proc.stderr, encoding="utf-8")
            else:
                env_json_path = case_dir / "environment.json"
                if env_json_path.is_file():
                    snap = json.loads(env_json_path.read_text(encoding="utf-8"))
                    row["sun_elev_deg"] = snap.get("sun", {}).get("elev_deg", "")
                    row["moon_elev_deg"] = snap.get("moon", {}).get("elev_deg", "")
                    row["moon_direct"] = snap.get("moon", {}).get("direct", "")
                    row["moon_ambient"] = snap.get("moon", {}).get("ambient", "")
        summary_rows.append(row)

    csv_path = output_root / "sweep_summary.csv"
    fieldnames = [
        "tag",
        "utc",
        "weather",
        "moon_phase",
        "output_dir",
        "status",
        "sun_elev_deg",
        "moon_elev_deg",
        "moon_direct",
        "moon_ambient",
    ]
    with csv_path.open("w", newline="", encoding="utf-8") as fh:
        writer = csv.DictWriter(fh, fieldnames=fieldnames)
        writer.writeheader()
        writer.writerows(summary_rows)

    (output_root / "sweep_summary.json").write_text(
        json.dumps({"cases": summary_rows}, indent=2) + "\n",
        encoding="utf-8",
    )
    return summary_rows


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Render a deterministic grid of time-of-day x weather conditions with vice_render_reference."
    )
    parser.add_argument("--renderer", required=True, help="Path to vice_render_reference binary.")
    parser.add_argument("--project", required=True, help="Path to project manifest (.viceproj).")
    parser.add_argument("--cache", required=True, help="Path to cooked cache directory.")
    parser.add_argument("--output", required=True, help="Output directory for sweep grid.")
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=720)
    parser.add_argument("--warmup", type=int, default=2)
    parser.add_argument("--frames", type=int, default=2)
    parser.add_argument("--camera-x-step", type=float, default=0.0)
    parser.add_argument("--exposure", type=float, default=1.0)
    parser.add_argument("--view", type=int, default=0)
    parser.add_argument("--tier", default="medium")
    parser.add_argument("--times", nargs="+", default=DEFAULT_TIMES)
    parser.add_argument("--weathers", nargs="+", default=DEFAULT_WEATHERS)
    parser.add_argument("--moon-phases", nargs="*", default=[])
    parser.add_argument("--timing-only", action="store_true")
    parser.add_argument("--dry-run", action="store_true")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    rows = run_sweep(args)
    failed = [r for r in rows if str(r["status"]).startswith("error:")]
    print(f"Completed {len(rows)} sweep cases ({len(failed)} failed) -> {args.output}")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
