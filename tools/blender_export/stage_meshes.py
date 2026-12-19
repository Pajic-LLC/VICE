"""Stage static glTF primitives with their explicit VICE material and UV bindings."""

import argparse
import json
from pathlib import Path
import shutil
import struct
from tempfile import TemporaryDirectory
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


def normal_map_integrity(position, normal, uv, triangles, tangent, *, uv_only=False):
    """Check the rendered derivative frame against the authored glTF frame."""
    position = position.astype(np.float64)[triangles]
    chart = uv.astype(np.float64)[triangles]
    n = normal.astype(np.float64)[triangles]
    n /= np.linalg.norm(n, axis=-1, keepdims=True).clip(1e-12)
    edge_1, edge_2 = position[:, 1] - position[:, 0], position[:, 2] - position[:, 0]
    uv_1, uv_2 = chart[:, 1] - chart[:, 0], chart[:, 2] - chart[:, 0]
    determinant = uv_1[:, 0] * uv_2[:, 1] - uv_1[:, 1] * uv_2[:, 0]
    valid = (np.abs(determinant) > 1e-6 * np.linalg.norm(uv_1, axis=1)
             * np.linalg.norm(uv_2, axis=1))
    result = {"degenerate_uv_triangles": int((~valid).sum())}
    if uv_only:
        return result
    if tangent is None:
        result["unverified_tangent_triangles"] = int(valid.sum())
        return result
    if not valid.any():
        return result

    edge_1, edge_2, uv_1, uv_2, n = (a[valid] for a in (edge_1, edge_2, uv_1, uv_2, n))
    sign = np.sign(determinant[valid])[:, None]
    face_t = sign * (edge_1 * uv_2[:, 1, None] - edge_2 * uv_1[:, 1, None])
    face_b = sign * (edge_2 * uv_1[:, 0, None] - edge_1 * uv_2[:, 0, None])
    rendered = face_t[:, None] - n * (face_t[:, None] * n).sum(axis=-1, keepdims=True)
    rendered /= np.linalg.norm(rendered, axis=-1, keepdims=True).clip(1e-12)
    authored = tangent[triangles[valid]]
    handedness = np.sign((np.cross(n, rendered) * face_b[:, None]).sum(axis=-1))
    alignment = np.clip((authored[:, :, :3] * rendered).sum(axis=-1), -1, 1)
    result["tangent_corners_over_15_degrees"] = int((alignment < np.cos(np.pi / 12)).sum())
    result["tangent_handedness_mismatches"] = int((handedness != authored[:, :, 3]).sum())
    return result


def primitive_integrity(position, normal, uv, triangles, tangent, uses_normal_map):
    points = position.astype(np.float64)[triangles]
    e1, e2 = points[:, 1] - points[:, 0], points[:, 2] - points[:, 0]
    area = np.linalg.norm(np.cross(e1, e2), axis=1)
    scale = np.linalg.norm(e1, axis=1) * np.linalg.norm(e2, axis=1)
    result = {
        "degenerate_triangles": int((area <= 1e-8 * scale).sum()),
        "zero_normals": int((np.linalg.norm(normal, axis=1) <= 1e-8).sum()),
    }
    if uses_normal_map:
        result.update(normal_map_integrity(position, normal, uv, triangles, tangent))
    return result


