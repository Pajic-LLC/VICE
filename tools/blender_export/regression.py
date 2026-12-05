"""Exercise source, production bundle, staged VICE sources and real cooked assets."""

import argparse
import json
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from uuid import UUID
import zlib

import bpy
import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from cooked_audit import inspect_mesh, inspect_texture, inspect_material
from export import export_scene
from package_audit import audit, read_glb_json
from stage_material import stage as stage_material
from stage_meshes import stage as stage_meshes
from texture_channels import to_vice_tangent_normal


ID = UUID("a0be30f1-2f01-4ef5-9ed0-a65b6b81bde6")


def png(path):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    pixels = (b"\0" + b"\xab\xdd\x80\xff" * 32 + b"\xab\xdd\x80\x00" * 32) * 32
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 64, 32, 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(pixels)) + chunk(b"IEND", b""))


def fixture(root):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.mesh.primitive_plane_add()
    obj = bpy.context.object
    obj.name = "Card"
    mat = bpy.data.materials.new("Paint and mask")
    mat.use_nodes = True
    tree = mat.node_tree
    shader = tree.nodes.get("Principled BSDF")
    noise = tree.nodes.new("ShaderNodeTexNoise")
    tree.links.new(noise.outputs["Fac"], shader.inputs["Roughness"])
    path = root / "source.png"
    png(path)
    image = bpy.data.images.load(str(path))
    image.pack()
    texture = tree.nodes.new("ShaderNodeTexImage")
    texture.image = image
    tree.links.new(texture.outputs["Color"], shader.inputs["Base Color"])
    tree.links.new(texture.outputs["Alpha"], shader.inputs["Alpha"])
    shader.inputs["Transmission Weight"].default_value = .35
    mat["vice_surface"] = "foliage"
    mat["vice_water_parameters"] = {"ior": 1.333, "absorption": [0.3, 0.1, 0.4]}
    obj.data.materials.append(mat)

    parent = bpy.data.objects.new("Assembly", None)
    bpy.context.scene.collection.objects.link(parent)
    obj.parent = parent
    duplicate = obj.copy()
    duplicate.name = "Card instance"
    duplicate.location.x = 3
    bpy.context.scene.collection.objects.link(duplicate)
    obj.modifiers.new("Extra triangles", "TRIANGULATE")
    nodes = bpy.data.node_groups.new("Evaluate placement", "GeometryNodeTree")
    nodes.interface.new_socket(name="Geometry", in_out="INPUT", socket_type="NodeSocketGeometry")
    nodes.interface.new_socket(name="Geometry", in_out="OUTPUT", socket_type="NodeSocketGeometry")
    start = nodes.nodes.new("NodeGroupInput")
    end = nodes.nodes.new("NodeGroupOutput")
    transform = nodes.nodes.new("GeometryNodeTransform")
    transform.inputs["Translation"].default_value = (0, 0, 1)
    nodes.links.new(start.outputs["Geometry"], transform.inputs["Geometry"])
    nodes.links.new(transform.outputs["Geometry"], end.inputs["Geometry"])
    obj.modifiers.new("Geometry Nodes", "NODES").node_group = nodes

    bpy.ops.object.camera_add(location=(0, 0, 5))
    bpy.context.scene.camera = bpy.context.object
    bpy.ops.object.light_add(type="POINT", location=(0, 2, 5))
    bpy.context.scene.world = None
    bpy.ops.wm.save_as_mainfile(filepath=str(root / "fixture.blend"))
    return path


