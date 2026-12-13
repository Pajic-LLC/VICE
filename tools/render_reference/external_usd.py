"""Convert a resolved static USD Preview Surface stage into the glTF benchmark subset."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import sys

import bpy
from pxr import Usd, UsdGeom, UsdSkel, UsdUtils


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    source, output = args.source.resolve(), args.output.resolve()
    stage = Usd.Stage.Open(str(source))
    if not stage:
        raise ValueError(f"Could not open {source}")
    layers, textures, unresolved = UsdUtils.ComputeAllDependencies(str(source))
    if unresolved:
        raise ValueError(f"USD stage has unresolved dependencies: {unresolved}")
    meshes = [UsdGeom.Mesh(prim) for prim in stage.Traverse() if prim.IsA(UsdGeom.Mesh)]
    if not meshes:
        raise ValueError("USD stage has no composed meshes")
    for prim in stage.Traverse():
        if prim.IsA(UsdSkel.Root) or prim.IsA(UsdGeom.PointInstancer):
            raise ValueError("This static bridge requires resolved, non-skinned mesh geometry")
    inputs = {Path(layer.realPath) for layer in layers} | {Path(path) for path in textures}
    if not all(path.is_file() for path in inputs):
        raise ValueError("The bridge requires file-backed USD layers and textures")

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.wm.usd_import(filepath=str(source), import_materials=True, import_skeletons=False, import_blendshapes=False,
                          import_lights=False, import_cameras=False)
    output.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=str(output), export_format="GLB", export_tangents=True,
                              export_animations=False, export_skins=False)
    report = {
        "source": str(source),
        "meters_per_unit": UsdGeom.GetStageMetersPerUnit(stage),
        "up_axis": UsdGeom.GetStageUpAxis(stage),
        "face_count": sum(len(mesh.GetFaceVertexCountsAttr().Get()) for mesh in meshes),
        "source_sha256": {str(path.relative_to(source.parent)): sha256(path.read_bytes()).hexdigest()
                          for path in sorted(inputs)},
        "glb_sha256": sha256(output.read_bytes()).hexdigest(),
    }
    output.with_suffix(".usd-audit.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
