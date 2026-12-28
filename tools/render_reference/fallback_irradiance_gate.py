#!/usr/bin/env python3
"""Native scene-linear test: identical gray cards must see the same diffuse sky.

This uses native game rendering and cooking, not a standalone shading formula.
It uses only the public engine shaders and synthesized meshes and texels.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import statistics
import struct
import subprocess


def identifier(n):
    return f"dfc77d1a-871a-4931-ad4b-{n:012d}"


def write_fixture(root, intensity):
    assets = root / "assets"
    for sub in ("meshes", "materials", "environment", "textures", "shaders", "worlds"):
        (assets / sub).mkdir(parents=True, exist_ok=True)
    (root / "gray.viceproj").write_text(
        f'vice-project 1\nid {identifier(80)}\nname "Gray parity"\ngame_target "gray-parity"\n'
        'assets "assets"\nstartup_world "worlds/cards.vworld"\n')
    # Never let a synthetic default light confound the sky-only comparison.
    world = ["vice-world-source 1", "region 1 10 0 0 0 0 0 0 full none",
             f"entity {identifier(61)} spatial 0 3 0 1 transform -0.70710678 0 0 0.70710678 1 1 1 camera perspective 32 0.1 40 primary",
             f"entity {identifier(62)} spatial 0 3 0 1 transform -0.70710678 0 0 0.70710678 1 1 1 light directional 1 1 1 {0.00001 if intensity is not None else 4.2} enabled"]
    if intensity is not None:
        shaders = Path(__file__).resolve().parents[2] / "assets/shaders"
        for i, texel in [(2, bytes([255, 255, 255])), (3, bytes([128, 128, 255]))]:
            (assets / f"textures/{i}.ppm").write_bytes(b"P6\n1 1\n255\n" + texel)
            (assets / f"textures/{i}.vtex").write_text(
                f'vice-texture-source 1\nid {identifier(i)}\nimage "textures/{i}.ppm"\ncolor_space linear\n')
        for version, material, file, entry in [(3, 10, "vice_surface_v3", "vice_surface"),
                                               (4, 4, "vice_gpu_pbr_surface", "vice_gpu_pbr")]:
            shutil.copyfile(shaders / f"{file}.hlsl", assets / f"shaders/{file}.hlsl")
            (assets / f"materials/v{version}.vmat").write_text(
                f'vice-render-material {version}\nid {identifier(material)}\nshader "shaders/{file}.hlsl"\n'
                f'vertex {entry}_vs\nfragment {entry}_fs\nbase_color .18 .18 .18 1\nmetallic 0\nroughness 1\n'
                f'base_color_texture {identifier(2)}\nnormal_texture {identifier(3)}\norm_texture {identifier(2)}\n'
                f'emissive_texture {identifier(2)}\nnormal_scale 0\nemissive_color 0 0 0\nemissive_intensity 0\n'
                'sampler linear linear linear repeat repeat repeat 1\n')
            world.append(f"resource {identifier(material)}")
        (assets / "environment/unit.hdr").write_bytes(
            b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 4 +X 4\n" + bytes([128,128,128,129]) * 16)
        (assets / "environment/sky.venv").write_text(
            f'vice-environment 1\nid {identifier(12)}\nimage "environment/unit.hdr"\ncolor_space linear\n'
            f'intensity {intensity}\nrotation_degrees 0\nirradiance_size 8 4\nspecular_size 8 4\n'
            'specular_mips 4\nbrdf_lut_size 8\nsamples 32\n')
    for mesh, color in [(15, ".18 .18 .18"), (5, "1 1 1")]:
        if intensity is None and mesh == 5:
            continue
        vertices = [("-.26 0 -.6", "0 0"), ("-.26 0 .6", "0 1"),
                                           (".26 0 .6", "1 1"), (".26 0 -.6", "1 0")]
        (assets / f"meshes/tile{mesh}.vmesh").write_text(
            f"vice-mesh-source 2\nname tile\nid {identifier(mesh)}\nvirtual_geometry dense\n"
            + "".join(f"vertex {v} {color} 0 1 0 {uv}\n" for v, uv in vertices)
            + "triangle 0 1 2\ntriangle 0 2 3\n")
        world.append(f"resource {identifier(mesh)}")
    for index, (x, mesh, material) in enumerate([(-.57, 5, 4), (0, 5, 10), (.57, 15, None)]):
        if intensity is None and material is not None:
            continue
        world.append(f"entity {identifier(70+index)} spatial {x} 0 0 1 resource render_mesh {identifier(mesh)}"
                     + (f" resource render_material {identifier(material)}" if material is not None else ""))
    (assets / "worlds/cards.vworld").write_text("\n".join(world) + "\n")


def center_rgb(path):
    with path.open("rb") as f:
        if tuple(map(int, f.readline().split())) != (129, 129, 0):
            raise ValueError("Unexpected readback header")
        raw = f.read()
    return [[statistics.median(struct.unpack_from("<4e", raw, 8 * (y * 129 + xx))[ch]
                               for y in range(62, 67) for xx in range(x - 2, x + 3))
             for ch in range(3)] for x in (21, 64, 106)]


def run(args):
    args.output.mkdir(parents=True, exist_ok=False)
    env = {**os.environ, "VICE_GAMEPLAY_RENDER_PROFILE": "standard",
           "VICE_REFERENCE_DISABLE": "ao,gi,reflections"}
    measurements = {}
    for sky, intensity in [("white", 1.), ("dim", .25), ("black", 0.), ("unauthored", None)]:
        root = args.output / sky
        write_fixture(root, intensity)
        res = subprocess.run([args.vice, "project", "build", root / "gray.viceproj"],
                             check=True, capture_output=True, text=True, env=env)
        build = json.loads(res.stdout)["data"]
        cap = root / "capture"
        cap.mkdir()
        # View 8 isolates sky irradiance once AO/GI are disabled on all paths.
        # Comparing beauty would also count the physically separate specular lobe.
        subprocess.run([args.capture, build["runtime_manifest"], build["runtime_content_root"],
                        cap, "129", "129", "6", "1", "0", "1", "8"], check=True, env=env)
        measurements[sky] = tiles = center_rgb(cap / "0-raw.rgba16f")
        if intensity is None:
            # Unmaterialed meshes now receive procedural sky irradiance instead of
            # the old constant hemisphere fill.
            if any(not (v > 0.01) for v in tiles[-1]):
                raise AssertionError(f"Procedural sky IBL missing on fallback mesh: {tiles[-1]}")
            if tiles[-1][2] <= tiles[-1][0]:
                raise AssertionError(f"Procedural sky fill should be cooler than the old warm hemisphere: {tiles[-1]}")
        elif any(abs(v - intensity * .18 * .96) > .0005 for tile in tiles for v in tile):
            raise AssertionError(f"Diffuse parity failed for {sky}: {tiles}")
    (args.output / "measurements.json").write_text(json.dumps(measurements, indent=2) + "\n")
    print("PASS: full, quarter, black, and unauthored sky diffuse controls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vice", type=Path, required=True)
    parser.add_argument("--capture", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    run(parser.parse_args())
