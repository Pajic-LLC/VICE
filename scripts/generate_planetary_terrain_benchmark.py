#!/usr/bin/env python3
"""Generate the original, deterministic VICE planetary-terrain benchmark project."""

from __future__ import annotations

import argparse
from pathlib import Path
import shutil

PROJECT_DIR = Path(__file__).resolve().parents[1] / "examples" / "planetary-terrain-benchmark"
POLAR_RADIUS = 6_356_752.314245


def stable_id(prefix: int, value: int = 1) -> str:
    return f"{prefix:08x}-0000-4000-8000-{value:012x}"


def cube_mesh() -> str:
    faces = [
        ((0, 0, 1), [(-.5, -.5, .5), (.5, -.5, .5), (.5, .5, .5), (-.5, .5, .5)]),
        ((0, 0, -1), [(.5, -.5, -.5), (-.5, -.5, -.5), (-.5, .5, -.5), (.5, .5, -.5)]),
        ((1, 0, 0), [(.5, -.5, .5), (.5, -.5, -.5), (.5, .5, -.5), (.5, .5, .5)]),
        ((-1, 0, 0), [(-.5, -.5, -.5), (-.5, -.5, .5), (-.5, .5, .5), (-.5, .5, -.5)]),
        ((0, 1, 0), [(-.5, .5, .5), (.5, .5, .5), (.5, .5, -.5), (-.5, .5, -.5)]),
        ((0, -1, 0), [(-.5, -.5, -.5), (.5, -.5, -.5), (.5, -.5, .5), (-.5, -.5, .5)]),
    ]
    lines = [
        "vice-mesh-source 2",
        "name planetary_benchmark_opaque_box",
        f"id {stable_id(0x94000000, 0x616)}",
    ]
    for normal, corners in faces:
        for index, (x, y, z) in enumerate(corners):
            u, v = ((0, 0), (1, 0), (1, 1), (0, 1))[index]
            lines.append(
                f"vertex {x:.1f} {y:.1f} {z:.1f} 1 1 1 "
                f"{normal[0]} {normal[1]} {normal[2]} {u} {v}"
            )
    for face in range(6):
        first = face * 4
        lines.append(f"triangle {first} {first + 1} {first + 2}")
        lines.append(f"triangle {first} {first + 2} {first + 3}")
    return "\n".join(lines) + "\n"


def write_texture_assets(asset_root: Path) -> tuple[str, str, str, str]:
    texture_root = asset_root / "textures"
    texture_root.mkdir(parents=True, exist_ok=True)
    textures = [
        (stable_id(0x71000000, 1), "albedo-white", "255 255 255", "srgb"),
        (stable_id(0x71000000, 2), "normal-flat", "128 128 255", "linear"),
        (stable_id(0x71000000, 3), "orm-default", "255 150 255", "linear"),
        (stable_id(0x71000000, 4), "emissive-black", "0 0 0", "srgb"),
    ]
    ids = []
    for texture_id, name, rgb, color_space in textures:
        ppm_name = name + ".ppm"
        (texture_root / ppm_name).write_text(
            f"P3\n1 1\n255\n{rgb}\n", encoding="ascii"
        )
        (texture_root / (name + ".vtex")).write_text(
            "vice-texture-source 1\n"
            f"id {texture_id}\n"
            f'image "textures/{ppm_name}"\n'
            f"color_space {color_space}\n",
            encoding="ascii",
        )
        ids.append(texture_id)
    return tuple(ids)  # type: ignore[return-value]


def write_materials(asset_root: Path, textures: tuple[str, str, str, str]) -> list[str]:
    material_root = asset_root / "materials"
    material_root.mkdir(parents=True, exist_ok=True)
    base_texture, normal_texture, orm_texture, emissive_texture = textures
    variants = [
        ("limestone", (0.66, 0.59, 0.45), 0.0, 0.78),
        ("painted-steel", (0.18, 0.34, 0.48), 0.72, 0.31),
        ("oxidized-copper", (0.20, 0.43, 0.36), 0.64, 0.42),
        ("warm-concrete", (0.44, 0.40, 0.34), 0.0, 0.91),
    ]
    result = []
    for index, (name, color, metallic, roughness) in enumerate(variants, start=1):
        material_id = stable_id(0x70000000, index)
        result.append(material_id)
        content = (
            "vice-render-material 4\n"
            f"id {material_id}\n"
            'shader "shaders/vice_gpu_pbr_surface.hlsl"\n'
            "vertex vice_gpu_pbr_vs\n"
            "fragment vice_gpu_pbr_fs\n"
            f"base_color {color[0]:.3f} {color[1]:.3f} {color[2]:.3f} 1.0\n"
            f"metallic {metallic:.3f}\n"
            f"roughness {roughness:.3f}\n"
            f"base_color_texture {base_texture}\n"
            f"normal_texture {normal_texture}\n"
            f"orm_texture {orm_texture}\n"
            f"emissive_texture {emissive_texture}\n"
            "normal_scale 1.0\n"
            "emissive_color 0 0 0\n"
            "emissive_intensity 0\n"
            "sampler linear linear linear repeat repeat repeat 8\n"
        )
        (material_root / (name + ".vmat")).write_text(content, encoding="ascii")
    return result


