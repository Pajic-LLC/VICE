#!/usr/bin/env python3
"""Native constant-sky / backlighting energy test for two-sided VICE foliage.

Run beside scenes.py. Requires production vice and vice_render_reference.
Set VICE_DXC and VICE_METAL_SHADER_CONVERTER as for the main reference suite.
The output path must not exist. Never modifies engine or project sources.
"""
import argparse
import csv
import json
import os
import subprocess
from pathlib import Path

import numpy as np
from PIL import Image
from scenes import Fixture, rgbe, sun


def analytic_sky(path, kind):
    w, h = 64, 32
    azimuth = ((np.arange(w) + .5) / w - .5) * 2 * np.pi
    radiance = np.full((h, w, 3), .50)
    if kind == "back":
        radiance[:, np.sin(azimuth) > 0, :] = .015
    elif kind in ("black", "front-sun", "back-sun", "blocked-sun"):
        radiance.fill(0)
    elif kind != "uniform":
        raise ValueError(kind)
    with path.open("wb") as out:
        out.write(f"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {h} +X {w}\n".encode())
        for row in rgbe(radiance):
            out.write(bytes((2, 2, 0, w)))
            for channel in row.T:
                out.write(bytes((w,)) + channel.tobytes())


def fixture(root, sky, shader=None, *, indexed=False):
    f = Fixture(root, "vice-leaf-irradiance-" + sky, (0., 0., 5.), 0, "black", 50)
    if sky in ("front-sun", "back-sun", "blocked-sun"):
        f.lights = [sun(0 if sky == "front-sun" else 180, 1.5, (1, 1, 1))]
    for i, (name, b, leaf) in enumerate([("thin", 0, True), ("thick", 255, True), ("control", 0, False)]):
        orm = f.texture("orm" + name, Image.new("RGB", (4, 4), (255, 192, b)))
        f.material(name, (.13, .44, .09, 1), rough=.75,
                   kind="leaf" if leaf and not indexed else "opaque", orm=orm)
        x = (-1.60, 0, 1.60)[i]
        f.quad(name, name, [(x-.65, -.7, 0), (x+.65, -.7, 0), (x+.65, .7, 0), (x-.65, .7, 0)])
    if sky == "blocked-sun":
        # One real opaque blocker behind the receivers, on the light-facing
        # side. It never covers the camera-facing test pixels.
        blocker = f.material("blocker", (.1, .1, .1, 1), rough=1)
        f.boxes("occluder", blocker, [((-3, -2, -1.1), (3, 2, -1.0))])
    f.finish()
    if indexed:
        for name in ("thin", "thick"):
            material = f.assets / "materials" / f"{name}.vmat"
            material.write_text(material.read_text().replace("vice-render-material 4", "vice-render-material 6"))
    analytic_sky(f.assets / "environment/sky.hdr", sky)
    if shader:
        target = "vice_gpu_pbr_surface.hlsl" if indexed else "vice_surface_v3.hlsl"
        (f.assets / "shaders" / target).write_bytes(shader.read_bytes())


def evaluate(results):
    uniform, back, black = (results[name] for name in ("uniform", "back", "black"))
    # Absolute FP16/BRDF cook tolerances. Check signals aren't vacuous before comparing.
    if np.min(uniform["control"]) < .025:
        raise AssertionError("opaque uniform sky not illuminated")
    for label in ("thin", "thick"):
        if np.max(abs(np.array(uniform[label]) - uniform["control"])) > .002:
            raise AssertionError(f"uniform sky lost/gained diffuse energy: {label}")
    if not (back["thin"][1] > 2 * back["thick"][1] > 4 * back["control"][1] > .005):
        raise AssertionError("back lighting did not depend on authored optical thickness")
    if max(max(row) for row in black.values()) > .0005:
        raise AssertionError("material glows in darkness")


def evaluate_direct(results):
    front, back, blocked = (results[name] for name in ("front-sun", "back-sun", "blocked-sun"))
    control = np.array(front["control"])
    if control[1] < .025 or max(back["control"]) > .0005:
        raise AssertionError("direct ordinary control did not establish illuminated front and dark back")
    if not back["thin"][1] > 2 * back["thick"][1] > .005:
        raise AssertionError("direct backlit leaf must respond to authored thickness")
    for label in ("thin", "thick"):
        total = np.array(front[label]) + np.array(back[label])
        if not np.allclose(total, control, rtol=.07, atol=.003):
            raise AssertionError(f"front/back direct diffuse energy split failed: {label}")
        if max(blocked[label]) > .003:
            raise AssertionError("transmitted sunlight ignored opaque blocker")


SKIES = ("uniform", "back", "black")
SUNS = ("front-sun", "back-sun", "blocked-sun")
WIDTH, HEIGHT = 240, 144


