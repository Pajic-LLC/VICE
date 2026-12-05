"""Export a Blender 4.5 LTS scene and its VICE production material contract."""

import argparse
from collections import Counter
from functools import lru_cache
import hashlib
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bake import bake_requests
from materials import Sources, properties


def matrix(rows):
    return [list(row) for row in rows]


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def inventory(scene, sources):
    depsgraph = bpy.context.evaluated_depsgraph_get()
    objects = {}
    mesh_materials = set()
    for obj in sorted(scene.objects, key=lambda item: item.name):
        if obj.hide_render:
            continue
        evaluated = obj.evaluated_get(depsgraph)
        record = {"type": obj.type, "parent": obj.parent.name if obj.parent else None,
                  "parent_bone": obj.parent_bone or None, "world_matrix": matrix(evaluated.matrix_world),
                  "collections": sorted(item.name for item in obj.users_collection),
                  "modifiers": [modifier.type for modifier in obj.modifiers if modifier.show_render],
                  "vice": properties(obj)}
        if obj.type == "CAMERA":
            camera = evaluated.data
            record["camera"] = {"type": camera.type, "lens_mm": camera.lens, "sensor_fit": camera.sensor_fit,
                                "sensor_width_mm": camera.sensor_width, "sensor_height_mm": camera.sensor_height,
                                "shift": [camera.shift_x, camera.shift_y],
                                "clip_m": [camera.clip_start, camera.clip_end],
                                "ortho_scale": camera.ortho_scale,
                                "frame": [list(corner) for corner in camera.view_frame(scene=scene)]}
            if camera.type == "PANO" or camera.shift_x or camera.shift_y:
                sources.warn(obj.name, "Nonstandard camera projection",
                             "Use the VICE camera metadata to reconstruct the authored frustum.")
        if obj.type == "LIGHT":
            light = evaluated.data
            parameters = ("angle", "shape", "size", "size_y", "spot_size", "spot_blend", "shadow_soft_size")
            record["light"] = {"type": light.type, "energy": light.energy, "color": list(light.color),
                               **{key: getattr(light, key) for key in parameters if hasattr(light, key)}}
            if light.type == "AREA":
                sources.warn(obj.name, "Area light", "Use its recorded shape, size and energy in the render setup.")
        if obj.type == "MESH":
            if any(modifier.show_render != modifier.show_viewport for modifier in obj.modifiers):
                sources.warn(obj.name, "Modifier viewport and render settings differ",
                             "Match modifier visibility and subdivision levels before export.")
            if any(modifier.type == "SUBSURF" and modifier.levels != modifier.render_levels
                   for modifier in obj.modifiers):
                sources.warn(obj.name, "Subdivision viewport and render levels differ",
                             "Set the viewport level to the production render level before export.")
            if obj.data.shape_keys and any(modifier.type != "ARMATURE" and modifier.show_viewport
                                           for modifier in obj.modifiers):
                sources.warn(obj.name, "Shape keys with applied modifiers",
                             "Apply topology edits in the source or export the morph asset separately.")
        if obj.animation_data:
            animation = obj.animation_data
            record["animation"] = {"action": animation.action.name if animation.action else None,
                                   "nla_tracks": [track.name for track in animation.nla_tracks]}
        objects[obj.name] = record

    @lru_cache(maxsize=None)
    def mesh_record(mesh):
        mesh.calc_loop_triangles()
        return {"name": mesh.name, "triangles": len(mesh.loop_triangles), "vertices": len(mesh.vertices),
                "uv_layers": list(mesh.uv_layers.keys()), "custom_normals": mesh.has_custom_normals,
                "primitives_by_slot": dict(Counter(str(triangle.material_index) for triangle in mesh.loop_triangles))}

    instances = []
    meshes = []
    keys = {}
    for instance in depsgraph.object_instances:
        obj = instance.object
        parent = instance.parent.original if instance.parent else None
        if (obj.type != "MESH" or not instance.show_self or obj.original.hide_render
                or (parent and parent.hide_render)):
            continue
        mesh = obj.data
        if not mesh or not mesh.polygons:
            continue
        slots = tuple(slot.material for slot in obj.material_slots)
        mesh_materials.update(mat for mat in slots if mat)
        key = (mesh, slots)
        if key not in keys:
            keys[key] = len(meshes)
            meshes.append({**mesh_record(mesh), "materials": [mat.name if mat else None for mat in slots]})
        instances.append({"object": obj.original.name, "mesh": keys[key],
                          "instancer": parent.name if instance.is_instance and parent else None,
                          "persistent_id": list(instance.persistent_id) if instance.is_instance else [],
                          "world_matrix": matrix(instance.matrix_world)})
    meshes_order = sorted(range(len(meshes)), key=lambda index: (
        meshes[index]["name"], tuple(slot or "" for slot in meshes[index]["materials"]),
        meshes[index]["triangles"], meshes[index]["vertices"],
    ))
    remap = {index: order for order, index in enumerate(meshes_order)}
    for instance in instances:
        instance["mesh"] = remap[instance["mesh"]]
    instances.sort(key=lambda item: (item["object"], item["instancer"] or "", item["persistent_id"],
                                     item["world_matrix"], item["mesh"]))
    return objects, [meshes[index] for index in meshes_order], instances, sorted(mesh_materials, key=lambda mat: mat.name)


