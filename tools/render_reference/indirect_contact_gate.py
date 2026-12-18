"""VICE Metal contact visibility and lighting in a reproducible shade-only fixture."""
import argparse
import csv
import json
import os
from pathlib import Path
import subprocess

import numpy as np

from scenes import Fixture, sun

WIDTH = 480
HEIGHT = 300
HEIGHT_ABOVE_FLOOR = 4.8
FOV = 46.
POSTS = {"grounded": -1.38, "floating": 1.38, "open_floor": 0.}

def read_frame(out):
    with (out / "0-raw.rgba16f").open("rb") as stream:
        if stream.readline().split()[:2] != [b"480", b"300"]:
            raise RuntimeError("Unexpected raw capture dimensions")
        return np.fromfile(stream, dtype=np.float16).reshape(HEIGHT, WIDTH, 4).astype(np.float32)

def contact_bands(data):
    meter = 2. * HEIGHT_ABOVE_FLOOR * np.tan(np.deg2rad(FOV/2.)) / HEIGHT
    x = (np.arange(WIDTH) + .5 - WIDTH/2.) * meter
    z = (np.arange(HEIGHT) + .5 - HEIGHT/2.) * meter
    summary = {}
    for label, center in POSTS.items():
        summary[label] = {}
        for band, lo, hi in (("near", .085, .17), ("mid", .19, .29), ("far", 1.19, 1.34)):
            roi = data[np.ix_((abs(z) >= lo) & (abs(z) <= hi), abs(x-center) <= .125)]
            if not np.all(np.isfinite(roi)):
                raise RuntimeError(f"Non-finite values in {label}/{band}")
            summary[label][band] = np.median(roi[:, :, :3], axis=(0,1)).tolist()
    return summary

def native(run, manifest, content, output, profile, disabled, view):
    output.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    env["VICE_GAMEPLAY_RENDER_PROFILE"] = profile
    env["VICE_REFERENCE_DISABLE"] = ",".join(filter(None, ("reflections", disabled)))
    with output.with_suffix(".log").open("w") as fh:
        subprocess.run(
            [str(run), manifest, content, str(output), str(WIDTH), str(HEIGHT),
             "36", "1", "0", "1", str(view)], check=True, stdout=fh, stderr=subprocess.STDOUT, env=env
        )
    with (output / "frames.csv").open(newline="") as fh:
        stats = next(csv.DictReader(fh))
    return {"rgb": contact_bands(read_frame(output)), "gi_active": int(stats["gi_active"]),
            "ray_instances": int(stats["ray_instances"])}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--capture", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--illumination", choices=("panorama", "skyless", "explicit-sun", "explicit-zero"),
                        default="panorama")
    args = parser.parse_args()
    root = args.work.resolve()
    light_intensity = {"explicit-sun": 1.5, "explicit-zero": 0.}.get(args.illumination)
    f = Fixture(root, "neutral-shade-contact", (0., HEIGHT_ABOVE_FLOOR, 0.), -90, "day", FOV,
                lights=[] if light_intensity is None else [sun(-60, light_intensity)])
    material = f.material("matte", (.36, .36, .36, 1), .8)
    f.floor(material)
    for name, y in (("grounded", 0.), ("floating", .58)):
        x = POSTS[name]
        f.boxes(name, material, [((x-.30, y, -.06), (x+.30, y+.30, .06))])
    f.finish()
    if args.illumination == "skyless":
        (f.assets / "environment" / "sky.hdr").unlink()
        (f.assets / "environment" / "sky.venv").unlink()
    result = subprocess.run([str(args.cli), "project", "build", str(root / "reference.viceproj")],
                            text=True, capture_output=True)
    (root / "cook.json").write_text(result.stdout)
    result.check_returncode()
    cooked = json.loads(result.stdout)["data"]
    summary = {}
    cases = (
        ("full-ao", "", 9), ("full-indirect", "", 12), ("full-gi-only", "ao", 12),
        ("no-rays-ao", "ao,gi", 9), ("no-rays-indirect", "ao,gi", 12),
        ("ao-only-indirect", "gi", 12), ("direct-control", "", 4), ("beauty", "", 0),
    )
    if args.illumination in ("skyless", "explicit-sun"):
        cases = (("direct-control", "", 4),)
    for label, disabled, view in cases:
        stats = native(args.capture, cooked["runtime_manifest"], cooked["runtime_content_root"],
                       root / label, "standard", disabled,
                       view)
        summary[label] = stats
        print(label, {post: round(bands["near"][1], 5) for post, bands in stats["rgb"].items()},
              f"GI active={stats['gi_active']} instances={stats['ray_instances']}", flush=True)
    (root / "indirect-contact-visibility.json").write_text(json.dumps(summary, indent=2) + "\n")
    if args.check:
        validate(summary)

def validate(summary):
    def near(stage, post):
        return summary[stage]["rgb"][post]["near"][1]
    def ratio(stage, post):
        return near(stage, post) / near(stage, "open_floor")

    assert summary["full-ao"]["ray_instances"] >= 3, "Fixture geometry missing from the native ray scene"
    assert summary["full-indirect"]["gi_active"] == 1, "Fixture ran without native diffuse GI"
    assert near("full-ao", "grounded") < near("full-ao", "floating") - .08
    assert near("full-ao", "floating") < near("full-ao", "open_floor") + .01
    for parent in POSTS:
        assert near("no-rays-ao", parent) == 1.
        assert abs(1. - ratio("no-rays-indirect", parent)) < .02
        assert abs(near("direct-control", parent)) < .001
    assert ratio("ao-only-indirect", "grounded") < ratio("ao-only-indirect", "floating") - .05
    assert ratio("full-indirect", "grounded") < ratio("full-indirect", "floating") - .05

if __name__ == "__main__":
    main()
