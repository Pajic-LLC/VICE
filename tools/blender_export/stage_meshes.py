"""Stage static glTF primitives with their explicit VICE material and UV bindings."""

import argparse
import json
from pathlib import Path
import struct
from uuid import UUID, uuid5

import numpy as np

from package_audit import read_glb_json, verify_file


DTYPES = {5120: "i1", 5121: "u1", 5122: "<i2", 5123: "<u2", 5125: "<u4", 5126: "<f4"}
WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def accessor(path, doc, index, binary_offset, binary_size):
    item = doc["accessors"][index]
    if "sparse" in item:
        raise ValueError("Static VICE staging requires dense glTF accessors")
    view = doc["bufferViews"][item["bufferView"]]
    if view["buffer"] != 0 or "extensions" in view:
        raise ValueError("Static staging requires an uncompressed GLB buffer")
    dtype = np.dtype(DTYPES[item["componentType"]])
    width = WIDTHS[item["type"]]
    pitch = dtype.itemsize * width
    stride = view.get("byteStride", pitch)
    start = item.get("byteOffset", 0)
    length = stride * (item["count"] - 1) + pitch
    offset = view.get("byteOffset", 0)
    if (start < 0 or item["count"] <= 0 or offset < 0 or stride < pitch
            or start + length > view["byteLength"] or offset + start + length > binary_size):
        raise ValueError("glTF accessor is outside its binary buffer view")
    data = np.memmap(path, mode="r", dtype="u1", offset=binary_offset + offset + start, shape=length)
    array = np.ndarray((item["count"], width), dtype=dtype, buffer=data, strides=(stride, dtype.itemsize))
    if item.get("normalized"):
        return np.maximum(-1, array.astype("f") / np.iinfo(array.dtype).max)
    return array


def write_parts(folder, identifier, vertices, triangles, geometry):
    parts = []
    for chunk, start in enumerate(range(0, len(triangles), 500_000)):
        faces = triangles[start:start + 500_000]
        used, compact = np.unique(faces, return_inverse=True)
        mesh_id = uuid5(identifier, str(chunk))
        path = folder / f"{mesh_id}.vmesh"
        with path.open("w", encoding="utf-8") as stream:
            stream.write(f"vice-mesh-source 2\nname {mesh_id}\nid {mesh_id}\nvirtual_geometry {geometry}\n")
            np.savetxt(stream, vertices[used], fmt="vertex " + " ".join(["%.9g"] * 11))
            np.savetxt(stream, compact.reshape(-1, 3), fmt="triangle %d %d %d")
        parts.append({"id": str(mesh_id), "triangles": len(faces)})
    return parts


def stage(bundle, assets, materials, namespace, geometry):
    sidecar = json.loads((bundle / "scene.vice.json").read_text(encoding="utf-8"))
    if (sidecar["schema"], sidecar["version"]) != ("vice.blender.scene", 1) or not sidecar["glb"]:
        raise ValueError("Static staging requires a VICE Blender scene v1 package with GLB interchange")
    path = verify_file(bundle, sidecar["glb"])
    doc = read_glb_json(path)
    with path.open("rb") as stream:
        stream.seek(12)
        json_size, = struct.unpack("<I", stream.read(4))
        stream.seek(20 + json_size)
        size, kind = struct.unpack("<I4s", stream.read(8))
        offset = stream.tell()
    if kind != b"BIN\0" or offset + size != path.stat().st_size:
        raise ValueError("Expected a single embedded glTF binary chunk")
    if doc.get("skins") or doc.get("animations"):
        raise ValueError("Use vice project import-rig for supported animated assets. Static staging would drop motion.")
    folder = assets / "meshes"
    folder.mkdir(parents=True, exist_ok=True)
    nodes = doc.get("nodes", [])
    meshes = []
    for mesh_index, mesh in enumerate(doc.get("meshes", [])):
        primitives = []
        for part_index, part in enumerate(mesh["primitives"]):
            subject = f"{mesh.get('name', mesh_index)}/{part_index}"
            if part.get("mode", 4) != 4 or part.get("targets") or "extensions" in part:
                raise ValueError(f"{subject}: expected uncompressed, non-morphing triangle lists")
            channels = part["attributes"]
            if "NORMAL" not in channels:
                raise ValueError(f"{subject}: export evaluated split normals")
            binding = None
            if "material" in part:
                name = doc["materials"][part["material"]]["name"]
                if name not in materials:
                    raise ValueError(f"{subject}: create an explicit VICE mapping for {name}")
                binding = materials[name]
            def read(index):
                return accessor(path, doc, index, offset, size)
            position = read(channels["POSITION"])
            normal = read(channels["NORMAL"])
            uv_channel = f"TEXCOORD_{binding.get('texcoord', 0) if binding else 0}"
            if uv_channel not in channels and binding and binding["channels"]:
                raise ValueError(f"{subject}: mapped textures require {uv_channel}")
            uv = read(channels[uv_channel]) if uv_channel in channels else np.zeros((len(position), 2), dtype="f")
            rgb = np.ones_like(position)
            if "COLOR_0" in channels:
                source_color = read(channels["COLOR_0"])
                rgb = source_color[:, :3]
                if source_color.shape[1] == 4 and np.any(source_color[:, 3] != 1):
                    print(f"VICE mesh warning | {subject} | Vertex alpha | Bake vertex alpha into the mapped mask.")
            if "TANGENT" in channels or len([key for key in channels if key.startswith("TEXCOORD_")]) > 1:
                print(f"VICE mesh warning | {subject} | Tangents or extra UVs | "
                      f"VICE derives tangents from {uv_channel}. The original streams remain in GLB.")
            data = np.column_stack((position, rgb, normal, uv)).astype("f")
            indices = read(part["indices"]).ravel() if "indices" in part else np.arange(len(position))
            if not np.isfinite(data).all() or indices.dtype.kind not in "ui" or indices.size % 3:
                raise ValueError(f"{subject}: invalid vertex or index data")
            if np.any(indices < 0) or np.any(indices >= len(data)):
                raise ValueError(f"{subject}: index outside the vertex stream")
            identifier = uuid5(namespace, f"mesh/{mesh_index}/{part_index}")
            primitives.append({
                "material": str(UUID(binding["id"])) if binding else None,
                "texcoord": uv_channel if uv_channel in channels else None,
                "chunks": write_parts(folder, identifier, data, indices.reshape(-1, 3), geometry),
            })
        meshes.append({"name": mesh.get("name"), "primitives": primitives})
    return {"schema": "vice.blender.static-bindings", "version": 1, "meshes": meshes, "nodes": nodes,
            "scenes": doc["scenes"], "active_scene": doc.get("scene", 0)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path)
    parser.add_argument("assets", type=Path)
    parser.add_argument("mapping", type=Path)
    parser.add_argument("--namespace", type=UUID, required=True)
    parser.add_argument("--geometry", choices=["dense", "streamed"], default="dense")
    parser.add_argument("--bindings", type=Path, required=True)
    args = parser.parse_args()
    mapping = json.loads(args.mapping.read_text(encoding="utf-8"))
    output = stage(args.bundle, args.assets, mapping, args.namespace, args.geometry)
    args.bindings.write_text(json.dumps(output, indent=2, sort_keys=True) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
