"""Bake explicitly selected Principled inputs on named mesh UV charts."""

import hashlib
import math

import bpy


CHANNELS = {
    "Base Color": "srgb", "Roughness": "linear", "Metallic": "linear",
    "Alpha": "linear", "Emission Color": "srgb", "Transmission Weight": "linear",
    "Ambient Occlusion": "linear", "Normal": "linear",
}


def bake_requests(root, requests):
    result = {}
    for request in requests:
        object_name = request["object"]
        material_name = request["material"]
        channel = request["channel"]
        size = request.get("size", 2048)
        margin = request.get("margin", 16)
        uv = request["uv"]
        if (channel not in CHANNELS or type(size) is not int or not 16 <= size <= 8192
                or type(margin) is not int or not 0 <= margin < size // 2):
            raise ValueError(f"Invalid bake channel, resolution or margin: {request}")
        if channel in result.get(material_name, {}):
            raise ValueError(f"{material_name}: duplicate {channel} bake")
        owner = bpy.context.scene.objects.get(object_name)
        if not owner or owner.type != "MESH" or not owner.data.uv_layers.get(uv):
            raise ValueError(f"{object_name}: expected a mesh with UV layer {uv}")
        original = bpy.data.materials.get(material_name)
        used = {slot.material for slot in owner.material_slots}
        if not original or used != {original} or not original.node_tree:
            raise ValueError(f"{object_name}: bake target must use only {material_name}")
        active = bpy.context.view_layer.objects.active
        selected = tuple(bpy.context.selected_objects)
        original_engine = bpy.context.scene.render.engine
        previous_device = bpy.context.scene.cycles.device
        target = owner.copy()
        target.data = owner.data.copy()
        material = original.copy()
        image = bpy.data.images.new("VICE channel bake", size, size, alpha=False)
        try:
            bpy.context.scene.collection.objects.link(target)
            for slot in target.material_slots:
                slot.material = material
            tree = material.node_tree
            output = next(node for node in tree.nodes if node.type == "OUTPUT_MATERIAL"
                          and node.is_active_output)
            shader = next((node for node in tree.nodes if node.name == request.get("node")), None)
            if shader is None and output.inputs["Surface"].is_linked:
                shader = output.inputs["Surface"].links[0].from_node
            if not shader or (channel != "Ambient Occlusion" and channel not in shader.inputs):
                raise ValueError(f"{material_name}: select a shader node that exposes {channel}")
            if channel == "Normal" and shader != output.inputs["Surface"].links[0].from_node:
                raise ValueError(f"{material_name}: normal bake requires the active surface")
            image.colorspace_settings.name = "sRGB" if CHANNELS[channel] == "srgb" else "Non-Color"
            destination = tree.nodes.new("ShaderNodeTexImage")
            destination.image = image
            for node in tree.nodes:
                node.select = False
            destination.select = True
            tree.nodes.active = destination
            bake_type = "NORMAL" if channel == "Normal" else "EMIT"
            if bake_type == "EMIT":
                emission = tree.nodes.new("ShaderNodeEmission")
                tree.links.new(emission.outputs[0], output.inputs["Surface"])
                if channel == "Ambient Occlusion":
                    ao = tree.nodes.new("ShaderNodeAmbientOcclusion")
                    distance = float(request.get("distance", 1.0))
                    if not math.isfinite(distance) or distance <= 0:
                        raise ValueError("Ambient occlusion bake distance must be finite and positive")
                    ao.inputs["Distance"].default_value = distance
                    tree.links.new(ao.outputs["AO"], emission.inputs["Color"])
                else:
                    socket = shader.inputs[channel]
                    if socket.is_linked:
                        tree.links.new(socket.links[0].from_socket, emission.inputs["Color"])
                    elif socket.type == "RGBA":
                        emission.inputs["Color"].default_value = socket.default_value
                    else:
                        emission.inputs["Color"].default_value = (socket.default_value,) * 3 + (1.0,)
            for obj in selected:
                obj.select_set(False)
            target.select_set(True)
            bpy.context.view_layer.objects.active = target
            bpy.context.scene.render.engine = "CYCLES"
            bpy.context.scene.cycles.device = "CPU"
            same_visibility = owner.hide_render
            owner.hide_render = True
            try:
                outcome = bpy.ops.object.bake(type=bake_type, uv_layer=uv, margin=margin, normal_space="TANGENT")
            finally:
                owner.hide_render = same_visibility
            if outcome != {"FINISHED"}:
                raise RuntimeError(f"{material_name}: {channel} bake failed")
            key = hashlib.sha256(f"{material_name}\0{channel}".encode()).hexdigest()[:24]
            relative = f"bakes/{key}.png"
            path = root / relative
            path.parent.mkdir(exist_ok=True)
            image.file_format = "PNG"
            image.filepath_raw = str(path)
            image.save()
            digest = hashlib.sha256(path.read_bytes()).hexdigest()
            result.setdefault(material_name, {})[channel] = {
                "path": relative, "uv": uv, "size": [size, size], "sha256": digest,
                "color_space": CHANNELS[channel], "object": object_name,
            }
        finally:
            mesh = target.data
            bpy.data.objects.remove(target, do_unlink=True)
            bpy.data.meshes.remove(mesh)
            bpy.data.materials.remove(material)
            bpy.data.images.remove(image)
            bpy.context.scene.render.engine = original_engine
            bpy.context.scene.cycles.device = previous_device
            for obj in selected:
                obj.select_set(True)
            bpy.context.view_layer.objects.active = active
    return result
