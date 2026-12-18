"""Native neutral-material check: Blender staging, cooking, and Metal rendering."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "blender_export"))

from stage_material import stage
from scenes import Fixture, sun, uid

WIDTH, HEIGHT = 384, 200
ALBEDO, NORMALS, DIRECT_DIFFUSE, DIRECT_SPECULAR = 1, 2, 4, 5
SWATCHES = (
    ("warm", -0.89, [0.46, 0.23, 0.135, 1]),
    ("gray", 0.89, [0.28, 0.28, 0.28, 1]),
)


def run(command, log):
    env = {**os.environ, "VICE_REFERENCE_DISABLE": "taa"}
    with log.open("wb") as stream:
        process = subprocess.run(
            [str(part) for part in command], env=env, stdout=stream, stderr=subprocess.STDOUT,
        )
    if process.returncode:
        raise RuntimeError(f"{log}: {log.read_text(errors='replace')[-1500:]}")


def create_project(path, *, use_skin, intensity):
    fixture = Fixture(path, "Skin swatches", (0.0, 0.0, 4.4), 0, "black", 43)
    fixture.lights = [sun(-75, intensity, (1.0, 1.0, 1.0))]
    author = path / "author"
    author.mkdir()
    (author / "scene.vice.json").write_text(json.dumps({
        "schema": "vice.blender.scene",
        "version": 1,
        "materials": {name: {} for name, _, _ in SWATCHES},
        "warnings": [],
    }))
    for name, x, base_factor in SWATCHES:
        fixture.materials[name] = {}
        material = stage(author, fixture.assets, name, {
            "surface": "skin",
            "channels": {},
            "base_factor": base_factor,
            "id": uid(f"mat/{name}"),
            "uv": "UVMap",
            "roughness": 0.53,
        })
        if not use_skin:
            # Keep the same opaque per-draw path and all authored inputs.
            material.write_text(material.read_text().replace(
                "fragment vice_skin_fs", "fragment vice_surface_fs",
            ))
        fixture.sphere(name, name, (x, 0.0, 0.0), 0.78)
    fixture.finish()
    return path / "reference.viceproj"


def capture(path, tools, *, use_skin, intensity, views):
    path.mkdir()
    project = create_project(path, use_skin=use_skin, intensity=intensity)
    cook = path / "cook.log"
    run([tools / "vice_cli" / "vice", "project", "build", project], cook)
    built = json.loads(cook.read_text())["data"]
    for view in views:
        destination = path / f"view{view}"
        destination.mkdir()
        run([
            tools / "render_reference" / "vice_render_reference",
            built["runtime_manifest"], built["runtime_content_root"], destination,
            WIDTH, HEIGHT, 2, 1, 0, 1, view,
        ], path / f"view{view}.log")


def pixels(path, view):
    with (path / f"view{view}" / "0-raw.rgba16f").open("rb") as stream:
        stream.readline()
        return np.frombuffer(stream.read(), dtype="<f2").reshape(HEIGHT, WIDTH, 4)[:, :, :3].astype(float)


def verify(ordinary, skin, dark):
    baseline, candidate = pixels(ordinary, DIRECT_DIFFUSE), pixels(skin, DIRECT_DIFFUSE)
    skin_spec, ordinary_spec = pixels(skin, DIRECT_SPECULAR), pixels(ordinary, DIRECT_SPECULAR)
    albedo, normals = pixels(skin, ALBEDO), pixels(skin, NORMALS)
    np.testing.assert_array_equal(albedo, pixels(ordinary, ALBEDO))
    np.testing.assert_array_equal(normals, pixels(ordinary, NORMALS))
    neutral = (albedo[:, :, 0] > 0.25) & (np.abs(albedo[:, :, 0] - albedo[:, :, 1]) < 0.01)
    assert np.count_nonzero(neutral) > 100, "neutral swatch is missing"
    grazing = neutral & (baseline.max(axis=2) == 0) & (candidate[:, :, 0] > 0.0003)
    count = int(np.count_nonzero(grazing))
    assert count > 40, "skin did not illuminate a measurable band beyond the original terminator"
    red, green, blue = candidate[grazing].mean(axis=0)
    assert red > green > blue >= 0, "neutral grazing band lacks the expected spectral falloff"
    assert pixels(dark, DIRECT_DIFFUSE)[neutral].max() == 0, "skin adds light with no source"
    assert 0 < skin_spec[neutral].max() < ordinary_spec[neutral].max(), "skin specular peak is not reduced"
    assert not np.any(skin_spec[grazing] > 0.00003), "skin adds specular outside front-side illumination"
    print(f"PASS: {count} grazing pixels, mean linear RGB = ({red:.8f}, {green:.8f}, {blue:.8f})")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="New scratch output directory")
    parser.add_argument("--tools", type=Path, required=True, help="Build tools directory containing vice_cli and render_reference")
    args = parser.parse_args()
    output = args.out.resolve()
    output.mkdir(parents=True, exist_ok=False)
    tools = args.tools.resolve()
    ordinary, skin, dark = (output / part for part in ("ordinary", "skin", "dark"))
    views = (ALBEDO, NORMALS, DIRECT_DIFFUSE, DIRECT_SPECULAR)
    capture(ordinary, tools, use_skin=False, intensity=2.0, views=views)
    capture(skin, tools, use_skin=True, intensity=2.0, views=views)
    capture(dark, tools, use_skin=True, intensity=0.0, views=(DIRECT_DIFFUSE,))
    verify(ordinary, skin, dark)


if __name__ == "__main__":
    main()
