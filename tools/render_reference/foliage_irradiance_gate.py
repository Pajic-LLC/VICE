#!/usr/bin/env python3
"""Native constant-sky / backlighting energy test for two-sided VICE foliage.

Run beside scenes.py. Requires production vice and vice_render_reference.
Set VICE_DXC and VICE_METAL_SHADER_CONVERTER as for the main reference suite.
The output path must not exist. Never modifies engine or project sources.
"""
import argparse
import json
import os
import subprocess
from pathlib import Path

import numpy as np
from PIL import Image
from scenes import Fixture, ROOT, rgbe


def analytic_sky(path, kind):
    w, h = 64, 32
    azimuth = ((np.arange(w) + .5) / w - .5) * 2 * np.pi
    radiance = np.full((h, w, 3), .50)
    if kind == "back":
        radiance[:, np.sin(azimuth) > 0, :] = .015
    elif kind == "black":
        radiance.fill(0)
    elif kind != "uniform":
        raise ValueError(kind)
    with path.open("wb") as out:
        out.write(f"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {h} +X {w}\n".encode())
        for row in rgbe(radiance):
            out.write(bytes((2, 2, 0, w)))
            for channel in row.T:
                out.write(bytes((w,)) + channel.tobytes())


def fixture(root, sky, shader=None):
    f = Fixture(root, "vice-leaf-irradiance-" + sky, (0., 0., 5.), 0, "black", 50)
    for i, (name, b, leaf) in enumerate([("thin", 0, True), ("thick", 255, True), ("control", 0, False)]):
        orm = f.texture("orm" + name, Image.new("RGB", (4, 4), (255, 192, b)))
        f.material(name, (.13, .44, .09, 1), rough=.75, kind="leaf" if leaf else "opaque", orm=orm)
        x = (-1.60, 0, 1.60)[i]
        f.quad(name, name, [(x-.65, -.7, 0), (x+.65, -.7, 0), (x+.65, .7, 0), (x-.65, .7, 0)])
    f.finish()
    analytic_sky(f.assets / "environment/sky.hdr", sky)
    if shader:
        (f.assets / "shaders/vice_surface_v3.hlsl").write_bytes(shader.read_bytes())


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


def run(args):
    root = args.output.resolve()
    root.mkdir(parents=True, exist_ok=False)
    records = {}
    def command(cmd, log):
        with log.open("w") as out:
            subprocess.run([str(x) for x in cmd], check=True, stdout=out, stderr=subprocess.STDOUT,
                           env={**os.environ, "VICE_GAMEPLAY_RENDER_PROFILE": "standard",
                                "VICE_REFERENCE_DISABLE": "ao,gi,reflections"})
    for sky in ("uniform", "back", "black"):
        location = root / sky
        fixture(location, sky, args.shader)
        command([args.vice, "project", "build", location / "reference.viceproj"], location / "cook.log")
        data = json.loads((location / "cook.log").read_text())["data"]
        cap = location / "capture"
        cap.mkdir()
        # Capture diffuse IBL only; screen-space and ray effects are disabled above.
        command([args.capture, data["runtime_manifest"], data["runtime_content_root"], cap,
                 240, 144, 2, 1, 0., 1., 8], location / "native.log")
        with (cap / "0-raw.rgba16f").open("rb") as fh:
            if tuple(map(int, fh.readline().split())) != (240, 144, 0):
                raise ValueError("unexpected native readback header")
            image = np.fromfile(fh, dtype="<f2").reshape(144, 240, 4)
        records[sky] = {name: np.median(image[65:80, px-7:px+8, :3].astype(float), axis=(0, 1)).tolist()
                        for name, px in (("thin", 71), ("thick", 120), ("control", 169))}
    (root / "measurements.json").write_text(json.dumps(records, indent=2) + "\n")
    evaluate(records)
    print("PASS: uniform diffuse energy, backlighting thickness and dark room")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vice", required=True, type=Path)
    parser.add_argument("--capture", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--shader", type=Path, help="optional isolated candidate; defaults to current checkout")
    run(parser.parse_args())
