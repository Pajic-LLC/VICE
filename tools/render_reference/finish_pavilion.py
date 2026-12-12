"""Prepare the pavilion's shared radiance and evaluated Blender architecture."""

import argparse
from math import radians
from pathlib import Path
import sys

import bmesh
import bpy
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bake_probe import bake

# Millimetre radii and metre UV repeat lengths for the as-built finishes.
EDGES = {
    "platform": (.016, 2),
    "front_treads": (.012, 2),
    "roof_slab": (.022, 2.5),
    "sidewalls": (.018, 2.4),
    "roof_columns": (.016, 2),
    "glazing_frame": (.003, 1),
    "terracotta_baguettes": (.004, 1),
    "screen_rails": (.003, 1),
    "polished_sill": (.005, 1),
    "accent_planter": (.014, 1.3),
    "courtyard_wall": (.021, 2.4),
    "terrace_bench": (.009, 1),
    "clerestory_reveals": (.003, 1),
}


def bevel(path, radius, repeat):
    lines = path.read_text().splitlines()
    points = [tuple(map(float, line.split()[1:4])) for line in lines if line.startswith("vertex ")]
    if not points or len(points) % 24:
        raise ValueError(f"{path}: expected six quad faces per solid")
    model = bmesh.new()
    for start in range(0, len(points), 24):
        corners = {}
        for polygon in range(start, start + 24, 4):
            face = []
            for point in points[polygon:polygon+4]:
                if point not in corners:
                    corners[point] = model.verts.new(point)
                face.append(corners[point])
            model.faces.new(face)
    model.normal_update()
    bmesh.ops.bevel(model, geom=list(model.edges), offset=radius, segments=3,
                   affect="EDGES", clamp_overlap=True)
    bmesh.ops.triangulate(model, faces=list(model.faces))
    model.normal_update()

    vertices = []
    triangles = []
    for face in model.faces:
        normal = tuple(face.normal)
        # Stable metric projection per dominant geometric face. Millimetre
        # fillets retain highlights even when their UV seams are subpixel.
        dimension = int(np.argmax(np.abs(normal)))
        u_axis, v_axis = ((2,1), (0,2), (0,1))[dimension]
        indices = []
        for vertex in face.verts:
            point = tuple(vertex.co)
            indices.append(len(vertices))
            vertices.append((*point,1,1,1,*normal, point[u_axis]/repeat, -point[v_axis]/repeat))
        triangles.append(indices)
    model.free()
    with path.open("w") as stream:
        stream.write("\n".join(lines[:4]) + "\n")
        np.savetxt(stream, vertices, fmt="vertex " + " ".join(["%.9g"] * 11))
        np.savetxt(stream, triangles, fmt="triangle %d %d %d")


def atmosphere(output, temporary):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "OPEN_EXR"
    scene.render.image_settings.color_depth = "32"
    scene.render.image_settings.color_mode = "RGBA"
    scene.cycles.samples = 8
    scene.cycles.use_denoising = False
    camera = bpy.data.objects.new("Atmosphere probe", bpy.data.cameras.new("Pinhole"))
    scene.collection.objects.link(camera)
    scene.camera = camera
    camera.rotation_mode = "QUATERNION"
    scene.world = bpy.data.worlds.new("Maritime subtropical clear sky")
    scene.world.use_nodes = True
    nodes = scene.world.node_tree.nodes
    sky = nodes.new("ShaderNodeTexSky")
    sky.sky_type = "NISHITA"
    sky.sun_elevation = radians(51)
    sky.sun_rotation = radians(-90)
    sky.sun_disc = False  # The two renderers share a separate finite directional sun.
    sky.air_density = 1.0
    sky.dust_density = 1.25
    sky.ozone_density = 1.0
    background = nodes.get("Background")
    background.inputs["Strength"].default_value = .13
    scene.world.node_tree.links.new(sky.outputs["Color"], background.inputs["Color"])
    temporary.mkdir()
    bake(scene, (0,0,0), temporary, output, 192)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture", type=Path)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    assets = args.fixture / "assets"
    for name, (radius, repeat) in EDGES.items():
        bevel(assets / "meshes" / f"{name}.vmesh", radius, repeat)
    atmosphere(assets / "environment/sky.hdr", args.fixture / "sky-faces")
    manifest = assets / "environment/sky.venv"
    manifest.write_text(manifest.read_text().replace("specular_size 128 64", "specular_size 512 256")
                        .replace("specular_mips 8", "specular_mips 10"))


if __name__ == "__main__":
    main()
