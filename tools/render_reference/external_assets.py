"""Stage independent glTF 2.0 fixtures and declare every known semantic loss."""

import argparse
import base64
from hashlib import sha256
from io import BytesIO
import json
from math import cos, radians, sin, tan
from pathlib import Path
import shutil
import struct
import sys
from urllib.parse import unquote, urlsplit

import numpy as np
from PIL import Image

from scenes import Fixture, ROOT, uid, values

sys.path.insert(0, str(ROOT / "tools/blender_export"))
from stage_meshes import DTYPES, WIDTHS, primitive_integrity

WRAP = {33071: "clamp", 33648: "mirror", 10497: "repeat"}


class Asset:
    def __init__(self, path):
        self.path = path.resolve()
        self.hashes = {}
        raw = self.read_file(self.path)
        embedded = None
        if path.suffix.lower() == ".glb":
            magic, version, size = struct.unpack_from("<4sII", raw)
            if (magic, version, size) != (b"glTF", 2, len(raw)):
                raise ValueError("Invalid GLB 2.0 header")
            json_length, tag = struct.unpack_from("<I4s", raw, 12)
            if tag != b"JSON":
                raise ValueError("Missing GLB JSON")
            end = 20 + json_length
            self.doc = json.loads(raw[20:end])
            if end < size:
                binary_length, tag = struct.unpack_from("<I4s", raw, end)
                if tag != b"BIN\0" or end + 8 + binary_length > size:
                    raise ValueError("Invalid GLB BIN chunk")
                embedded = raw[end + 8:end + 8 + binary_length]
        else:
            self.doc = json.loads(raw)
        if self.doc["asset"]["version"] != "2.0":
            raise ValueError("Expected glTF 2.0")
        self.buffers = []
        for item in self.doc.get("buffers", []):
            data = self.uri(item["uri"]) if "uri" in item else embedded
            if data is None or len(data) < item["byteLength"]:
                raise ValueError("Truncated glTF buffer")
            self.buffers.append(memoryview(data)[:item["byteLength"]])

    def read_file(self, path):
        name = path.relative_to(self.path.parent).as_posix()
        data = path.read_bytes()
        self.hashes[name] = sha256(data).hexdigest()
        return data

    def uri(self, uri):
        if uri.startswith("data:"):
            header, payload = uri.split(",", 1)
            if header.endswith(";base64"):
                return base64.b64decode(payload, validate=True)
            raise ValueError("Unsupported inline URI")
        parsed = urlsplit(uri)
        if parsed.scheme or parsed.netloc or parsed.query or parsed.fragment:
            raise ValueError("Asset references must use local files")
        return self.read_file((self.path.parent / unquote(parsed.path)).resolve())

    def view(self, index):
        item = self.doc["bufferViews"][index]
        start = item.get("byteOffset", 0)
        end = start + item["byteLength"]
        if "extensions" in item or not 0 <= start <= end <= len(self.buffers[item["buffer"]]):
            raise ValueError("Unsupported or invalid buffer view")
        return self.buffers[item["buffer"]][start:end], item

    def accessor(self, index):
        item = self.doc["accessors"][index]
        if "sparse" in item or "bufferView" not in item:
            raise ValueError("Reference staging requires dense accessors")
        view, binding = self.view(item["bufferView"])
        dtype = np.dtype(DTYPES[item["componentType"]])
        width = WIDTHS[item["type"]]
        pitch = width * dtype.itemsize
        stride = binding.get("byteStride", pitch)
        start = item.get("byteOffset", 0)
        count = item["count"]
        if count < 1 or start < 0 or stride < pitch or start + (count - 1)*stride + pitch > len(view):
            raise ValueError("Invalid glTF accessor bounds")
        data = np.ndarray((count, width), dtype=dtype, buffer=view, offset=start,
                          strides=(stride, dtype.itemsize))
        if item.get("normalized"):
            data = np.maximum(-1, data.astype("f") / np.iinfo(dtype).max)
        return data

    def image(self, texture):
        source = self.doc["textures"][texture]["source"]
        item = self.doc["images"][source]
        raw = self.uri(item["uri"]) if "uri" in item else self.view(item["bufferView"])[0]
        with Image.open(BytesIO(raw)) as image:
            return image.convert("RGBA")


def transform(node):
    if "matrix" in node:
        return np.asarray(node["matrix"]).reshape(4, 4).T
    x, y, z, w = node.get("rotation", (0, 0, 0, 1))
    matrix = np.eye(4)
    matrix[:3, :3] = ((1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w)),
                      (2*(x*y+z*w), 1-2*(x*x+z*z), 2*(y*z-x*w)),
                      (2*(x*z-y*w), 2*(y*z+x*w), 1-2*(x*x+y*y)))
    matrix[:3, :3] *= node.get("scale", (1, 1, 1))
    matrix[:3, 3] = node.get("translation", (0, 0, 0))
    return matrix


