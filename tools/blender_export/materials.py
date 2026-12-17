"""Inventory authored shader data and losslessly archive original image files."""

import hashlib
from pathlib import Path
import shutil

import bpy


def value(item):
    if isinstance(item, (float, int, str, bool)) or item is None:
        return item
    if hasattr(item, "to_dict"):
        return {key: value(element) for key, element in item.to_dict().items()}
    if hasattr(item, "__iter__"):
        return [value(element) for element in item]
    return str(item)


def properties(owner):
    return {key[5:]: value(owner[key]) for key in owner.keys() if key.startswith("vice_")}


def scalar_texture_source(socket):
    """Read the scalar graph used by Blender's glTF metallic-roughness importer."""
    if not socket.is_linked:
        return None
    link, = socket.links
    factor = 1.0
    if link.from_node.type == "MATH" and link.from_node.operation == "MULTIPLY":
        first, second = link.from_node.inputs[:2]
        if first.is_linked == second.is_linked or link.from_node.use_clamp:
            return None
        linked, constant = (first, second) if first.is_linked else (second, first)
        factor = constant.default_value
        link, = linked.links
    node = link.from_node
    component = "A" if link.from_socket.name == "Alpha" else "R"
    if node.type == "SEPARATE_COLOR":
        channels = {"Red": "R", "Green": "G", "Blue": "B"}
        if node.mode != "RGB" or link.from_socket.name not in channels or not node.inputs[0].is_linked:
            return None
        component = channels[link.from_socket.name]
        link, = node.inputs[0].links
        if link.from_socket.name != "Color":
            return None
        node = link.from_node
    if node.type != "TEX_IMAGE" or node.image is None:
        return None
    return {"image": node.image.name, "component": component}, factor


