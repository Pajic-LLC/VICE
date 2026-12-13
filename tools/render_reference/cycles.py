"""Render the generated reference fixture in Blender 4.5 Cycles."""

import argparse
import json
from math import pi, radians, tan
from pathlib import Path
import sys

import bpy
from mathutils import Quaternion
import numpy as np


def axis(v):
    return v[0], -v[2], v[1]


def texture(nodes, assets, name):
    path = str(assets / "textures" / f"{name}.png")
    node = nodes.new("ShaderNodeTexImage")
    node.image = bpy.data.images.load(path, check_existing=True)
    declaration = (assets / "textures" / f"{name}.vtex").read_text()
    color_space = next(line.split()[1] for line in declaration.splitlines()
                       if line.startswith("color_space "))
    node.image.colorspace_settings.name = {"linear": "Non-Color", "srgb": "sRGB"}[color_space]
    return node


def multiply(tree, socket, factor):
    node = tree.nodes.new("ShaderNodeMath")
    node.operation = "MULTIPLY"
    tree.links.new(socket, node.inputs[0])
    node.inputs[1].default_value = factor
    return node.outputs[0]


def material(name, desc, assets):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    tree = mat.node_tree
    nodes, link = tree.nodes, tree.links.new
    bsdf = nodes.get("Principled BSDF")
    output = nodes.get("Material Output")
    color = desc["color"]
    if desc["kind"] == "water":
        glass = nodes.new("ShaderNodeBsdfGlass")
        glass.inputs["Color"].default_value = (1, 1, 1, 1)
        glass.inputs["IOR"].default_value = 1.333
        glass.inputs["Roughness"].default_value = desc["rough"]
        link(glass.outputs[0], output.inputs["Surface"])
        absorption = nodes.new("ShaderNodeVolumeAbsorption")
        absorption.inputs["Color"].default_value = (0, 0, 0, 1)
        absorption.inputs["Density"].default_value = 4 * color[3]
        link(absorption.outputs[0], output.inputs["Volume"])
        return mat

    base = texture(nodes, assets, desc["diffuse"])
    tint = nodes.new("ShaderNodeMixRGB")
    tint.blend_type = "MULTIPLY"
    tint.inputs[0].default_value = 1
    tint.inputs[2].default_value = color
    link(base.outputs["Color"], tint.inputs[1])
    link(tint.outputs[0], bsdf.inputs["Base Color"])
    orm = texture(nodes, assets, desc["orm"])
    channels = nodes.new("ShaderNodeSeparateColor")
    link(orm.outputs["Color"], channels.inputs[0])
    link(multiply(tree, channels.outputs["Green"], desc["rough"]), bsdf.inputs["Roughness"])
    link(multiply(tree, channels.outputs["Blue"], desc["metallic"]), bsdf.inputs["Metallic"])
    bsdf.inputs["Emission Color"].default_value = color
    bsdf.inputs["Emission Strength"].default_value = desc["emission"]

    if desc["normal_scale"]:
        source = texture(nodes, assets, desc["normal"])
        separation = nodes.new("ShaderNodeSeparateColor")
        combined = nodes.new("ShaderNodeCombineColor")
        link(source.outputs["Color"], separation.inputs[0])
        strength = desc["normal_scale"]
        for channel, scale in (("Red", strength), ("Green", -strength)):
            remap = nodes.new("ShaderNodeMath")
            remap.operation = "MULTIPLY_ADD"
            link(separation.outputs[channel], remap.inputs[0])
            remap.inputs[1].default_value = scale
            remap.inputs[2].default_value = .5 * (1 - scale)
            link(remap.outputs[0], combined.inputs[channel])
        link(separation.outputs["Blue"], combined.inputs["Blue"])
        normal = nodes.new("ShaderNodeNormalMap")
        link(combined.outputs[0], normal.inputs["Color"])
        link(normal.outputs["Normal"], bsdf.inputs["Normal"])

    if desc["kind"] == "glass":
        bsdf.inputs["Transmission Weight"].default_value = 1.0
        bsdf.inputs["IOR"].default_value = 1.50

    if desc["kind"] == "leaf":
        # Approximate two-sided reflectance and transmission with independent
        # closures. Cycles traces transmitted illumination through other leaves.
        for closure in ("ShaderNodeBsdfDiffuse", "ShaderNodeBsdfTranslucent"):
            node = nodes.new(closure)
            if closure == "ShaderNodeBsdfDiffuse":
                reflection = node
            else:
                transmission = node
        link(tint.outputs[0], reflection.inputs["Color"])
        link(tint.outputs[0], transmission.inputs["Color"])
        scatter = nodes.new("ShaderNodeMixShader")
        scatter.inputs[0].default_value = .22
        link(reflection.outputs[0], scatter.inputs[1])
        link(transmission.outputs[0], scatter.inputs[2])
        # Preserve dielectric highlights over the two diffuse lobes.
        sheen = nodes.new("ShaderNodeBsdfGlossy")
        sheen.inputs["Roughness"].default_value = desc["rough"]
        surface = nodes.new("ShaderNodeMixShader")
        fresnel = nodes.new("ShaderNodeFresnel")
        fresnel.inputs["IOR"].default_value = 1.5
        link(fresnel.outputs[0], surface.inputs[0])
        link(scatter.outputs[0], surface.inputs[1])
        link(sheen.outputs[0], surface.inputs[2])
        alpha = nodes.new("ShaderNodeMath")
        alpha.operation = "GREATER_THAN"
        alpha.inputs[1].default_value = .5
        link(base.outputs["Alpha"], alpha.inputs[0])
        clip = nodes.new("ShaderNodeMixShader")
        link(alpha.outputs[0], clip.inputs[0])
        link(nodes.new("ShaderNodeBsdfTransparent").outputs[0], clip.inputs[1])
        link(surface.outputs[0], clip.inputs[2])
        link(clip.outputs[0], output.inputs["Surface"])
    return mat


