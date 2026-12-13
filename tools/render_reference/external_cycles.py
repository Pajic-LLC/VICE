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
    parser.add_argument("--passes", action="store_true", help="Write named scene-linear Cycles passes to a multilayer EXR")
    parser.add_argument("--opaque", action="store_true", help="Replace Principled transmission with zero for a controlled ablation")
    parser.add_argument("--frames", type=int, default=1)
    parser.add_argument("--step", type=float, default=0, help="Camera translation along VICE world X per captured frame")
    parser.add_argument("--disable-emission", action="append", default=[],
                        help="For a diagnostic ablation, mute emission on the named imported material")
    args = parser.parse_args(sys.argv[sys.argv.index("--")+1:])

    if args.frames < 1:
        parser.error("--frames must be positive")
    if args.frames > 1:
        args.output.mkdir()
    desc = json.loads((args.fixture / "scene.json").read_text())
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(args.asset))
    scene = bpy.context.scene
    for obj in list(scene.objects):
        if obj.type in {"CAMERA", "LIGHT"}:
            bpy.data.objects.remove(obj, do_unlink=True)

    if args.opaque:
        for material in bpy.data.materials:
            if not material.use_nodes:
                continue
            for node in material.node_tree.nodes:
                if node.type == "BSDF_PRINCIPLED":
                    transmission = node.inputs["Transmission Weight"]
                    for link in list(transmission.links):
                        material.node_tree.links.remove(link)
                    transmission.default_value = 0

    for name in args.disable_emission:
        material = bpy.data.materials.get(name)
        if material is None or not material.use_nodes:
            raise ValueError(f"Unknown emission material {name}")
        closures = [node for node in material.node_tree.nodes if node.type == "BSDF_PRINCIPLED"]
        if not closures:
            raise ValueError(f"No Principled emitter in {name}")
        for node in closures:
            strength = node.inputs["Emission Strength"]
            for link in list(strength.links):
                material.node_tree.links.remove(link)
            strength.default_value = 0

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
    if args.passes:
        scene.render.image_settings.file_format = "OPEN_EXR_MULTILAYER"
        layer = scene.view_layers[0]
        for name in ("diffuse_direct", "diffuse_indirect", "diffuse_color",
                     "glossy_direct", "glossy_indirect", "glossy_color",
                     "transmission_direct", "transmission_indirect", "transmission_color",
                     "shadow", "emit", "environment", "z", "normal"):
            setattr(layer, "use_pass_" + name, True)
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
    for i in range(args.frames):
        if args.frames > 1:
            camera.location.x = desc["camera"][0] + args.step * i
            scene.render.filepath = str(args.output / f"{i}.exr")
        bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    main()
