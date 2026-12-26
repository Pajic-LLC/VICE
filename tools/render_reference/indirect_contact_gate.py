"""VICE native contact visibility under sky-only and explicit sunlight fixtures."""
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
# Directional light pitch -60 degrees rotates local -Z down and toward -Z.
# A 0.30m grounded post casts at most 0.173m past its z=-0.06 edge.
# A post raised to y=.58 casts separately at z from -.568 to -.275.
SUN_CONTACT_BANDS = (
    ("near_downsun", -.17, -.085),
    ("near_upsun", .085, .17),
    ("raised_cast", -.50, -.38),
    ("far_downsun", -1.34, -1.19),
)
PAIR_FIELDS = (
    "presentation_profile", "camera_x", "camera_y", "camera_z",
    "camera_qx", "camera_qy", "camera_qz", "camera_qw",
    "world_ticks", "ray_instances", "shadow_ray",
)


def read_frame(out):
    with (out / "0-raw.rgba16f").open("rb") as stream:
        if stream.readline().split()[:2] != [str(WIDTH).encode(), str(HEIGHT).encode()]:
            raise RuntimeError("Unexpected raw capture dimensions")
        data = np.fromfile(stream, dtype=np.float16)
    if data.size != HEIGHT * WIDTH * 4:
        raise RuntimeError("Unexpected raw capture byte count")
    return data.reshape(HEIGHT, WIDTH, 4).astype(np.float32)


def _bands(data, bands, *, symmetric):
    if data.shape != (HEIGHT, WIDTH, 4):
        raise ValueError("Contact image must be the exact top-down fixture extent")
    meter = 2. * HEIGHT_ABOVE_FLOOR * np.tan(np.deg2rad(FOV/2.)) / HEIGHT
    x = (np.arange(WIDTH) + .5 - WIDTH/2.) * meter
    z = (np.arange(HEIGHT) + .5 - HEIGHT/2.) * meter
    coordinate = abs(z) if symmetric else z
    summary = {}
    for label, center in POSTS.items():
        summary[label] = {}
        for band, lo, hi in bands:
            roi = data[np.ix_((coordinate >= lo) & (coordinate <= hi), abs(x-center) <= .125)]
            if not roi.size or not np.all(np.isfinite(roi)):
                raise RuntimeError(f"Empty/non-finite values in {label}/{band}")
            summary[label][band] = np.median(roi[:, :, :3], axis=(0,1)).tolist()
    return summary


def contact_bands(data):
    return _bands(data, (("near", .085, .17), ("mid", .19, .29),
                         ("far", 1.19, 1.34)), symmetric=True)


def sun_contact_bands(data):
    return _bands(data, SUN_CONTACT_BANDS, symmetric=False)


def capture_cases(illumination, sun_contact=False):
    if sun_contact:
        if illumination != "explicit-sun":
            raise ValueError("Sun-contact isolation requires explicit sunlight")
        return (
            ("directional-visibility", "", 6),
            ("directional-visibility-ao-off", "ao,gi", 6),
            ("direct-control", "", 4),
            ("direct-ao-off", "ao,gi", 4),
            ("full-ao", "", 9),
            ("beauty", "", 0),
        )
    if illumination in ("skyless", "explicit-sun"):
        return (("direct-control", "", 4),)
    return (
        ("full-ao", "", 9), ("full-indirect", "", 12), ("full-gi-only", "ao", 12),
        ("no-rays-ao", "ao,gi", 9), ("no-rays-indirect", "ao,gi", 12),
        ("ao-only-indirect", "gi", 12), ("direct-control", "", 4), ("beauty", "", 0),
    )


def _require(condition, message):
    if not condition:
        raise ValueError(message)