class Sources:
    def __init__(self, root):
        self.root = root
        self.warnings = []
        self.images = {}

    def warn(self, owner, feature, action):
        entry = {"owner": owner, "feature": feature, "action": action}
        if entry not in self.warnings:
            self.warnings.append(entry)
            print(f"VICE export warning | {owner} | {feature} | {action}", flush=True)

    def image(self, image, owner):
        name = image.name
        if name in self.images:
            return name
        record = {
            "size": list(image.size),
            "color_space": image.colorspace_settings.name,
            "alpha_mode": image.alpha_mode,
            "source": image.source,
            "files": [],
        }
        self.images[name] = record
        packed = [(entry.filepath, entry.packed_file.data) for entry in image.packed_files]
        filepath = bpy.path.abspath(image.filepath, library=image.library)
        files = packed
        if not packed:
            if image.source == "TILED":
                files = [(filepath.replace("<UDIM>", str(tile.number)), None) for tile in image.tiles]
                self.warn(owner, f"{name} tiled UVs",
                          "Keep the tile archives and bake to supported UV atlases for runtime.")
            elif image.source == "FILE":
                files = [(filepath, None)]
            else:
                self.warn(owner, f"{name} ({image.source})",
                          "Pack or save the authored pixels to a file before exporting.")
        for filename, contents in files:
            source = Path(filename)
            if contents is None and not source.is_file():
                self.warn(owner, f"Missing image {filename}", "Relink or pack the original image.")
                continue
            if contents is None:
                with source.open("rb") as stream:
                    digest = hashlib.file_digest(stream, "sha256").hexdigest()
            else:
                digest = hashlib.sha256(contents).hexdigest()
            suffix = source.suffix.lower() or "." + image.file_format.lower()
            relative = Path("originals") / (digest + suffix)
            destination = self.root / relative
            destination.parent.mkdir(exist_ok=True)
            if not destination.exists():
                if contents is None:
                    shutil.copyfile(source, destination)
                else:
                    destination.write_bytes(contents)
            record["files"].append({
                "original": source.name,
                "path": relative.as_posix(),
                "sha256": digest,
                "bytes": destination.stat().st_size,
            })
        return name

    def shader(self, tree, owner, ancestry=()):
        if not tree:
            return None
        if tree in ancestry:
            raise ValueError(f"{owner}: recursive shader group {tree.name}")
        nodes = []
        for node in sorted(tree.nodes, key=lambda item: item.name):
            record = {
                "name": node.name,
                "type": node.bl_idname,
                "inputs": {socket.identifier: value(socket.default_value)
                           for socket in node.inputs if hasattr(socket, "default_value")
                           and socket.type not in {"OBJECT", "MATERIAL", "COLLECTION"}},
                "parameters": {key: value(getattr(node, key))
                               for key in ("operation", "blend_type", "space", "uv_map", "projection",
                                           "extension", "interpolation", "distribution", "attribute_name",
                                           "is_active_output", "mute")
                               if hasattr(node, key)},
            }
            if getattr(node, "image", None):
                record["image"] = self.image(node.image, owner)
            if getattr(node, "node_tree", None):
                record["group"] = self.shader(node.node_tree, owner, (*ancestry, tree))
            nodes.append(record)
        links = sorted([link.from_node.name, link.from_socket.identifier,
                        link.to_node.name, link.to_socket.identifier] for link in tree.links)
        return {"nodes": nodes, "links": links}

    def material(self, material, baked):
        name = material.name
        tree = material.node_tree
        output = next((node for node in tree.nodes if node.type == "OUTPUT_MATERIAL"
                       and node.is_active_output), None) if tree else None
        surface = output.inputs["Surface"] if output else None
        shader = surface.links[0].from_node if surface and surface.is_linked else None
        authored = properties(material)
        if tree and (not shader or shader.type != "BSDF_PRINCIPLED"):
            self.warn(name, "Non-Principled or mixed surface",
                      "Supply baked interchange channels and an explicit VICE material mapping.")
        if output:
            for feature in ("Volume", "Displacement"):
                if output.inputs[feature].is_linked:
                    self.warn(name, feature, "Author an equivalent runtime effect or bake displacement to geometry.")
        if shader and shader.type == "BSDF_PRINCIPLED":
            standard = {"Base Color", "Metallic", "Roughness", "Alpha", "Normal", "Emission Color",
                        "Emission Strength", "Transmission Weight", "IOR", "Coat Weight",
                        "Coat Roughness", "Coat Normal", "Sheen Weight", "Sheen Roughness",
                        "Sheen Tint", "Specular IOR Level", "Specular Tint"}
            defaults = {"Subsurface Weight": 0, "Anisotropic IOR Level": 0, "Anisotropic Rotation": 0,
                        "Coat IOR": 1.5, "Thin Film Thickness": 0}
            for socket in shader.inputs:
                key = socket.name
                if key not in standard and (socket.is_linked or key in defaults
                                             and abs(socket.default_value - defaults[key]) > 1e-5):
                    self.warn(name, key, "Author a VICE material mapping for this Principled input.")
                if key not in standard or key in baked or not socket.is_linked:
                    continue
                if key in {"Metallic", "Roughness"} and scalar_texture_source(socket) is not None:
                    continue
                link = socket.links[0]
                node = link.from_node
                if node.type == "NORMAL_MAP" and key == "Normal":
                    color = node.inputs["Color"]
                    node = color.links[0].from_node if color.is_linked else node
                if node.type != "TEX_IMAGE":
                    self.warn(name, f"Linked {key}", "Bake this input to the target UV set before runtime use.")
        if authored.get("surface") in {"water", "foliage"} or (
                shader and shader.type == "BSDF_PRINCIPLED"
                and (shader.inputs["Transmission Weight"].is_linked
                     or shader.inputs["Transmission Weight"].default_value > 0)):
            self.warn(name, "Runtime transmission mapping",
                      "Verify the authored water or foliage transport against the VICE shader and offline reference.")
        return {
            "diffuse_color": list(material.diffuse_color),
            "backface_culling": material.use_backface_culling,
            "surface_render_method": material.surface_render_method,
            "vice": authored,
            "baked": baked,
            "shader": self.shader(tree, name),
        }