def walk(doc):
    def visit(index, parent, ancestors):
        if index in ancestors:
            raise ValueError("Cyclic scene hierarchy")
        node = doc["nodes"][index]
        matrix = parent @ transform(node)
        yield index, node, matrix
        for child in node.get("children", []):
            yield from visit(child, matrix, (*ancestors, index))

    for root in doc["scenes"][doc.get("scene", 0)]["nodes"]:
        yield from visit(root, np.eye(4), ())


def sampler(asset, info):
    index = asset.doc["textures"][info["index"]].get("sampler")
    desc = asset.doc["samplers"][index] if index is not None else {}
    minimum = desc.get("minFilter", 9987)
    magnify = "nearest" if desc.get("magFilter") == 9728 else "linear"
    minify = "nearest" if minimum in (9728, 9984, 9986) else "linear"
    mip = "nearest" if minimum in (9728, 9729, 9984, 9985) else "linear"
    return minify, magnify, mip, WRAP[desc.get("wrapS", 10497)], WRAP[desc.get("wrapT", 10497)], "repeat", "1"


def texture_coordinates(info):
    extension = info.get("extensions", {}).get("KHR_texture_transform", {})
    return (extension.get("texCoord", info.get("texCoord", 0)),
            tuple(extension.get("offset", (0, 0))),
            tuple(extension.get("scale", (1, 1))), extension.get("rotation", 0))


def stage_material(fixture, asset, index, mat, losses):
    name = "default" if index is None else f"mat{index}"
    pbr = mat.get("pbrMetallicRoughness", {})
    base, mr = pbr.get("baseColorTexture"), pbr.get("metallicRoughnessTexture")
    normal, ao, emission = (mat.get(key) for key in ("normalTexture", "occlusionTexture", "emissiveTexture"))
    for key in mat.get("extensions", {}):
        if key != "KHR_materials_emissive_strength":
            losses.add(f"{name}: unsupported {key}, opaque base material diagnostic")
    alpha = mat.get("alphaMode", "OPAQUE")
    if alpha != "OPAQUE":
        losses.add(f"{name}: {alpha} coverage unsupported by this fixture adapter, opaque base material diagnostic")
    infos = [x for x in (base, mr, normal, ao, emission) if x is not None]
    coordinates = texture_coordinates(infos[0]) if infos else texture_coordinates({})
    if any(texture_coordinates(info) != coordinates for info in infos):
        losses.add(f"{name}: material needs per-texture UV selection or transforms")
    for info in infos:
        for key in info.get("extensions", {}):
            if key != "KHR_texture_transform":
                losses.add(f"{name}: unsupported texture binding extension {key}")
    if normal and coordinates[1:] != ((0, 0), (1, 1), 0):
        losses.add(f"{name}: authored normal basis for transformed UVs needs a dedicated check")
    samplers = {sampler(asset, info) for info in infos}
    if len(samplers) > 1:
        losses.add(f"{name}: textures use different samplers")
    def image(info):
        return asset.image(info["index"])
    def texture(role, info, space):
        return fixture.texture(f"{name}_{role}", image(info), space) if info else "white"

    orm = "white"
    if mr or ao:
        packed = image(mr) if mr else Image.new("RGBA", image(ao).size, (255, 255, 255, 255))
        if ao:
            red_source = image(ao).getchannel("R")
            if red_source.size != packed.size:
                losses.add(f"{name}: occlusion resampled to packed ORM dimensions")
                red_source = red_source.resize(packed.size, Image.Resampling.BILINEAR)
            strength = ao.get("strength", 1)
            _, green, blue, _ = packed.split()
            packed = Image.merge("RGB", (red_source.point(lambda n: round(255 + strength*(n-255))), green, blue))
        else:
            _, green, blue, _ = packed.split()
            packed = Image.merge("RGB", (Image.new("L", packed.size, 255), green, blue))
        orm = fixture.texture(f"{name}_orm", packed)
    color = (*pbr.get("baseColorFactor", [1, 1, 1, 1])[:3], 1)
    emissive_color = mat.get("emissiveFactor", [0, 0, 0])
    emissive_strength = mat.get("extensions", {}).get("KHR_materials_emissive_strength", {}).get("emissiveStrength", 1)
    fixture.material(name, color, pbr.get("roughnessFactor", 1), pbr.get("metallicFactor", 1),
                     diffuse=texture("base", base, "srgb"),
                     normal=texture("normal", normal, "linear"), orm=orm,
                     normal_scale=normal.get("scale", 1) if normal else 0,
                     emission=emissive_strength)
    shader = fixture.assets / "materials" / f"{name}.vmat"
    lines = shader.read_text().splitlines()
    emissive_texture = texture("emissive", emission, "srgb")
    for i, line in enumerate(lines):
        if line.startswith("emissive_color "):
            lines[i] = f"emissive_color {values(emissive_color)}"
        elif line.startswith("emissive_texture "):
            lines[i] = f'emissive_texture {uid("tex/" + emissive_texture)}'
        elif line.startswith("sampler ") and samplers:
            lines[i] = "sampler " + " ".join(sampler(asset, infos[0]))
    shader.write_text("\n".join(lines) + "\n")
    return name, coordinates, bool(normal)


