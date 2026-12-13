"""Validate progressive sampling and lighting on cooked VICE fixtures."""

import argparse
from math import pi
import os
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np

from run import capture, cook, invoke
from scenes import Fixture, create, sun


def read_buffer(path):
    with path.open("rb") as stream:
        width, height, samples = map(int, stream.readline().split())
        pixels = np.frombuffer(stream.read(), "<f4").reshape(height, width, 3)
    if samples < 1 or not np.isfinite(pixels).all():
        raise ValueError(f"Invalid progressive output {path}")
    return pixels


def trace(args, manifest, content, output, samples, depth, batch):
    invoke([args.trace, manifest, content, output, 33, 33, samples, depth, batch, 2],
           output.with_suffix(".log"))


def plane(fixture, name, material, z):
    fixture.quad(name, material, [(-2,-2,z),(2,-2,z),(2,2,z),(-2,2,z)])


def verify(root, args):
    light = Fixture(root / "direct", "direct", (0,0,3), 0, "black", lights=[sun(0,2,(1,1,1))])
    plane(light, "white", light.material("white", (.5,.5,.5,1), .5), 0)
    light.finish()
    m, c = cook(args.vice, light.root / "reference.viceproj", root / "direct-cook.log")
    trace(args, m, c, root / "direct-passes", 32, 2, 8)
    diffuse = read_buffer(root / "direct-passes/direct-diffuse.rgb32f")
    np.testing.assert_allclose(diffuse[16,16], .96*.5*2/pi, atol=.001, rtol=0)

    glass = Fixture(root / "glass", "glass", (0,0,3), 0, "black")
    plane(glass, "pane", glass.material("pane", (1,1,1,0), 0, kind="glass"), 0)
    plane(glass, "emitter", glass.material("emitter", (1,1,1,1), .6, emission=1), -1)
    glass.finish()
    m, c = cook(args.vice, glass.root / "reference.viceproj", root / "glass-cook.log")
    trace(args, m, c, root / "glass-progressive", 256, 2, 64)
    trace(args, m, c, root / "glass-one-batch", 256, 2, 256)
    a = read_buffer(root / "glass-progressive/beauty.rgb32f")
    b = read_buffer(root / "glass-one-batch/beauty.rgb32f")
    np.testing.assert_array_equal(a, b)
    transmitted = read_buffer(root / "glass-progressive/via-transmission.rgb32f")
    np.testing.assert_allclose(transmitted[13:20,13:20].mean(0).mean(0), (1-.04)/(1+.04),
                               rtol=0, atol=.015)
    np.testing.assert_array_equal(transmitted, a)
    env = {**os.environ, "VICE_REFERENCE_DISABLE": "taa,ao,gi,reflections,blending",
           "VICE_GAMEPLAY_RENDER_PROFILE": "standard"}
    capture(args.capture, m, c, root / "hdr-only-direct", (33,33), 4, 1, 0, 1, view=4, env=env)
    from metrics import hdr
    assert np.max(hdr(root / "hdr-only-direct/0-raw.rgba16f", 33, 33)) == 0

    layered = Fixture(root / "layered", "layered glass", (0,0,3), 0, "black")
    pane = layered.material("absorbing_pane", (1,1,1,.2), 0, kind="glass")
    plane(layered, "outer", pane, 0)
    plane(layered, "inner", pane, -.3)
    plane(layered, "emitter", layered.material("emitter", (1,1,1,1), .6, emission=1), -1)
    layered.finish()
    m, c = cook(args.vice, layered.root / "reference.viceproj", root / "layered-cook.log")
    trace(args, m, c, root / "layered-passes", 256, 2, 256)
    transmitted = read_buffer(root / "layered-passes/via-transmission.rgb32f")
    t = (.96*.96*.8) / (1-(.04*.8)**2)
    np.testing.assert_allclose(transmitted[13:20,13:20].mean((0,1)), t*t, rtol=0, atol=.025)

    corner = create(root / "cornell", "cornell", root / "unused")
    m, c = cook(args.vice, corner.root / "reference.viceproj", root / "cornell-cook.log")
    trace(args, m, c, root / "cornell-passes", 128, 5, 64)
    output = root / "cornell-passes"
    indirect = read_buffer(output / "indirect-diffuse.rgb32f")
    assert indirect.max() > .03, "Emissive light must reach at least one visible point via diffuse bounces"
    contributions = ("direct-diffuse", "direct-specular", "indirect-diffuse", "indirect-specular",
                     "emission", "background")
    np.testing.assert_allclose(sum(read_buffer(output / f"{name}.rgb32f") for name in contributions),
                               read_buffer(output / "beauty.rgb32f"), rtol=1e-5, atol=1e-5)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("vice", "capture", "trace"):
        parser.add_argument(f"--{name}", required=True, type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        args.output.mkdir()
        verify(args.output, args)
    else:
        with TemporaryDirectory(prefix="vice-progressive-") as directory:
            verify(Path(directory), args)
