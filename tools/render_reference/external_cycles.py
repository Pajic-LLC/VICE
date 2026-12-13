"""Render original glTF geometry and material semantics in Blender Cycles."""

import argparse
import json
from math import pi, radians, tan
from pathlib import Path
import sys

import bpy
from mathutils import Matrix, Quaternion

def axis(v):
    return v[0], -v[2], v[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("asset", type=Path)
    parser.add_argument("fixture", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("width", type=int)
    parser.add_argument("height", type=int)
    parser.add_argument("samples", type=int)
    args = parser.parse_args(sys.argv[sys.argv.index("--")+1:])

    desc = json.loads((args.fixture / "scene.json").read_text())
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(args.asset))
    scene = bpy.context.scene
    for obj in list(scene.objects):
        if obj.type in {"CAMERA", "LIGHT"}:
            bpy.data.objects.remove(obj, do_unlink=True)

    scale = desc.get("unit_scale", 1)
    if scale != 1:
        for obj in scene.objects:
            if obj.parent is None:
                obj.matrix_world = Matrix.Scale(scale, 4) @ obj.matrix_world

    lens = bpy.data.cameras.new("Shared camera")
    lens.sensor_fit = "VERTICAL"
    lens.lens = lens.sensor_height / (2*tan(radians(desc["fov"])/2))
    lens.clip_start, lens.clip_end = desc["near"], desc["far"]
    camera = bpy.data.objects.new(lens.name, lens)
    scene.collection.objects.link(camera)
    scene.camera = camera
    camera.location = axis(desc["camera"])
    camera.rotation_mode = "QUATERNION"
    if "quaternion" in desc:
        x, y, z, w = desc["quaternion"]
        camera.rotation_quaternion = Quaternion((1, 0, 0), pi/2) @ Quaternion((w, x, y, z))
    else:
        camera.rotation_quaternion = Quaternion((1, 0, 0), pi/2 + radians(desc["pitch"]))

    scene.world = bpy.data.worlds.new("Shared linear HDR environment")
    scene.world.use_nodes = True
    tree = scene.world.node_tree
    env = tree.nodes.new("ShaderNodeTexEnvironment")
    env.image = bpy.data.images.load(str(args.fixture / "assets/environment/sky.hdr"))
    incoming = tree.nodes.new("ShaderNodeNewGeometry").outputs["Incoming"]
    reverse = tree.nodes.new("ShaderNodeVectorMath")
    reverse.operation = "SCALE"
    reverse.inputs["Scale"].default_value = -1
    tree.links.new(incoming, reverse.inputs[0])
    tree.links.new(reverse.outputs[0], env.inputs["Vector"])
    tree.links.new(env.outputs["Color"], tree.nodes.get("Background").inputs["Color"])

    scene.render.engine = "CYCLES"
    scene.render.resolution_x, scene.render.resolution_y = args.width, args.height
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "OPEN_EXR"
    scene.render.image_settings.color_depth = "32"
    scene.render.image_settings.color_mode = "RGB"
    scene.render.filepath = str(args.output)
    scene.cycles.device = "CPU"
    scene.cycles.samples = args.samples
    scene.cycles.seed = 73
    scene.cycles.use_adaptive_sampling = False
    scene.cycles.use_denoising = False
    scene.cycles.max_bounces = 12
    scene.cycles.transparent_max_bounces = 24
    bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    main()
