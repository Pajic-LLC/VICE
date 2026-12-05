"""Gate matched native dense and optimized display frames against explicit tolerances."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image


def read(path):
    with Image.open(path) as image:
        return np.asarray(image.convert("RGB"), dtype=np.float32) / 255


def metrics(delta):
    pixel = np.max(delta, axis=-1)
    return {"mae": float(delta.mean()), "p95_pixel": float(np.quantile(pixel, .95)),
            "max_pixel": float(pixel.max()), "fraction_over_5_levels": float(np.mean(pixel > 5 / 255))}


def compare(dense, optimized, settings):
    full = read(dense)
    candidate = read(optimized)
    if full.shape != candidate.shape:
        raise ValueError("Dense and optimized comparisons need the same output dimensions")
    height, width = full.shape[:2]
    delta = np.abs(candidate - full)
    report = {"size": [width, height], "frame": metrics(delta), "regions": {}, "failures": []}
    for region, bounds in settings.get("regions", {}).items():
        x0, y0, x1, y1 = bounds
        if not (0 <= x0 < x1 <= width and 0 <= y0 < y1 <= height):
            raise ValueError(f"{region}: outside the matched frame")
        report["regions"][region] = metrics(delta[y0:y1, x0:x1])
    tests = {"frame": report["frame"], **report["regions"]}
    for subject, limits in settings["limits"].items():
        for metric, limit in limits.items():
            actual = tests[subject][metric]
            if not 0 <= limit <= 1:
                raise ValueError(f"{subject}/{metric}: threshold must be a normalized value")
            if actual > limit:
                report["failures"].append({"region": subject, "metric": metric, "actual": actual, "max": limit})
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dense", type=Path)
    parser.add_argument("optimized", type=Path)
    parser.add_argument("--settings", type=Path, required=True, help="JSON regions and per-region numeric limits")
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    settings = json.loads(args.settings.read_text(encoding="utf-8"))
    report = compare(args.dense, args.optimized, settings)
    args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    if report["failures"]:
        raise SystemExit("Optimized frame exceeds the declared display-space tolerances.")


if __name__ == "__main__":
    main()
