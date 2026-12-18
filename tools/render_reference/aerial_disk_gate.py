"""Native Metal A/B guard for material aerial perspective versus the sky pass."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess

import numpy as np

from scenes import Fixture, sun, uid

WIDTH = 193
CENTER = WIDTH // 2
SHADERS = {3: "vice_surface_v3.hlsl", 4: "vice_gpu_pbr_surface.hlsl"}


def command(args, log):
    env = {**os.environ, "VICE_GAMEPLAY_RENDER_PROFILE": "standard",
           "VICE_REFERENCE_DISABLE": "ao,gi,reflections,taa"}
    call = subprocess.run([str(a) for a in args], capture_output=True, env=env)
    log.write_bytes(call.stdout + b"\n" + call.stderr)
    if call.returncode:
        raise RuntimeError(f"{log.name}: {log.read_text(errors='replace')[-1500:]}")
    return call.stdout


def scenario(path, *, version, distance, sky=False, zero_density=False):
    f = Fixture(path, "Neutral aerial perspective", (0, 0, 0), 0, "black", 36, 350)
    f.lights = [sun(0, 1.5, (1, 1, 1))]
    black = f.material("black", (0, 0, 0, 1), rough=1)
    side = distance * 0.20
    z = -distance
    points = [(-side,-side,z),(side, -side, z),(side, side,z),(-side,side,z)]
    if sky:
        # Leave the visible disk uncovered next to an off-axis black card.
        points = [(-23,-17,z),(-3,-17,z),(-3,17,z),(-23,17,z)]
    f.quad("tile", black, points, tint=(0, 0, 0))
    f.finish()
    if sky:
        environment = f.assets / "environment" / "sky.venv"
        environment.write_text(environment.read_text().replace("background_intensity 1", "background_intensity 0"))
    world = f.assets / "worlds" / "scene.vworld"
    rows = world.read_text().splitlines()
    rows[-1] = (f"entity {uid('light/0')} spatial 0 0 0 1 transform "
                "0 1 0 0 1 1 1 light directional 1 1 1 1.5 enabled")
    world.write_text("\n".join(rows) + "\n")
    if version == 3:
        material = f.assets / "materials" / "black.vmat"
        material.write_text(material.read_text().replace("vice-render-material 4", "vice-render-material 3")
                            .replace(SHADERS[4], SHADERS[3])
                            .replace("vice_gpu_pbr_vs", "vice_surface_vs")
                            .replace("vice_gpu_pbr_fs", "vice_surface_fs"))
    if zero_density:
        # Use the native material shader with an isolated measurement override,
        # not a production environment setting or a separately modelled result.
        shader = f.assets / "shaders" / SHADERS[version]
        source = shader.read_text()
        control = "const float density = max(atmosphere_parameters.w, 0.0);"
        # V3's traced skin-receiver term uses the same density for its
        # extra contribution. Disable each read in the fixture so transport
        # is consistently off when both material features are present.
        count = source.count(control)
        if count not in ((1, 2) if version == 3 else (1,)):
            raise ValueError(f"Unexpected number of v{version} aerial density reads: {count}")
        shader.write_text(source.replace(control, "const float density = 0.0;"))
    return path / "reference.viceproj"


def pixels(path):
    with path.open("rb") as stream:
        width, height, _ = map(int, stream.readline().split())
        if (width, height) != (WIDTH, WIDTH):
            raise ValueError(f"Invalid capture size {width}x{height}")
        return np.frombuffer(stream.read(), dtype="<f2").reshape(height, width, 4)[:, :, :3].astype(float)


def capture(project, tools, exposures=(1,)):
    manifest = json.loads(command([tools / "vice_cli" / "vice", "project", "build", project],
                                  project.parent / "cook.log"))["data"]
    frames = []
    for exposure in exposures:
        output = project.parent / f"capture-{exposure}"
        output.mkdir()
        command([tools / "render_reference" / "vice_render_reference",
                 manifest["runtime_manifest"], manifest["runtime_content_root"], output,
                 WIDTH, WIDTH, 3, 1, 0, exposure, 0], output / "capture.log")
        frames.append(pixels(output / "0-raw.rgba16f"))
    return frames


def validate(output, tools):
    output.mkdir(parents=True, exist_ok=False)
    all_values = {}
    for version in (3, 4):
        def grab(name, distance, exposures=(1,), **flags):
            project = scenario(output / f"v{version}-{name}", version=version,
                               distance=distance, **flags)
            return capture(project, tools, exposures)

        near = grab("near", 5)[0]
        far, half, double = grab("far", 150, (1, .5, 2))
        disabled = grab("switch-off", 150, zero_density=True)[0]
        sky = grab("sky", 150, sky=True)[0]
        sky_disabled = grab("sky-switch-off", 150, sky=True, zero_density=True)[0]

        np.testing.assert_array_equal(far, half)
        np.testing.assert_array_equal(far, double)
        center = far[CENTER, CENTER]
        halo = far[CENTER, CENTER + 8]
        near_center = near[CENTER, CENTER]
        assert np.max(disabled[70:120,70:120]) == 0, f"v{version}: haze survives zero density"
        assert np.all(center > 0) and np.allclose(center / near_center, 29.05, rtol=.009)
        assert np.all(np.abs(center - halo) <= .04 * halo), f"v{version}: a visible disk leaks into material haze"
        np.testing.assert_array_equal(sky[:, CENTER-3:], sky_disabled[:, CENTER-3:])
        sky_disk = sky[CENTER, CENTER]
        assert sky_disk.mean() > sky[CENTER, CENTER + 8].mean() * 2.0
        all_values[f"v{version}"] = {"near": near_center.tolist(), "far": center.tolist(),
                                    "halo": halo.tolist(), "sky_disk": sky_disk.tolist()}
        print(f"PASS v{version}: distance, smooth halo, unchanged sky disk, zero-density switch-off, exposure")

    (output / "measurements.json").write_text(json.dumps(all_values, indent=2) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tools", type=Path, required=True, help="Built VICE tools directory")
    parser.add_argument("--out", type=Path, required=True, help="New scratch output folder")
    args = parser.parse_args()
    validate(args.out.resolve(), args.tools.resolve())