def capture_identity(stats, profile):
    _require(all(field in stats and stats[field] not in ("", None) for field in PAIR_FIELDS),
             "Capture is missing required profile/camera/workload evidence")
    _require(stats["presentation_profile"] == profile, "Capture used a different review profile")
    # These captures have one static authored camera, no movement and identical
    # World/TLAS membership. Never compare a different camera/workload.
    result = {field: stats[field] for field in PAIR_FIELDS}
    for field in PAIR_FIELDS[1:]:
        _require(np.isfinite(float(result[field])), f"Invalid capture field {field}")
    position = np.array([float(result[f"camera_{axis}"]) for axis in "xyz"])
    rotation = np.array([float(result[f"camera_q{axis}"]) for axis in "xyzw"])
    expected_rotation = np.array([-np.sqrt(.5), 0., 0., np.sqrt(.5)])
    _require(np.linalg.norm(position - [0., HEIGHT_ABOVE_FLOOR, 0.]) < .0001,
             "Actual camera position differs from the authored contact fixture")
    _require(min(np.linalg.norm(rotation - expected_rotation),
                 np.linalg.norm(rotation + expected_rotation)) < .0002,
             "Actual camera rotation differs from the authored top-down fixture")
    _require(stats["shadow_ray"] in ("0", "1"), "Missing actual directional shadow mode")
    if profile == "balanced":
        _require(stats["shadow_ray"] == "0", "Balanced fixture did not use cascaded sunlight")
    return result


def validate_paired(summary):
    identities = [stage["capture"] for stage in summary.values()]
    _require(bool(identities), "No captured fixture evidence")
    _require(all(identity == identities[0] for identity in identities),
             "Contact A/B changed camera, World/TLAS workload or directional shadow path")


def native(run, manifest, content, output, profile, disabled, view):
    # Do not accidentally accept previous files or inherited camera, animation
    # or sampling overrides as evidence for the requested neutral fixture.
    output.mkdir(parents=True, exist_ok=False)
    env = os.environ.copy()
    for key in ("VICE_REFERENCE_FIXED_CAMERA", "VICE_REFERENCE_CAMERA_LIST",
                "VICE_REFERENCE_REALTIME_SECONDS", "VICE_REFERENCE_FINAL_FRAME",
                "VICE_REFERENCE_MASK_PROBE_OBJECT", "VICE_REFERENCE_GI_INTERLEAVE",
                "VICE_GAMEPLAY_RESIDENCY"):
        env.pop(key, None)
    env["VICE_GAMEPLAY_RENDER_PROFILE"] = profile
    env["VICE_REFERENCE_DISABLE"] = ",".join(filter(None, ("reflections", disabled)))
    with output.with_suffix(".log").open("w") as fh:
        subprocess.run(
            [str(run), manifest, content, str(output), str(WIDTH), str(HEIGHT),
             "36", "1", "0", "1", str(view)], check=True, stdout=fh, stderr=subprocess.STDOUT, env=env
        )
    with (output / "frames.csv").open(newline="") as fh:
        rows = list(csv.DictReader(fh))
    _require(len(rows) == 1 and rows[0]["frame"] == "0", "Expected one newly captured frame")
    stats = rows[0]
    data = read_frame(output)
    return {"rgb": contact_bands(data), "sun_rgb": sun_contact_bands(data),
            "gi_active": int(stats["gi_active"]), "ray_instances": int(stats["ray_instances"]),
            "capture": capture_identity(stats, profile)}


def validate(summary):
    validate_paired(summary)

    def near(stage, post):
        return summary[stage]["rgb"][post]["near"][1]

    def ratio(stage, post):
        reference = near(stage, "open_floor")
        _require(reference > 0.001, f"No measurable open-floor irradiance for {stage}")
        return near(stage, post) / reference

    _require(summary["full-ao"]["ray_instances"] >= 3, "Fixture geometry missing from the native ray scene")
    _require(summary["full-indirect"]["gi_active"] == 1, "Fixture ran without native diffuse GI")
    _require(near("full-ao", "grounded") < near("full-ao", "floating") - .08,
             "Grounded post does not have stronger short-range AO")
    _require(near("full-ao", "floating") < near("full-ao", "open_floor") + .01,
             "Floating contact did not match expected AO ordering")
    for parent in POSTS:
        _require(near("no-rays-ao", parent) == 1., "AO-off inspection is not fully visible")
        _require(abs(1. - ratio("no-rays-indirect", parent)) < .02,
                 "AO/GI-off fallback has unexplained surface darkening")
        _require(abs(near("direct-control", parent)) < .001,
                 "Shade-only fixture has unexpected direct sunlight")
    _require(ratio("ao-only-indirect", "grounded") < ratio("ao-only-indirect", "floating") - .05,
             "AO-only fallback lacks grounded contact contrast")
    _require(ratio("full-indirect", "grounded") < ratio("full-indirect", "floating") - .05,
             "Full indirect lacks grounded contact contrast")