def run(root, vice):
    source_normal = Image.new("RGBA", (1, 1), (91, 30, 210, 42))
    assert to_vice_tangent_normal(source_normal).getpixel((0, 0)) == (91, 225, 210, 42)
    original = fixture(root)
    bundle = root / "bundle"
    export_scene(bundle, [{"object": "Card", "material": "Paint and mask", "uv": "UVMap",
                           "channel": "Roughness", "size": 32, "margin": 2}])
    summary = audit(bundle)
    assert summary["source_triangles"] == summary["glb"]["triangles"] == 4, summary
    assert summary["source_material_triangles"] == summary["glb"]["material_triangles"]
    assert {"POSITION", "NORMAL", "TEXCOORD_0", "TANGENT"} <= summary["glb"]["primitive_attributes"].keys()
    doc = read_glb_json(bundle / "scene.glb")
    nodes = {node["name"]: node for node in doc["nodes"]}
    assert nodes["Assembly"]["children"] == [doc["nodes"].index(nodes["Card"]), doc["nodes"].index(nodes["Card instance"])]
    assert len(doc["extensions"]["KHR_lights_punctual"]["lights"]) == 1
    sidecar = json.loads((bundle / "scene.vice.json").read_text())
    assert sidecar["scene"]["camera"]
    mat = sidecar["materials"]["Paint and mask"]
    assert mat["vice"]["water_parameters"]["ior"] == 1.333
    assert any(item["feature"] == "Runtime transmission mapping" for item in sidecar["warnings"])
    image = sidecar["images"]["source.png"]
    assert image["size"] == [64, 32]
    assert (bundle / image["files"][0]["path"]).read_bytes() == original.read_bytes()
    with Image.open(bundle / mat["baked"]["Roughness"]["path"]) as baked:
        assert baked.size == (32, 32) and np.std(np.asarray(baked)[5:-5, 5:-5]) > 1
    # Stage the procedural map separately at its own size. Base color retains the original dimensions.
    mapping = {"id": str(ID), "uv": "UVMap", "surface": "masked_foliage",
               "channels": {"base_color": {"image": "source.png"}, "roughness": {"bake": "Roughness"}}}
    assets = root / "assets"
    material_source = stage_material(bundle, assets, "Paint and mask", mapping)
    bindings = stage_meshes(bundle, assets, {"Paint and mask": mapping}, ID, "dense")
    assert sum(chunk["triangles"] for mesh in bindings["meshes"] for part in mesh["primitives"]
               for chunk in part["chunks"]) == 4
    world = assets / "worlds"
    world.mkdir()
    (world / "test.vworld").write_text("vice-world-source 1\nregion 1 10 0 0 0 0 0 0 full none\n")
    project = root / "fixture.viceproj"
    project.write_text(f'vice-project 1\nid {ID}\nname "Blender fidelity fixture"\n'
                       'game_target "blender-fixture"\nassets "assets"\nstartup_world "worlds/test.vworld"\n')
    output = subprocess.run([str(vice), "project", "build", str(project)],
                            capture_output=True, text=True, check=False)
    if output.returncode:
        raise RuntimeError(output.stdout + output.stderr)
    built = json.loads(output.stdout)["data"]
    content = Path(built["runtime_content_root"]) / built["project_id"]
    for source in sorted((assets / "meshes").glob("*.vmesh")):
        report = inspect_mesh(source, content / "meshes" / (source.stem + ".vmeshc"))
        assert report["position_bounds"][0][1] in [0, 1], report
    for source in sorted((assets / "textures").glob("*.vtex")):
        report = inspect_texture(source, content / "textures" / (source.stem + ".vtexc"))
        if "alpha_coverage" in report:
            assert all(mip["coverage"] == .5 for mip in report["alpha_coverage"]
                       if mip["resolution"][0] >= 2), report
    inspect_material(material_source, content / "materials" / (material_source.stem + ".vmatc"))
    print("VICE Blender fidelity regression passed")



def animated_fixture(root):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.object.armature_add()
    armature = bpy.context.object
    bone = armature.pose.bones[0]
    bone.rotation_mode = "XYZ"
    bone.rotation_euler.y = 0
    bone.keyframe_insert(data_path="rotation_euler", frame=1)
    bone.rotation_euler.y = .5
    bone.keyframe_insert(data_path="rotation_euler", frame=10)
    bpy.context.scene.frame_set(1)
    bpy.ops.mesh.primitive_plane_add()
    obj = bpy.context.object
    obj.parent = armature
    weights = obj.vertex_groups.new(name=bone.name)
    weights.add(list(range(len(obj.data.vertices))), 1, "REPLACE")
    obj.modifiers.new("Weighted rig", "ARMATURE").object = armature
    bundle = root / "animated"
    export_scene(bundle)
    doc = read_glb_json(bundle / "scene.glb")
    parts = [primitive for mesh in doc["meshes"] for primitive in mesh["primitives"]]
    assert {"JOINTS_0", "WEIGHTS_0", "NORMAL", "TANGENT"} <= parts[0]["attributes"].keys()
    assert len(doc["skins"]) == 1 and len(doc["skins"][0]["joints"]) == 1
    assert any(channel["target"]["path"] == "rotation" for animation in doc["animations"]
               for channel in animation["channels"])
    print("VICE Blender animated interchange regression passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vice", required=True, type=Path)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    with TemporaryDirectory(prefix="vice-blender-regression-") as folder:
        run(Path(folder), args.vice.resolve())
        animated_fixture(Path(folder))
