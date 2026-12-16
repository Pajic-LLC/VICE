"""Cook and verify the analytic native renderer controls with Metal."""

import argparse
from math import cos, radians, sin
import os
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np

from metrics import hdr
from run import analytic, capture, cook
from scenes import Fixture, ROOT, sun
from validate_brdf_lut import unit_environment, validate


def furnace(root, args, env, shader, fragment, color, metallic, degrees):
    fixture = Fixture(root, "unit radiance", (0, 0, 3), 0, "black")
    angle = radians(degrees)
    points = [(x * cos(angle), y, -x * sin(angle))
              for x, y in ((-2, -2), (2, -2), (2, 2), (-2, 2))]
    fixture.quad("surface", fixture.material("surface", (*color, 1), 0, metallic), points)
    fixture.lights.append(sun(intensity=0))
    fixture.finish()
    unit_environment(fixture.assets / "environment")
    material = fixture.assets / "materials/surface.vmat"
    if shader != "vice_gpu_pbr_surface":
        material.write_text(material.read_text().replace("vice-render-material 4", "vice-render-material 5")
                            .replace("vice_gpu_pbr_surface", shader)
                            .replace("vice_gpu_pbr_vs", fragment.removesuffix("_fs") + "_vs")
                            .replace("vice_gpu_pbr_fs", fragment))
    source_root = args.shaders or ROOT / "assets/shaders"
    (fixture.assets / "shaders" / f"{shader}.hlsl").write_bytes(
        (source_root / f"{shader}.hlsl").read_bytes())
    manifest, content = cook(args.vice, root / "reference.viceproj", root / "cook.log", env)
    capture(args.capture, manifest, content, root / "native", (129, 129), 8, 1, 0, 1, env=env)
    return hdr(root / "native/0-raw.rgba16f", 129, 129)[64, 64]


def mirror_visibility(root, args):
    """A side wall blocks the hemisphere but leaves the central mirror rays clear."""
    env = {**os.environ, "VICE_REFERENCE_DISABLE": "taa,gi,ray-shadows",
           "VICE_GAMEPLAY_RENDER_PROFILE": "standard"}
    fixture = Fixture(root, "directional visibility", (0, 0, 3), 0, "black")
    fixture.quad("mirror", fixture.material("mirror", (1, 1, 1, 1), 0, 1),
                 [(-2, -2, 0), (2, -2, 0), (2, 2, 0), (-2, 2, 0)])
    fixture.boxes("baffle", fixture.material("baffle", (0, 0, 0, 1)),
                  [((.1, -2, 0), (.2, 2, .8))])
    fixture.lights.append(sun(intensity=0))
    fixture.finish()
    unit_environment(fixture.assets / "environment")
    if args.shaders:
        shader = "vice_gpu_pbr_surface.hlsl"
        (fixture.assets / "shaders" / shader).write_bytes((args.shaders / shader).read_bytes())
    manifest, content = cook(args.vice, root / "reference.viceproj", root / "cook.log", env)

    def region(name, view, disable=""):
        settings = {**env, "VICE_REFERENCE_DISABLE": env["VICE_REFERENCE_DISABLE"] + disable}
        capture(args.capture, manifest, content, root / name, (129, 129), 8, 1, 0, 1, view, env=settings)
        return hdr(root / name / "0-raw.rgba16f", 129, 129)[32:96, 60:66]

    ao = region("ao", 9)
    ray = region("ray", 13)
    specular = region("specular", 10)
    fallback = region("fallback", 10, ",reflections")
    print(f"Mirror visibility: AO {ao.mean():.4f}, ray {ray.mean():.4f}, "
          f"specular {specular.mean():.4f}, fallback {fallback.mean():.4f}", flush=True)
    if not 0 < ao.mean() < .95:
        raise AssertionError("The side wall must partially occlude the measured region")
    np.testing.assert_allclose(ray, 1, atol=.01, rtol=0)
    np.testing.assert_allclose(specular, 1, atol=.01, rtol=0)
    np.testing.assert_allclose(fallback, ao, atol=.01, rtol=0)


def verify(root, args):
    mirror_visibility(root / "mirror-visibility", args)
    environment = {**os.environ, "VICE_REFERENCE_DISABLE": "taa,ao,gi,reflections,ray-shadows",
                   "VICE_GAMEPLAY_RENDER_PROFILE": "standard"}
    analytic(args, root, environment)
    measured = validate(root / "brdf-lut", args.vice, args.capture, env=environment)
    print(f"BRDF LUT Fresnel: measured {measured.tolist()}, analytic RGB {[0.04] * 3}", flush=True)
    np.testing.assert_allclose(measured, 0.04, atol=.005, rtol=0)
    for shader, fragment in (
        ("vice_gpu_pbr_surface", "vice_gpu_pbr_fs"),
        ("vice_surface_v3", "vice_surface_fs"),
        ("vice_probe_surface_v3", "vice_probe_surface_fs"),
    ):
        measured = furnace(root / f"{shader}-dielectric", args, environment, shader, fragment,
                           (1, 1, 1), 0, 80)
        print(f"{shader} grazing white dielectric: {measured.tolist()}, expected unit radiance", flush=True)
        np.testing.assert_allclose(measured, 1, atol=.01, rtol=0)
        metal = (0.2, 0.5, 0.8)
        measured = furnace(root / f"{shader}-metal", args, environment, shader, fragment, metal, 1, 0)
        print(f"{shader} head-on smooth metal: {measured.tolist()}, expected {metal}", flush=True)
        np.testing.assert_allclose(measured, metal, atol=.01, rtol=0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vice", required=True, type=Path)
    parser.add_argument("--capture", required=True, type=Path)
    parser.add_argument("--output", type=Path, help="Keep fixture and capture logs in this new directory")
    parser.add_argument("--shaders", type=Path, help="Override the shaders in the furnace controls")
    parser.set_defaults(warmup=8)
    args = parser.parse_args()
    args.vice = args.vice.resolve()
    args.capture = args.capture.resolve()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args)
    else:
        with TemporaryDirectory(prefix="vice-render-regressions-") as directory:
            verify(Path(directory), args)
