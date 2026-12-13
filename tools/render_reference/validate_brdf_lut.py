"""Check the native normal-incidence dielectric reflection against Fresnel F0."""

import argparse
import os
from pathlib import Path

import numpy as np

from metrics import hdr
from run import capture, cook
from scenes import Fixture


def unit_environment(directory):
    with (directory / "sky.hdr").open("wb") as output:
        output.write(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 8 +X 16\n")
        for _ in range(8):
            output.write(bytes((2, 2, 0, 16, 144, 128, 144, 128, 144, 128, 144, 129)))


def validate(directory, vice, executable, shader=None, env=None):
    directory.mkdir(parents=True)
    fixture = Fixture(directory, "dielectric-lut-endpoint", (0, 0, 3), 0, "black")
    fixture.quad("dielectric", fixture.material("dielectric", (0, 0, 0, 1), 0),
                 [(-2,-2,0), (2,-2,0), (2,2,0), (-2,2,0)])
    fixture.finish()
    # Unit incident radiance yields the normal-incidence Fresnel term at the eye.
    unit_environment(fixture.assets / "environment")
    if shader:
        target = fixture.assets / "shaders/vice_gpu_pbr_surface.hlsl"
        target.write_bytes(shader.read_bytes())
    if env is None:
        env = {**os.environ, "VICE_REFERENCE_DISABLE": "taa,ao,gi,reflections",
               "VICE_GAMEPLAY_RENDER_PROFILE": "standard"}
    manifest, content = cook(vice, directory / "reference.viceproj", directory / "cook.log", env)
    capture(executable, manifest, content, directory / "native", (129,129), 8, 1, 0, 1,
            view=10, env=env)
    return hdr(directory / "native/0-raw.rgba16f", 129, 129)[64,64]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vice", required=True, type=Path)
    parser.add_argument("--capture", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--shader", type=Path, help="Optional baseline indexed PBR shader")
    args = parser.parse_args()
    measured = validate(args.output, args.vice, args.capture, args.shader)
    print("Native RGB", measured.tolist(), "analytic RGB", [0.04] * 3)
    np.testing.assert_allclose(measured, 0.04, atol=.005, rtol=0)


if __name__ == "__main__":
    main()