def validate_sun_contact(summary):
    validate_paired(summary)

    def green(stage, post, band):
        return summary[stage]["sun_rgb"][post][band][1]

    _require(summary["full-ao"]["ray_instances"] >= 3, "Sun-contact fixture geometry missing from ray scene")
    for band, grounded_shadow, floating_shadow in (
        ("near_downsun", True, False), ("near_upsun", False, False),
        ("raised_cast", False, True), ("far_downsun", False, False),
    ):
        _require(green("directional-visibility", "open_floor", band) > .85,
                 f"Open floor incorrectly shaded: {band}")
        open_direct = green("direct-control", "open_floor", band)
        _require(open_direct > .001, f"No measurable open-floor sunlight: {band}")
        for post, should_shadow in (("grounded", grounded_shadow), ("floating", floating_shadow)):
            visibility = green("directional-visibility", post, band)
            direct_ratio = green("direct-control", post, band) / open_direct
            if should_shadow:
                _require(visibility < .35 and direct_ratio < .35,
                         f"Missing directional caster shadow: {post}/{band}")
            else:
                _require(visibility > .85 and direct_ratio > .80,
                         f"False contact darkening: {post}/{band}")
        # AO must not alter direct-light or directional visibility diagnostics.
        # Compare each measured RGB channel (half-float raw render readback).
        for post in POSTS:
            for on, off in (("directional-visibility", "directional-visibility-ao-off"),
                            ("direct-control", "direct-ao-off")):
                a = np.asarray(summary[on]["sun_rgb"][post][band])
                b = np.asarray(summary[off]["sun_rgb"][post][band])
                _require(np.allclose(a, b, rtol=.002, atol=.002),
                         f"AO/GI changed direct lighting: {post}/{band}/{on}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--capture", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True,
                        help="New or empty directory; never reuse prior frame evidence")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--profile", choices=("standard", "balanced"), default="standard")
    parser.add_argument("--illumination", choices=("panorama", "skyless", "explicit-sun", "explicit-zero"),
                        default="panorama")
    parser.add_argument("--sun-contact", action="store_true",
                        help="Isolate actual directional contact/cast shadow, with AO/GI-on and off")
    args = parser.parse_args()
    if args.sun_contact and args.illumination != "explicit-sun":
        parser.error("--sun-contact requires --illumination explicit-sun")
    if args.check and args.illumination in ("skyless", "explicit-sun") and not args.sun_contact:
        parser.error("--check requires the shade-only suite or --sun-contact with explicit sunlight")
    root = args.work.resolve()
    if root.exists() and (not root.is_dir() or any(root.iterdir())):
        parser.error("--work must be a new or empty directory")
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
    for label, disabled, view in capture_cases(args.illumination, args.sun_contact):
        stats = native(args.capture, cooked["runtime_manifest"], cooked["runtime_content_root"],
                       root / label, args.profile, disabled, view)
        summary[label] = stats
        print(label, {post: round(bands["near"][1], 5) for post, bands in stats["rgb"].items()},
              f"profile={args.profile} GI active={stats['gi_active']} instances={stats['ray_instances']}", flush=True)
    (root / "indirect-contact-visibility.json").write_text(json.dumps(summary, indent=2) + "\n")
    validate_paired(summary)
    if args.check:
        if args.sun_contact:
            validate_sun_contact(summary)
        else:
            validate(summary)

if __name__ == "__main__":
    main()
