"""Create analytic surface fixtures and check native linear lighting captures."""

import argparse
import math
from pathlib import Path
import shutil
import struct


PREFIX = "dfc77d1a-871a-4931-ad4b-"
IOR = 1.333


def resource(index):
    return PREFIX + f"{index:012x}"


def create(root):
    assets = root / "assets"
    for directory in ("shaders", "textures", "environment", "materials", "meshes", "worlds"):
        (assets / directory).mkdir(parents=True)
    source = Path(__file__).resolve().parents[1]
    shutil.copyfile(source / "assets/shaders/vice_surface_v3.hlsl", assets / "shaders/water.hlsl")
    (assets / "environment/unit.hdr").write_bytes(
        b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 4 +X 4\n" + bytes([128, 128, 128, 129]) * 16)
    (assets / "environment/unit.venv").write_text(
        f'vice-environment 1\nid {resource(1)}\nimage "environment/unit.hdr"\ncolor_space linear\n'
        'scope global\nintensity 1\nbackground_intensity 0\nrotation_degrees 0\n'
        'irradiance_size 8 4\nspecular_size 8 4\nspecular_mips 4\nbrdf_lut_size 8\nsamples 16\n',
        encoding="utf-8")
    for index, color in ((2, bytes([255, 255, 255])), (3, bytes([128, 128, 255]))):
        (assets / f"textures/{index}.ppm").write_bytes(b"P6\n1 1\n255\n" + color)
        (assets / f"textures/{index}.vtex").write_text(
            f'vice-texture-source 1\nid {resource(index)}\nimage "textures/{index}.ppm"\ncolor_space linear\n',
            encoding="utf-8")
    (assets / "materials/water.vmat").write_text(
        f"vice-render-material 5\nid {resource(4)}\n"
        'shader "shaders/water.hlsl"\nvertex vice_surface_vs\nfragment vice_water_surface_fs\n'
        f"base_color 0 0 0 0.5\nmetallic 0\nroughness 0.04\nbase_color_texture {resource(2)}\n"
        f"normal_texture {resource(3)}\norm_texture {resource(2)}\nemissive_texture {resource(2)}\n"
        "normal_scale 0\nemissive_color 0 0 0\nemissive_intensity 0\n"
        "sampler linear linear linear repeat repeat repeat 1\n", encoding="utf-8")
    (assets / "meshes/plane.vmesh").write_text(
        f"vice-mesh-source 2\nname plane\nid {resource(5)}\nvirtual_geometry dense\n"
        "vertex -8 0 -8 0.25 1 1 0 1 0 0 0\nvertex -8 0 8 0.25 1 1 0 1 0 0 1\n"
        "vertex 8 0 8 0.25 1 1 0 1 0 1 1\nvertex 8 0 -8 0.25 1 1 0 1 0 1 0\n"
        "triangle 0 1 2\ntriangle 0 2 3\n", encoding="utf-8")
    (assets / "worlds/site.vworld").write_text(
        f"vice-world-source 1\nregion 1 10 0 0 0 0 0 0 full none\n"
        f"resource {resource(4)}\nresource {resource(5)}\n"
        f"entity {resource(6)} spatial 0 3 0 1 transform -0.70710678 0 0 0.70710678 1 1 1 "
        "camera perspective 32 0.1 40 primary\n"
        f"entity {resource(7)} spatial 0 0 0 1 "
        f"resource render_mesh {resource(5)} resource render_material {resource(4)}\n",
        encoding="utf-8")
    (root / "water.viceproj").write_text(
        f'vice-project 1\nid {resource(8)}\nname "Water reference"\n'
        'game_target "water-reference"\nassets "assets"\nstartup_world "worlds/site.vworld"\n',
        encoding="utf-8")


def create_direct(root):
    create(root)
    assets = root / "assets"
    (assets / "environment/unit.venv").unlink()
    source = Path(__file__).resolve().parents[1]
    shutil.copyfile(source / "assets/shaders/vice_gpu_pbr_surface.hlsl", assets / "shaders/vice_gpu_pbr_surface.hlsl")
    material = assets / "materials/water.vmat"
    text = material.read_text(encoding="utf-8")
    material.write_text(
        text.replace("vice-render-material 5", "vice-render-material 4")
        .replace("shaders/water.hlsl", "shaders/vice_gpu_pbr_surface.hlsl")
        .replace("vice_surface_vs", "vice_gpu_pbr_vs")
        .replace("vice_water_surface_fs", "vice_gpu_pbr_fs")
        .replace("base_color 0 0 0 0.5", "base_color 0.5 0.5 0.5 1")
        .replace("roughness 0.04", "roughness 0.5"),
        encoding="utf-8")
    mesh = assets / "meshes/plane.vmesh"
    mesh.write_text(mesh.read_text(encoding="utf-8").replace(" 0.25 1 1 ", " 1 1 1 "), encoding="utf-8")
    with (assets / "worlds/site.vworld").open("a", encoding="utf-8") as world:
        world.write(f"entity {resource(9)} spatial 0 3 0 1 transform "
                    "-0.70710678 0 0 0.70710678 1 1 1 light directional 1 1 1 2 enabled\n")


def check(capture, view):
    """Read the center of an RGBA16 float inspection frame."""
    with capture.open("rb") as stream:
        width, height, _ = map(int, stream.readline().split())
        stream.seek((height // 2 * width + width // 2) * 8, 1)
        rgb = struct.unpack("<4e", stream.read(8))[:3]
    expected = {
        "water": ((IOR - 1.0) / (IOR + 1.0)) ** 2,
        "direct-diffuse": (1.0 - 0.04) * 0.5 * 2.0 / math.pi,
        "direct-specular": (2.0 * 0.04 / 4.0) / (math.pi * 0.5 ** 4),
    }[view]
    if any(not math.isfinite(value) or abs(value - expected) > 0.001 for value in rgb):
        raise ValueError(f"{view}: measured {rgb}, expected {expected:.6f}")
    print(f"{view}: measured {rgb}, expected {expected:.6f}.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--create", type=Path)
    group.add_argument("--create-direct", type=Path)
    group.add_argument("--check", type=Path)
    parser.add_argument("--view", default="water", choices=("water", "direct-diffuse", "direct-specular"))
    args = parser.parse_args()
    if args.create:
        create(args.create)
    elif args.create_direct:
        create_direct(args.create_direct)
    else:
        check(args.check, args.view)