def sample_receivers(image):
    if image.shape != (HEIGHT, WIDTH, 4):
        raise ValueError("Unexpected native readback dimensions")
    samples = {}
    for name, px in (("thin", 71), ("thick", 120), ("control", 169)):
        roi = image[65:80, px-7:px+8, :3].astype(np.float32)
        # Check every sample before reduction: a single invalid pixel cannot be
        # dropped by median or become a silent NaN success in a darkness test.
        if not np.isfinite(roi).all():
            raise ValueError(f"Non-finite HDR receiver pixel: {name}")
        samples[name] = np.median(roi, axis=(0, 1)).tolist()
    return samples


def witness_profile(row, profile, sky):
    if row.get("frame") != "0" or row.get("presentation_profile") != profile:
        raise ValueError("Unexpected native frame/profile")
    pos = np.array([float(row[f"camera_{a}"]) for a in "xyz"])
    rot = np.array([float(row[f"camera_q{a}"]) for a in "xyzw"])
    identity = np.array([0., 0., 0., 1.])
    if not (np.linalg.norm(pos - [0, 0, 5]) < 1e-4
            and min(np.linalg.norm(rot - identity), np.linalg.norm(rot + identity)) < 1e-4):
        raise ValueError("Native capture did not use the authored fixture camera")
    shadow_ray = row.get("shadow_ray")
    if shadow_ray not in ("0", "1") or (profile == "balanced" and shadow_ray != "0"):
        raise ValueError("Missing or unexpected native directional shadow mode")
    instances = int(row["ray_instances"])
    if profile == "standard" and sky in SUNS:
        if shadow_ray != "1" or instances < (4 if sky == "blocked-sun" else 3):
            raise ValueError("Ray sunlight path/receiver geometry not active; no ray qualification")
    return dict(presentation_profile=profile, shadow_ray=int(shadow_ray), ray_instances=instances)


def run(args):
    root = args.output.resolve()
    root.mkdir(parents=True, exist_ok=False)
    records, ray_records, witnesses = {}, {}, {}
    # Prevent inherited camera/time/probe overrides from invalidating neutral
    # fixture evidence. DXC and converter paths still pass through.
    env = {k: v for k, v in os.environ.items()
           if not k.startswith("VICE_REFERENCE_") and k != "VICE_GAMEPLAY_RESIDENCY"}

    def command(cmd, log, settings):
        with log.open("w") as out:
            subprocess.run([str(x) for x in cmd], check=True, stdout=out, stderr=subprocess.STDOUT,
                           env={**env, **settings})

    def capture(location, data, sky, profile):
        cap = location / ("capture-" + profile if args.indexed else "capture")
        cap.mkdir()
        view = 4 if sky in SUNS else 8
        command([args.capture, data["runtime_manifest"], data["runtime_content_root"], cap,
                 WIDTH, HEIGHT, 8, 1, 0., 1., view], cap.with_suffix(".log"),
                {"VICE_GAMEPLAY_RENDER_PROFILE": profile,
                 "VICE_REFERENCE_DISABLE": "ao,gi,reflections,taa" if args.indexed else "ao,gi,reflections"})
        with (cap / "0-raw.rgba16f").open("rb") as fh:
            if tuple(map(int, fh.readline().split())) != (WIDTH, HEIGHT, 0):
                raise ValueError("Unexpected native readback header")
            image = np.fromfile(fh, dtype="<f2").reshape(HEIGHT, WIDTH, 4)
        if args.indexed:
            with (cap / "frames.csv").open(newline="") as fh:
                rows = list(csv.DictReader(fh))
            if len(rows) != 1:
                raise ValueError("Expected exactly one newly captured fixture frame")
            witnesses[f"{profile}/{sky}"] = witness_profile(rows[0], profile, sky)
        return sample_receivers(image)

    for sky in SKIES + (SUNS if args.indexed else ()):
        location = root / sky
        fixture(location, sky, args.shader, indexed=args.indexed)
        command([args.vice, "project", "build", location / "reference.viceproj"], location / "cook.log", {})
        data = json.loads((location / "cook.log").read_text())["data"]
        records[sky] = capture(location, data, sky, "balanced" if args.indexed else "standard")
        if args.indexed and sky in SUNS:
            # Reuse the *same* cooked three receivers and optional blocker.
            # Standard requests automatic ray shadows; prove native activation,
            # not just selected settings or a cascaded fallback.
            ray_records[sky] = capture(location, data, sky, "standard")
    (root / "measurements.json").write_text(json.dumps(records, indent=2, allow_nan=False) + "\n")
    evaluate(records)
    if args.indexed:
        (root / "ray-measurements.json").write_text(json.dumps(ray_records, indent=2, allow_nan=False) + "\n")
        (root / "shadow-paths.json").write_text(json.dumps(witnesses, indent=2) + "\n")
        evaluate_direct(records)
        evaluate_direct(ray_records)
        print("PASS indexed opaque foliage: direct energy and blocker under cascaded and ray sunlight")
    print("PASS: uniform diffuse energy, backlighting thickness and dark room")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vice", required=True, type=Path)
    parser.add_argument("--capture", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--shader", type=Path, help="optional isolated candidate; defaults to current checkout")
    parser.add_argument("--indexed", action="store_true", help="test V6 opaque indexed foliage and shadowed sunlight")
    run(parser.parse_args())