def export_glb(path):
    result = bpy.ops.export_scene.gltf(
        filepath=str(path), export_format="GLB", use_active_scene=True, use_renderable=True,
        export_apply=True, export_gn_mesh=True, export_normals=True, export_tangents=True,
        export_texcoords=True, export_all_vertex_colors=True, export_attributes=True,
        export_cameras=True, export_lights=True, export_animations=True, export_skins=True,
        export_all_influences=True, export_extras=True, export_shared_accessors=True,
    )
    if result != {"FINISHED"} or not path.is_file():
        raise RuntimeError("Blender's glTF writer did not produce scene.glb")


def export_scene(output, requests=(), *, interchange=True, fail_on_warning=False):
    if output.exists():
        raise ValueError(f"Destination {output} already exists. Export to a new directory.")
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix=".vice-blender-", dir=output.parent) as folder:
        root = Path(folder) / output.name
        root.mkdir()
        sources = Sources(root)
        scene = bpy.context.scene
        objects, meshes, instances, materials = inventory(scene, sources)
        baked = bake_requests(root, requests)
        material_records = {material.name: sources.material(material, baked.get(material.name, {}))
                            for material in materials}
        unused = sorted(set(baked) - material_records.keys())
        if unused:
            raise ValueError(f"Bakes target materials outside exported geometry: {', '.join(unused)}")
        world = None
        if scene.world:
            world = {"name": scene.world.name, "color": list(scene.world.color),
                     "vice": properties(scene.world),
                     "shader": sources.shader(scene.world.node_tree, scene.world.name)}
            if world["shader"]:
                sources.warn(scene.world.name, "World shader",
                             "Set up equivalent VICE environment lighting and atmospheric effects from the sidecar.")
        if interchange:
            export_glb(root / "scene.glb")
        if fail_on_warning and sources.warnings:
            raise ValueError(f"Export has {len(sources.warnings)} actionable warning(s).")
        sidecar = {
            "schema": "vice.blender.scene", "version": 1, "blender": bpy.app.version_string,
            "source": {"name": Path(bpy.data.filepath).name,
                       "sha256": digest(Path(bpy.data.filepath)) if bpy.data.filepath else None,
                       "coordinate_system": "Blender Z-up, right-handed",
                       "meters_per_unit": scene.unit_settings.scale_length},
            "glb": {"path": "scene.glb", "sha256": digest(root / "scene.glb")} if interchange else None,
            "scene": {"name": scene.name, "camera": scene.camera.name if scene.camera else None,
                      "resolution": [scene.render.resolution_x, scene.render.resolution_y],
                      "resolution_percentage": scene.render.resolution_percentage,
                      "pixel_aspect": [scene.render.pixel_aspect_x, scene.render.pixel_aspect_y],
                      "frame": scene.frame_current, "frame_range": [scene.frame_start, scene.frame_end],
                      "fps": scene.render.fps / scene.render.fps_base,
                      "display_device": scene.display_settings.display_device,
                      "view_transform": scene.view_settings.view_transform,
                      "look": scene.view_settings.look, "exposure": scene.view_settings.exposure,
                      "gamma": scene.view_settings.gamma, "world": world, "vice": properties(scene)},
            "objects": objects, "meshes": meshes, "instances": instances, "materials": material_records,
            "images": sources.images, "warnings": sorted(sources.warnings, key=lambda row: tuple(row.values())),
        }
        (root / "scene.vice.json").write_text(json.dumps(sidecar, indent=2, sort_keys=True, allow_nan=False) + "\n",
                                             encoding="utf-8")
        root.rename(output)
    return sidecar


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--bakes", type=Path, help="JSON array specifying explicit Cycles bake jobs")
    parser.add_argument("--metadata-only", action="store_true", help="Skip the separate glTF interchange asset")
    parser.add_argument("--fail-on-warning", action="store_true")
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    if bpy.app.version[:2] != (4, 5):
        raise SystemExit("The VICE Blender exporter requires Blender 4.5 LTS.")
    requests = json.loads(args.bakes.read_text(encoding="utf-8")) if args.bakes else []
    sidecar = export_scene(args.output.resolve(), requests, interchange=not args.metadata_only,
                           fail_on_warning=args.fail_on_warning)
    triangles = sum(sidecar["meshes"][instance["mesh"]]["triangles"] for instance in sidecar["instances"])
    print(f"VICE export | {triangles:,} placed triangles | {len(sidecar['warnings'])} warning(s)", flush=True)


if __name__ == "__main__":
    main()