def mesh(scene, obj, mat, assets):
    vertices, triangles = [], []
    with (assets / "meshes" / f"{obj['mesh']}.vmesh").open() as source:
        for line in source:
            kind, *data = line.split()
            if kind == "vertex":
                vertices.append(tuple(map(float, data)))
            elif kind == "triangle":
                triangles.append(tuple(map(int, data)))
    name = obj["mesh"]
    data = bpy.data.meshes.new(name)
    points = [axis(v[:3]) for v in vertices]
    if obj["depth"] is not None:
        # The matched top is the dielectric interface. Close the medium just
        # beneath the opaque bed so Cycles can integrate volumetric absorption.
        points.extend((x, y, z - obj["depth"] - .01) for x, y, z in points[:4])
        triangles.extend(((4,6,5), (4,7,6)))
        for i in range(4):
            j = (i + 1) % 4
            triangles.extend(((i,i+4,j+4), (i,j+4,j)))
    data.from_pydata(points, [], triangles)
    data.update()
    if obj["depth"] is None:
        data.polygons.foreach_set("use_smooth", np.ones(len(triangles), dtype=np.bool_))
        data.normals_split_custom_set_from_vertices([axis(v[6:9]) for v in vertices])
        uv = data.uv_layers.new(name="Source UV")
        indices = np.empty(len(data.loops), dtype=np.int32)
        data.loops.foreach_get("vertex_index", indices)
        uv.uv.foreach_set("vector", np.array([(v[9], 1-v[10]) for v in vertices],
                                              dtype=np.float32)[indices].ravel())
    data.materials.append(mat)
    instance = bpy.data.objects.new(obj.get("name", name), data)
    instance.location = axis(obj.get("position", (0, 0, 0)))
    scene.collection.objects.link(instance)


def orient(obj, pitch):
    obj.rotation_mode = "QUATERNION"
    obj.rotation_quaternion = Quaternion((1, 0, 0), pi/2 + radians(pitch))


def build(root):
    desc = json.loads((root / "scene.json").read_text())
    assets = root / "assets"
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    materials = {name: material(name, item, assets) for name, item in desc["materials"].items()}
    for obj in desc["objects"]:
        mesh(scene, obj, materials[obj["material"]], assets)
    lens = bpy.data.cameras.new("Reference camera")
    lens.sensor_fit = "VERTICAL"
    lens.lens = lens.sensor_height / (2*tan(radians(desc["fov"])/2))
    lens.clip_start, lens.clip_end = desc["near"], desc["far"]
    camera = bpy.data.objects.new(lens.name, lens)
    scene.collection.objects.link(camera)
    scene.camera = camera
    orient(camera, desc["pitch"])
    for item in desc["lights"]:
        data = bpy.data.lights.new("Reference sun", "SUN")
        data.angle = radians(.5357)
        data.energy = item["intensity"]
        data.color = item["color"]
        light = bpy.data.objects.new(data.name, data)
        scene.collection.objects.link(light)
        orient(light, item["pitch"])

    scene.world = bpy.data.worlds.new("Shared linear HDR environment")
    scene.world.use_nodes = True
    tree = scene.world.node_tree
    env = tree.nodes.new("ShaderNodeTexEnvironment")
    env.image = bpy.data.images.load(str(assets / "environment/sky.hdr"))
    incoming = tree.nodes.new("ShaderNodeNewGeometry").outputs["Incoming"]
    reverse = tree.nodes.new("ShaderNodeVectorMath")
    reverse.operation = "SCALE"
    reverse.inputs["Scale"].default_value = -1
    tree.links.new(incoming, reverse.inputs[0])
    tree.links.new(reverse.outputs[0], env.inputs["Vector"])
    tree.links.new(env.outputs["Color"], tree.nodes.get("Background").inputs["Color"])
    return scene, desc


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("width", type=int)
    parser.add_argument("height", type=int)
    parser.add_argument("samples", type=int)
    parser.add_argument("frames", type=int)
    parser.add_argument("step", type=float)
    parser.add_argument("--save-blend", type=Path)
    args = parser.parse_args(sys.argv[sys.argv.index("--")+1:])
    scene, desc = build(args.fixture)
    scene.render.engine = "CYCLES"
    scene.render.resolution_x, scene.render.resolution_y = args.width, args.height
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "OPEN_EXR"
    scene.render.image_settings.color_depth = "32"
    scene.render.image_settings.color_mode = "RGB"
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.exposure = 0
    scene.view_settings.gamma = 1
    scene.cycles.device = "CPU"
    scene.cycles.samples = args.samples
    scene.cycles.seed = 73
    scene.cycles.use_animated_seed = False
    scene.cycles.use_adaptive_sampling = False
    scene.cycles.use_denoising = False
    scene.cycles.max_bounces = 12
    scene.cycles.transparent_max_bounces = 24
    scene.cycles.volume_bounces = 2
    scene.render.use_motion_blur = False
    if args.save_blend:
        scene.camera.location = axis(desc["camera"])
        bpy.ops.file.pack_all()
        bpy.ops.wm.save_as_mainfile(filepath=str(args.save_blend), compress=True)
    for i in range(args.frames):
        scene.camera.location = axis((desc["camera"][0] + args.step*i, *desc["camera"][1:]))
        scene.render.filepath = str(args.output / f"{i}.exr")
        bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    main()