def world_source(mesh_id: str, material_ids: list[str]) -> str:
    vehicle_physics_material = stable_id(0x20000000, 0x616)
    lines = [
        "vice-world-source 1",
        "# Deterministic, engine-owned planetary-terrain performance scene.",
        "world_clock 0 1000 0 0 1 0",
        f"resource {mesh_id}",
        *(f"resource {material_id}" for material_id in material_ids),
        f"material {vehicle_physics_material} \"Benchmark chassis\" 420 0.88 0.04 none",
        f"region 1 10 0 {POLAR_RADIUS:.6f} 0 0 0 0 full none",
        # The camera looks down the local north-pole tangent plane (-Z).
        (
            f"entity {stable_id(0x61620000, 1)} spatial 0 {POLAR_RADIUS + 2500:.6f} 5200 1 "
            "transform -0.10452846 0 0 0.99452190 1 1 1 "
            "camera perspective 64 0.1 50000 primary"
        ),
        (
            f"entity {stable_id(0x61620000, 2)} spatial 0 {POLAR_RADIUS + 10000:.6f} 0 1 "
            "transform 0.25881905 0 0 0.96592583 1 1 1 "
            "light directional 1.0 0.96 0.88 4.0 enabled"
        ),
        # Wide, static local road pad. It provides a stable receiver and a
        # conventional gravity-up surface for the benchmark vehicle.
        (
            f"entity {stable_id(0x61620000, 3)} spatial 0 {POLAR_RADIUS + 4:.6f} 0 1 "
            "transform 0 0 0 1 1100 2 15000 "
            f"rigid_box static 0.5 0.5 0.5 0 0 0 0 0 0 1 0 discrete solid material {vehicle_physics_material} "
            f"resource render_mesh {mesh_id} resource render_material {material_ids[3]}"
        ),
        # A real vehicle rigid body with a production vehicle component.
        (
            f"entity {stable_id(0x61620000, 4)} spatial 0 {POLAR_RADIUS + 5.8:.6f} 0 1 "
            "transform 0 0 0 1 1.7 0.65 3.6 "
            f"rigid_box dynamic 0.5 0.5 0.5 0 0 0 0 0 0 0 0 continuous solid material {vehicle_physics_material} "
            "vehicle 2.5 1.5 0 0.32 0.5 30000 3500 6000 12000 4000 0.5 1 1 0 0 0 "
            f"resource render_mesh {mesh_id} resource render_material {material_ids[1]}"
        ),
    ]

    # A fixed-seed 20 x 20 prop field supplies 400 opaque GPU-PBR receivers.
    # The same native box mesh is instanced at deterministic transforms; four
    # original source materials provide varied metallic and roughness response.
    count = 0
    for row in range(20):
        z = 5_200 - row * 540
        for column in range(20):
            x = -475 + column * 50
            count += 1
            material = material_ids[(row * 7 + column * 3) % len(material_ids)]
            width = 8 + ((row * 11 + column * 5) % 9)
            depth = 8 + ((row * 3 + column * 13) % 11)
            height = 14 + ((row * 17 + column * 7) % 64)
            yaw = ((row * 37 + column * 19) % 360) * 0.5
            # Rotation about local +Y keeps all props upright on the pole.
            import math
            half = math.radians(yaw) * 0.5
            qy = math.sin(half)
            qw = math.cos(half)
            entity_id = stable_id(0x61630000, count)
            y = POLAR_RADIUS + 5 + height * 0.5
            lines.append(
                f"entity {entity_id} spatial {x} {y:.6f} {z} 1 "
                f"transform 0 {qy:.8f} 0 {qw:.8f} {width} {height} {depth} "
                f"resource render_mesh {mesh_id} resource render_material {material}"
            )
    return "\n".join(lines) + "\n"


def generate_project(project_dir: Path = PROJECT_DIR) -> Path:
    asset_root = project_dir / "assets"
    (asset_root / "meshes").mkdir(parents=True, exist_ok=True)
    (asset_root / "worlds").mkdir(parents=True, exist_ok=True)
    shader_source = Path(__file__).resolve().parents[1] / "assets" / "shaders" / "vice_gpu_pbr_surface.hlsl"
    if not shader_source.is_file():
        raise FileNotFoundError(f"VICE GPU-PBR shader source is missing: {shader_source}")
    shader_root = asset_root / "shaders"
    shader_root.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(shader_source, shader_root / shader_source.name)
    mesh_id = stable_id(0x94000000, 0x616)
    (asset_root / "meshes" / "opaque_box.vmesh").write_text(cube_mesh(), encoding="ascii")
    textures = write_texture_assets(asset_root)
    materials = write_materials(asset_root, textures)
    (asset_root / "worlds" / "planetary_terrain.vworld").write_text(
        world_source(mesh_id, materials), encoding="ascii"
    )
    manifest = (
        "vice-project 1\n"
        f"id {stable_id(0x61610000, 1)}\n"
        'name "Planetary Terrain Benchmark"\n'
        'game_name "Planetary Terrain Benchmark"\n'
        'game_target "planetary-terrain-benchmark"\n'
        'assets "assets"\n'
        'startup_world "worlds/planetary_terrain.vworld"\n'
        "astronomy 1750518000 26.1224 -80.1373 "
        f"{POLAR_RADIUS:.6f} 8500 86164.0905 23.439291 280.46061837\n"
    )
    project_dir.mkdir(parents=True, exist_ok=True)
    manifest_path = project_dir / "planetary-terrain-benchmark.viceproj"
    manifest_path.write_text(manifest, encoding="ascii")
    return manifest_path


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project-dir", type=Path, default=PROJECT_DIR)
    args = parser.parse_args()
    manifest = generate_project(args.project_dir.resolve())
    print(manifest)
    print("Generated 400 deterministic opaque mesh instances and one vehicle.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
