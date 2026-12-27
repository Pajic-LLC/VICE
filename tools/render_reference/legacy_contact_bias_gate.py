"""Opt-in native before/after shadow contact gate using the stock VICE Lab V2 material."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import shutil
import subprocess

import numpy as np

from indirect_contact_gate import (WIDTH, HEIGHT, HEIGHT_ABOVE_FLOOR, FOV, POSTS,
                                   _require, native, read_frame, sun_contact_bands,
                                   validate_paired)
from scenes import Fixture, ROOT, sun, uid

BASELINE_SHADER_SHA = "1c69ad01bb45ba93612e19838a9d64131ccbbe9cbd8c3ab59f4451bcca6d5a85"
STOCK_MATERIAL_ID = "70000000-0000-4000-8000-000000000001"
STOCK_FILES = {
    "materials/vice_lab_surface.vmat": "19b89b7fab12edf3b6fbc9d7746baa701dc82f3cc13ea7b68d314747e78b4fef",
    "textures/vice_lab_checker.vtex": "1d4e5c63555097dd36180c61da658646f4125b465be8024aa51e9f9aaf6189de",
    "textures/vice_lab_checker.ppm": "c78f21484ce58bb41f8563c73867b1b652dff281bec426916918b7c1e4d316b9",
}


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def stock_fixture(root, shader, with_posts, sun_intensity):
    """Exercise actual stock Lab V2 shader/material/texture in neutral geometry.

    The stock Lab world uses this exact version-2 material. This fixture is a
    controlled receiver test, not a native screenshot of the full Lab world.
    """
    for relative, expected in STOCK_FILES.items():
        _require(digest(ROOT / "assets" / relative) == expected,
                 f"Stock Lab source changed: {relative}")
    f = Fixture(root, "stock-lab-v2-contact", (0., HEIGHT_ABOVE_FLOOR, 0.), -90, "day", FOV,
                lights=[sun(-60, sun_intensity)])
    f.materials["matte"] = dict(color=(1., 1., 1., 1.), rough=.42, metallic=.18,
                                kind="opaque", diffuse="vice_lab_checker",
                                shader_version=2, stock_material_sha256=STOCK_FILES["materials/vice_lab_surface.vmat"])
    f.floor("matte")
    if with_posts:
        for name, y in (("grounded", 0.), ("floating", .58)):
            x = POSTS[name]
            f.boxes(name, "matte", [((x-.30, y, -.06), (x+.30, y+.30, .06))])
    f.finish()
    for relative in STOCK_FILES:
        shutil.copyfile(ROOT / "assets" / relative, f.assets / relative)
    shutil.copyfile(shader, f.assets / "shaders/vice_project_surface.hlsl")
    world = f.assets / "worlds/scene.vworld"
    source = world.read_text()
    generated_id = uid("mat/matte")
    _require(source.count(generated_id) == (4 if with_posts else 2),
             "Unexpected authored receiver/caster material binding")
    world.write_text(source.replace(generated_id, STOCK_MATERIAL_ID))
    return dict(shader_sha256=digest(shader), stock_files=STOCK_FILES,
                world_sha256=digest(world), posts=with_posts, sun_intensity=sun_intensity)


def visibility_from_frames(closed_lit, closed_ambient, open_lit, open_ambient):
    """Recover direct visibility at the exact same receiver pixels.

    Legacy V2 lacks the directional diagnostic output. With AO/GI disabled,
    use separate zero-sun exposures to subtract its fixed ambient and compare
    the remaining direct light to the same unobstructed floor. A mismatched
    receiver/normal/texture sample or zero denominator invalidates the ROI.
    """
    data = [np.asarray(a, dtype=np.float32) for a in
            (closed_lit, closed_ambient, open_lit, open_ambient)]
    _require(all(a.shape == (HEIGHT, WIDTH, 4) for a in data), "Exact fixture extent required")
    a, b, c, d = (x[:, :, :3] for x in data)
    numerator = a - b
    denominator = c - d
    valid = (np.isfinite(a) & np.isfinite(b) & np.isfinite(c) & np.isfinite(d) &
             (abs(b - d) < .003) & (denominator > .001))
    ratio = np.full(a.shape, np.nan, dtype=np.float32)
    np.divide(numerator, denominator, out=ratio, where=valid)
    # Reject implausible values instead of hiding a failed same-surface match.
    ratio[(ratio < -.03) | (ratio > 1.03)] = np.nan
    image = np.ones(data[0].shape, dtype=np.float32)
    image[:, :, :3] = np.clip(ratio, 0., 1.)
    return sun_contact_bands(image)


def validate_improvement(before, after):
    def green(result, post, band):
        return result[post][band][1]

    _require(green(after, "grounded", "near_downsun") < .35,
             "Revised stock material lacks actual grounded direct contact")
    _require(green(before, "grounded", "near_downsun") -
             green(after, "grounded", "near_downsun") > .20,
             "No meaningful measured legacy shadow-contact improvement")
    _require(green(after, "floating", "raised_cast") < .35,
             "Revised stock material lost the raised caster's separate shadow")
    for post, band in (("grounded", "near_upsun"), ("grounded", "raised_cast"),
                       ("grounded", "far_downsun"), ("floating", "near_downsun"),
                       ("floating", "near_upsun"), ("floating", "far_downsun")):
        _require(green(after, post, band) > .85,
                 f"Revised shadow darkens an unoccluded receiver: {post}/{band}")
    for band in after["open_floor"]:
        _require(green(after, "open_floor", band) > .85,
                 f"False shadow on open floor: {band}")


def run_version(cli, capture, root, shader):
    frames, receipts = {}, {}
    for label, posts, intensity in (("closed-lit", True, 1.5), ("closed-ambient", True, 0.),
                                    ("open-lit", False, 1.5), ("open-ambient", False, 0.)):
        case = root / label
        fixture = stock_fixture(case, shader, posts, intensity)
        result = subprocess.run([str(cli), "project", "build", str(case / "reference.viceproj")],
                                text=True, capture_output=True, check=True)
        (case / "cook.json").write_text(result.stdout)
        cooked = json.loads(result.stdout)["data"]
        output = case / "native"
        stats = native(capture, cooked["runtime_manifest"], cooked["runtime_content_root"],
                       output, "balanced", "ao,gi,ray-shadows,taa", 0)
        frames[label] = read_frame(output)
        receipts[label] = dict(fixture=fixture, capture=stats["capture"],
                               ray_instances=stats["ray_instances"], gi_active=stats["gi_active"])
        _require(stats["gi_active"] == 0, "Legacy contact isolation unexpectedly has active GI")
        _require(stats["ray_instances"] >= (3 if posts else 1), "Missing actual receiver/caster geometry")
    validate_paired({key: receipts[key] for key in ("closed-lit", "closed-ambient")})
    validate_paired({key: receipts[key] for key in ("open-lit", "open-ambient")})
    # Removing the posts deliberately changes TLAS instance count. Everything
    # else in the actual camera/profile/clock/path identity must stay equal.
    paired = [{k: v for k, v in value["capture"].items() if k != "ray_instances"}
              for value in receipts.values()]
    _require(all(value == paired[0] for value in paired),
             "Legacy contact control used a mismatched camera/profile/clock")
    visibility = visibility_from_frames(frames["closed-lit"], frames["closed-ambient"],
                                        frames["open-lit"], frames["open-ambient"])
    return dict(receipts=receipts, direct_visibility=visibility)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--capture", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--baseline-shader", type=Path, required=True,
                        help="Exact stock V2 shader from before metric receiver-plane correction")
    args = parser.parse_args()
    root = args.work.resolve()
    if root.exists() and (not root.is_dir() or any(root.iterdir())):
        parser.error("--work must be a new or empty directory")
    candidate = ROOT / "assets/shaders/vice_project_surface.hlsl"
    _require(digest(args.baseline_shader) == BASELINE_SHADER_SHA, "Baseline shader bytes are not exact")
    _require(digest(candidate) != BASELINE_SHADER_SHA, "Candidate is identical to the baseline")
    results = {
        "before": run_version(args.cli, args.capture, root / "before", args.baseline_shader),
        "after": run_version(args.cli, args.capture, root / "after", candidate),
    }
    before, after = results["before"], results["after"]
    for label in before["receipts"]:
        a, b = before["receipts"][label], after["receipts"][label]
        _require(a["capture"] == b["capture"] and
                 a["fixture"]["world_sha256"] == b["fixture"]["world_sha256"] and
                 a["fixture"]["stock_files"] == b["fixture"]["stock_files"],
                 "Before/after used different actual authored input or camera/workload")
    (root / "legacy-stock-material-contact.json").write_text(json.dumps(results, indent=2) + "\n")
    validate_improvement(before["direct_visibility"], after["direct_visibility"])
    print("PASS actual stock Lab V2 material grounded-direct shadow improvement, with unoccluded controls")


if __name__ == "__main__":
    main()