def stage(bundle, assets, materials, namespace, geometry, *, strict_geometry=False, _vehicle_scratch=False):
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
    scene=sidecar.get("scene",{})
    vice=scene.get("vice",{}) if isinstance(scene,dict) else {}
    vehicle=None
    if isinstance(vice,dict) and "vehicle" in vice:
        from vehicle_stage_bridge import admit_vehicle_files, vehicle_plan
        if not _vehicle_scratch:
            with TemporaryDirectory(prefix="vice-vehicle-admission-") as temp_name:
                temp=Path(temp_name)
                report=stage(bundle,temp,materials,namespace,geometry,
                             strict_geometry=strict_geometry,_vehicle_scratch=True)
                admit_vehicle_files(temp,assets,report["vehicle"])
                shutil.copytree(temp/"meshes",assets/"meshes",dirs_exist_ok=True)
                return report
        vehicle=vehicle_plan(vice["vehicle"],doc,sidecar["glb"]["sha256"],namespace)
        from vehicle_stage_bridge import BUDGET, stage_vehicle
        captured={}
        capture_bytes=0
    folder = assets / "meshes"
    folder.mkdir(parents=True, exist_ok=True)
    nodes = doc.get("nodes", [])
    meshes = []
    integrity_failures = []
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
            hair = binding is not None and binding.get("surface") == "masked_hair_cards"
            if uv_channel not in channels and (hair or (binding and binding["channels"])):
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
            triangles = indices.reshape(-1, 3)
            tangent = read(channels["TANGENT"]) if "TANGENT" in channels else None
            if tangent is not None and (tangent.shape != (len(position), 4) or not np.isfinite(tangent).all()):
                raise ValueError(f"{subject}: invalid glTF tangent stream")
            if tangent is not None:
                # Blender 4.5 exports V as 1-V but retains the source loop
                # bitangent sign. Compare both bases in the exported UV frame.
                tangent = tangent.copy()
                tangent[:, 3] *= -1
            integrity = primitive_integrity(position, normal, uv, triangles, tangent,
                                            binding is not None and "normal" in binding["channels"])
            if hair and normal_map_integrity(position, normal, uv, triangles, None,
                                                 uv_only=True)["degenerate_uv_triangles"]:
                raise ValueError(f"{subject}: masked hair requires a nondegenerate +U strand chart")
            if any(integrity.values()):
                issues = ", ".join(f"{name}={count}" for name, count in integrity.items() if count)
                integrity_failures.append(f"{subject}: {issues}")
            identifier = uuid5(namespace, f"mesh/{mesh_index}/{part_index}")
            if vehicle is not None and mesh_index in vehicle[2]:
                capture_bytes+=data.nbytes+triangles.nbytes
                if capture_bytes>BUDGET:
                    raise ValueError("Vehicle visual staging exceeds its bounded geometry budget; stage smaller rigid parts.")
                material_id=str(UUID(binding["id"])) if binding else None
                captured.setdefault(mesh_index,[]).append((data,triangles.copy(),material_id))
            primitives.append({
                "material": str(UUID(binding["id"])) if binding else None,
                "texcoord": uv_channel if uv_channel in channels else None,
                "integrity": integrity,
                "chunks": write_parts(folder, identifier, data, triangles, geometry),
            })
        meshes.append({"name": mesh.get("name"), "primitives": primitives})
    if strict_geometry and integrity_failures:
        raise ValueError("Geometry admission failed:\n" + "\n".join(integrity_failures))
    report={"schema": "vice.blender.static-bindings", "version": 1, "meshes": meshes, "nodes": nodes,
            "scenes": doc["scenes"], "active_scene": doc.get("scene", 0)}
    if vehicle is not None:
        report["vehicle"]=stage_vehicle(vehicle[0],vehicle[1],captured,folder,write_parts)
        # A consumer placing ordinary nodes must not draw a second static
        # copy of an authored moving visual. Preserve its original hierarchy.
        report["nodes"]=[{k:v for k,v in node.items() if k!="mesh"} if i in
                         report["vehicle"]["claims_static_nodes"] else node for i,node in enumerate(nodes)]
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path)
    parser.add_argument("assets", type=Path)
    parser.add_argument("mapping", type=Path)
    parser.add_argument("--namespace", type=UUID, required=True)
    parser.add_argument("--geometry", choices=["dense", "streamed"], default="dense")
    parser.add_argument("--bindings", type=Path, required=True)
    parser.add_argument("--strict-geometry", action="store_true",
                        help="Reject degenerate geometry and materially different authored tangent frames")
    args = parser.parse_args()
    mapping = json.loads(args.mapping.read_text(encoding="utf-8"))
    scene=json.loads((args.bundle/"scene.vice.json").read_text(encoding="utf-8")).get("scene",{})
    tags=scene.get("vice",{}) if isinstance(scene,dict) else {}
    has_vehicle=isinstance(tags,dict) and "vehicle" in tags
    if has_vehicle:
        output=stage(args.bundle,args.assets,mapping,args.namespace,args.geometry,
                     strict_geometry=args.strict_geometry)
    elif args.strict_geometry:
        # Admission failures leave a previously staged asset tree untouched.
        with TemporaryDirectory(prefix="vice-static-admission-") as scratch:
            temporary = Path(scratch)
            output = stage(args.bundle, temporary, mapping, args.namespace, args.geometry,
                           strict_geometry=True)
            shutil.copytree(temporary / "meshes", args.assets / "meshes", dirs_exist_ok=True)
    else:
        output = stage(args.bundle, args.assets, mapping, args.namespace, args.geometry)
    args.bindings.write_text(json.dumps(output, indent=2, sort_keys=True) + "\n", encoding="utf-8")


if __name__ == "__main__":
    try:
        main()
    except ValueError as error:
        code=getattr(error,"code",None)
        if not code:
            raise
        raise SystemExit(f"VICE vehicle import [{code}]: {error}") from None
