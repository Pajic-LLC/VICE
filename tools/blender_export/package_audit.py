"""Verify VICE Blender package integrity and summarize glTF geometry."""

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import struct


def verify_file(root, entry):
    path = (root / entry["path"]).resolve(strict=True)
    if not path.is_relative_to(root.resolve()):
        raise ValueError(f"Package path escapes its root: {entry['path']}")
    with path.open("rb") as stream:
        actual = hashlib.file_digest(stream, "sha256").hexdigest()
    if actual != entry["sha256"] or ("bytes" in entry and path.stat().st_size != entry["bytes"]):
        raise ValueError(f"Package bytes changed: {entry['path']}")
    return path


def read_glb_json(path):
    with path.open("rb") as stream:
        magic, version, total_size = struct.unpack("<4sII", stream.read(12))
        chunk_size, chunk_type = struct.unpack("<I4s", stream.read(8))
        if (magic != b"glTF" or version != 2 or total_size != path.stat().st_size
                or chunk_type != b"JSON" or not 0 < chunk_size <= total_size - 20):
            raise ValueError(f"{path}: invalid glTF 2.0 container")
        return json.loads(stream.read(chunk_size))


def summarize_glb(doc):
    accessors = doc.get("accessors", [])
    node_count = Counter(node["mesh"] for node in doc.get("nodes", []) if "mesh" in node)
    triangles = 0
    unique_triangles = 0
    attributes = Counter()
    materials = Counter()
    for index, mesh in enumerate(doc.get("meshes", [])):
        for part in mesh["primitives"]:
            if part.get("mode", 4) != 4:
                raise ValueError("VICE production mesh interchange requires triangle lists")
            channels = part["attributes"]
            counts = accessors[part.get("indices", channels["POSITION"])]["count"]
            if counts % 3:
                raise ValueError("Triangle-list primitive has an incomplete triangle")
            if any(accessors[value]["count"] != accessors[channels["POSITION"]]["count"]
                   for value in channels.values()):
                raise ValueError("glTF primitive has inconsistent attribute counts")
            unique_triangles += counts // 3
            triangles += counts // 3 * node_count[index]
            attributes.update(channels.keys())
            if "material" in part:
                materials[doc["materials"][part["material"]]["name"]] += counts // 3 * node_count[index]
    return {"triangles": triangles, "unique_triangles": unique_triangles,
            "placements": sum(node_count.values()), "primitive_attributes": dict(attributes),
            "material_triangles": dict(materials), "animations": len(doc.get("animations", [])),
            "skins": len(doc.get("skins", [])), "cameras": len(doc.get("cameras", []))}


def audit(root):
    sidecar = json.loads((root / "scene.vice.json").read_text(encoding="utf-8"))
    if (sidecar["schema"], sidecar["version"]) != ("vice.blender.scene", 1):
        raise ValueError("Expected a VICE Blender scene version 1 package")
    assets = {entry["path"]: entry for image in sidecar["images"].values() for entry in image["files"]}
    for mat in sidecar["materials"].values():
        assets.update((entry["path"], entry) for entry in mat["baked"].values())
    for entry in assets.values():
        verify_file(root, entry)
    source_triangles = 0
    source_materials = Counter()
    for instance in sidecar["instances"]:
        mesh = sidecar["meshes"][instance["mesh"]]
        source_triangles += mesh["triangles"]
        for slot, count in mesh["primitives_by_slot"].items():
            index = int(slot)
            name = mesh["materials"][index] if index < len(mesh["materials"]) else None
            if name:
                source_materials[name] += count
    return {"originals_and_bakes": len(assets), "warnings": len(sidecar["warnings"]),
            "source_triangles": source_triangles, "source_placements": len(sidecar["instances"]),
            "source_material_triangles": dict(source_materials),
            "glb": summarize_glb(read_glb_json(verify_file(root, sidecar["glb"]))) if sidecar["glb"] else None}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path)
    parser.add_argument("--require-triangle-parity", action="store_true")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    report = audit(args.bundle)
    text = json.dumps(report, indent=2, sort_keys=True) + "\n"
    if args.report:
        args.report.write_text(text, encoding="utf-8")
    else:
        print(text, end="")
    if args.require_triangle_parity:
        if not report["glb"]:
            parser.error("A glTF payload is required for triangle parity")
        if (report["source_triangles"] != report["glb"]["triangles"]
                or report["source_material_triangles"] != report["glb"]["material_triangles"]):
            raise SystemExit("Evaluated source and glTF triangle or material assignments differ.")


if __name__ == "__main__":
    main()