def stage(path, output, name, camera=None, allow_lossy=False, pose=None, unit_scale=1.0, geometry_mode="dense"):
    if not np.isfinite(unit_scale) or unit_scale <= 0:
        raise ValueError("Unit scale must be finite and positive")
    asset = Asset(path)
    doc = asset.doc
    losses = {f"unsupported required extension {extension}" for extension in doc.get("extensionsRequired", [])
              if extension not in {"KHR_materials_emissive_strength", "KHR_texture_transform"}}
    if doc.get("animations") or doc.get("skins"):
        raise ValueError("Use VICE's separate animated asset pipeline for skins or animation")
    if doc.get("extensions", {}).get("KHR_lights_punctual"):
        losses.add("Authored lights replaced by shared test illumination")
    fixture = Fixture(output, name, (0,0,0), 0, "studio", fov=39, far=400, geometry=geometry_mode)
    materials = {}
    bounds = []
    geometry = []
    mesh_resources = {}
    for node_index, node, model in walk(doc):
        if "mesh" not in node:
            continue
        if "EXT_mesh_gpu_instancing" in node.get("extensions", {}):
            raise ValueError("Instanced glTF accessors require a dedicated intake path")
        linear = model[:3, :3]
        translation = model[:3, 3] * unit_scale
        if not np.isfinite(model).all() or not np.isfinite(translation).all():
            raise ValueError("Non-finite glTF node transform")
        normal_matrix = np.linalg.inv(linear)
        reverse = np.linalg.det(linear) < 0
        for primitive_index, primitive in enumerate(doc["meshes"][node["mesh"]]["primitives"]):
            if primitive.get("mode", 4) != 4 or primitive.get("targets") or primitive.get("extensions"):
                raise ValueError("Expected uncompressed static triangles")
            key = primitive.get("material")
            if key not in materials:
                mat = doc["materials"][key] if key is not None else {}
                materials[key] = stage_material(fixture, asset, key, mat, losses)
            material, coordinates, mapped = materials[key]
            uv_set, uv_offset, uv_scale, uv_angle = coordinates
            mesh = f"node{node_index}_prim{primitive_index}"
            # Share a resource when only placement changes. Keep the linear
            # transform baked so mirrored winding, inverse-transpose normals,
            # and hierarchy shear retain the existing exact behavior.
            resource_key = (node["mesh"], primitive_index, tuple(linear.flat))
            if resource_key in mesh_resources:
                source, chunks, local_low, local_high = mesh_resources[resource_key]
                for start, resource in chunks:
                    fixture.instance(f"{mesh}_{start}", resource, material, translation)
                geometry.append({**source, "name": mesh})
                bounds.extend((local_low + translation, local_high + translation))
                continue
            attributes = primitive["attributes"]
            position = (asset.accessor(attributes["POSITION"]) @ linear.T) * unit_scale
            indices = asset.accessor(primitive["indices"]) if "indices" in primitive else np.arange(len(position))
            faces = indices.reshape(-1, 3)
            if faces.size == 0 or faces.max() >= len(position) or faces.min() < 0:
                raise ValueError("Invalid triangle indices")
            if reverse:
                faces = faces[:, [0, 2, 1]]
            if "NORMAL" in attributes:
                normal = asset.accessor(attributes["NORMAL"]) @ normal_matrix
            else:
                # glTF calls for flat normals when the accessor is absent.
                position = position[faces.ravel()]
                normal = np.repeat(np.cross(position[1::3]-position[0::3],
                                            position[2::3]-position[0::3]), 3, axis=0)
            uv_name = f"TEXCOORD_{uv_set}"
            if mapped and uv_name not in attributes:
                raise ValueError(f"{mesh}: mapped normal lacks UVs")
            source_count = doc["accessors"][attributes["POSITION"]]["count"]
            uv = asset.accessor(attributes[uv_name]) if uv_name in attributes else np.zeros((source_count, 2))
            if coordinates[1:] != ((0, 0), (1, 1), 0):
                cosine, sine = cos(uv_angle), sin(uv_angle)
                uv = (uv * uv_scale) @ ((cosine, sine), (-sine, cosine)) + uv_offset
            color = asset.accessor(attributes["COLOR_0"]) if "COLOR_0" in attributes else np.ones((source_count, 3))
            if "NORMAL" not in attributes:
                uv, color = uv[faces.ravel()], color[faces.ravel()]
                faces = np.arange(len(position)).reshape(-1, 3)
            if not all(np.isfinite(data).all() for data in (position, uv, color, normal)):
                raise ValueError(f"{mesh}: non-finite vertex stream")
            normal /= np.linalg.norm(normal, axis=1, keepdims=True).clip(1e-12)
            tangent = None
            if "TANGENT" in attributes and "NORMAL" in attributes and uv_set == 0:
                tangent = asset.accessor(attributes["TANGENT"]).copy()
                tangent[:, :3] = tangent[:, :3] @ linear.T
                if reverse:
                    tangent[:, 3] *= -1
            inspection = primitive_integrity(position, normal, uv, faces, tangent, mapped)
            source = {"name": mesh, "resource": mesh, "material": material, "vertices": len(position),
                      "triangles": len(faces), **inspection}
            geometry.append(source)
            chunks = []
            for start in range(0, len(faces), 500_000):
                chunk = faces[start:start + 500_000]
                used, compact = np.unique(chunk, return_inverse=True)
                resource = f"{mesh}_{start}"
                fixture.mesh(resource, material,
                             np.column_stack((position[used], color[used, :3], normal[used], uv[used])),
                             compact.reshape(-1, 3), position=translation)
                chunks.append((start, resource))
            local_low, local_high = position.min(0), position.max(0)
            mesh_resources[resource_key] = (source, chunks, local_low, local_high)
            bounds.extend((local_low + translation, local_high + translation))
    if not geometry:
        raise ValueError("No renderable glTF geometry")
    low, high = np.min(bounds, axis=0), np.max(bounds, axis=0)
    center = (low + high) / 2
    width = (high[0] - low[0]) / (16/9)
    height = high[1] - low[1]
    distance = .59 * max(width, height) / tan(radians(fixture.fov / 2))
    fixture.camera = tuple(camera) if camera else (float(center[0]), float(center[1]), float(high[2]+distance))
    report = {"source": str(asset.path), "source_sha256": asset.hashes, "material_losses": sorted(losses),
              "geometry_mode": geometry_mode, "geometry": geometry,
              "mesh_resources": sum(len(chunks) for _, chunks, _, _ in mesh_resources.values()),
              "placed_triangles": sum(item["triangles"] for item in geometry),
              "unique_triangles": sum(source["triangles"] for source, _, _, _ in mesh_resources.values()),
              "bounds": [low.tolist(), high.tolist()]}
    (output / "admission.json").write_text(json.dumps(report, indent=2) + "\n")
    if losses and not allow_lossy:
        raise ValueError("Asset has unsupported features. See admission.json")
    if not (pose or camera):
        fixture.near = min(.04, max(1e-5, distance * .2))
        fixture.far = max(fixture.near * 100, distance + float(high[2] - low[2]) * 4)
    if pose:
        fixture.camera = tuple(pose["position"])
        fixture.fov = pose["fov"]
    fixture.finish()
    if pose:
        world = fixture.assets / "worlds/scene.vworld"
        line = f'entity {uid("camera")} spatial {values(fixture.camera)} 1 transform '
        replaced = line + values((*pose["rotation"], 1, 1, 1))
        replaced += f" camera perspective {fixture.fov} {fixture.near} {fixture.far} primary"
        world.write_text("\n".join(replaced if row.startswith(line) else row
                                   for row in world.read_text().splitlines()) + "\n")
    scene = output / "scene.json"
    record = json.loads(scene.read_text())
    record["unit_scale"] = unit_scale
    if pose:
        record["quaternion"] = pose["rotation"]
    scene.write_text(json.dumps(record, indent=2) + "\n")
    if pose:
        game = output / "game"
        game.mkdir(exist_ok=True)
        shutil.copyfile(Path(__file__).with_name("external_walk.cpp"), game / "game.cpp")
    return fixture


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("asset", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("name")
    parser.add_argument("--allow-lossy", action="store_true", help="Permit explicitly recorded diagnostic fallbacks")
    parser.add_argument("--geometry", choices=("dense", "streamed"), default="dense")
    parser.add_argument("--unit-scale", type=float, default=1)
    parser.add_argument("--pose", type=Path)
    parser.add_argument("--camera", type=float, nargs=3)
    args = parser.parse_args()
    stage(args.asset, args.output, args.name, args.camera, args.allow_lossy,
          json.loads(args.pose.read_text()) if args.pose else None, args.unit_scale, args.geometry)


if __name__ == "__main__":
    main()
