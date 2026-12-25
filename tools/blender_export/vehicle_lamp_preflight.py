#!/usr/bin/env python3
"""Read-only bridge from separately authored vehicle optics to VICE lamp v1.

No game IDs, name guessing, mesh splitting, texture synthesis, world writes or
light defaults. This is an explicit, source/destination-bound staging plan.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import sys
import uuid

import vehicle_import_preflight as authored
from vehicle_optics import Declaration, Lamp, PartKey, authored_optics, UnresolvedOpticalRole

FORMAT = "vice.vehicle-lamps-authoring.v1"
INVENTORY_FORMAT = "vice.vehicle-lamps-inventory.v1"
MOUNT = "ccf4f149-ba8b-4ea9-83fc-bd75fe219781"
STATE = "1db2ef12-eebf-42c9-b6b5-235e671b6cfb"
SCHEMAS = {
    MOUNT: {"name": "Vehicle lamp mount", "version": 1,
            "fields": ["carrier:id", "role:integer", "x:real", "y:real", "z:real",
                       "lit_material:id", "brake_material:id", "tail_fraction:real"]},
    STATE: {"name": "Vehicle lamp state", "version": 1,
            "fields": ["headlamps:bool", "reverse_gear:bool", "service_brake:bool"]},
}
ROLES = {"headlamp": 1, "tail_brake": 2, "reverse": 3}
EPS = authored.POSITION_EPS


def require(ok, detail):
    authored.require(ok, "lamp_authoring_unverified", detail)


def digest(value, label):
    require(type(value) is str and re.fullmatch(r"[0-9a-f]{64}", value) is not None,
            label + " must be an explicit SHA-256 digest.")
    return value


def identifier(value, label):
    result = str(authored.identity(value, label))
    require(result not in SCHEMAS, label + " collides with the lamp schema registry.")
    return result


def identifiers(values, label):
    require(type(values) is list, label + " must be an inventory array.")
    found = {identifier(value, label) for value in values}
    require(len(found) == len(values), label + " contains duplicate UUIDs.")
    return found


def exact_fields(row, allowed, label):
    require(isinstance(row, dict) and set(row) == set(allowed), label + " has missing or unknown fields.")


def fp32(value):
    # Runtime Light and RenderMaterialAsset use native binary32 values.
    try:
        packed = struct.unpack("<f", struct.pack("<f", value))[0]
    except (OverflowError, struct.error):
        require(False, "Native binary32 lamp value is out of range.")
    require(math.isfinite(packed), "Native binary32 lamp value is nonfinite.")
    return packed


def component(type_id, values):
    return {"type": type_id, "version": 1,
            "fields": [{"id": n + 1, "value": value} for n, value in enumerate(values)]}


def preflight(asset, profile, inventory, decode_rgba8):
    exact_fields(profile, {"format", "source_sha256", "destination_world_sha256", "asset_namespace",
                           "carrier_entity", "chassis_node", "scene", "body_mesh_nodes", "optics", "lamps"},
                 "lamp author profile")
    require(profile["format"] == FORMAT and asset.storage == "glb" and
            digest(profile["source_sha256"], "source") == asset.digest,
            "Use the exact sealed embedded GLB and reviewed explicit lamp map; old merged lamp atlases are not sufficient.")
    exact_fields(inventory, {"format", "world_sha256", "entity_ids", "resource_ids", "component_types",
                            "vehicle_carrier_ids", "configured_lamp_carrier_ids", "source_sha256", "isolated_emitter_materials"},
                 "destination metadata inventory")
    require(inventory["format"] == INVENTORY_FORMAT and
            digest(inventory["world_sha256"], "destination world") == digest(profile["destination_world_sha256"], "profile world") and
            digest(inventory["source_sha256"], "inventory source") == asset.digest,
            "Destination inventory and source revision do not match the reviewed author map.")
    namespace = uuid.UUID(identifier(profile["asset_namespace"], "asset namespace"))
    carrier = identifier(profile["carrier_entity"], "existing carrier")
    entities, resources = identifiers(inventory["entity_ids"], "entities"), identifiers(inventory["resource_ids"], "resources")
    cars = identifiers(inventory["vehicle_carrier_ids"], "typed vehicle carriers")
    configured = identifiers(inventory["configured_lamp_carrier_ids"], "existing configured lamp carriers")
    require(cars <= entities and configured <= cars and carrier in cars and carrier not in configured,
            "Choose an existing verified dynamic vehicle carrier not already configured for lamps.")
    registry = inventory["component_types"]
    require(isinstance(registry, dict) and all(registry.get(k, v) == v for k, v in SCHEMAS.items()),
            "Reserved lamp schema has a different type, name, version, or field layout.")
    material_map = inventory["isolated_emitter_materials"]
    require(isinstance(material_map, dict), "Supply exact ordinary-cooked source emitter material ID/digest bindings.")

    h = authored.Hierarchy(asset.document)
    chassis = authored.index(profile["chassis_node"], h.nodes, "chassis node")
    selected_scene = authored.index(profile["scene"], asset.document.get("scenes", []), "selected scene")
    doc = {**asset.document, "scene": selected_scene}
    scene_roots = doc["scenes"][selected_scene].get("nodes", [])
    require(type(scene_roots) is list and scene_roots and len(set(scene_roots)) == len(scene_roots) and
            all(type(n) is int and 0 <= n < len(h.nodes) and n not in h.parent for n in scene_roots) and
            any(n in scene_roots for n in h.ancestors(chassis)), "Selected scene must uniquely contain the configured carrier hierarchy.")
    to_chassis = authored.inverse_rigid(h.bind(chassis))
    relative = lambda node: authored.mul(to_chassis, h.bind(node))
    body = profile["body_mesh_nodes"]
    require(type(body) is list and body and len(set(body)) == len(body), "Declare all source body mesh nodes explicitly.")
    body_meshes = set()
    for node in body:
        node = authored.index(node, h.nodes, "body node")
        require(h.under(node, chassis), "Body mesh belongs to another hierarchy.")
        body_meshes.add(h.mesh(node))
        relative(node)

    def ref(row):
        exact_fields(row, {"node", "primitive"}, "optic role")
        node = authored.index(row["node"], h.nodes, "optic node")
        require(h.under(node, chassis), "Optic role belongs to another carrier.")
        mesh = h.mesh(node)
        relative(node)
        primitive = authored.index(row["primitive"], h.meshes[mesh]["primitives"], "optic primitive")
        material = h.meshes[mesh]["primitives"][primitive].get("material")
        authored.index(material, doc.get("materials", []), "optic material")
        return PartKey(mesh, primitive, material)

    optics = profile["optics"]
    exact_fields(optics, {"cabin", "front", "rear"}, "optical declaration")
    for end in ("front", "rear"):
        exact_fields(optics[end], {"assembly", "cover"}, end + " optical assembly")
    require(type(optics["cabin"]) is list, "Cabin optics must be explicit, even if empty.")
    rows = profile["lamps"]
    require(type(rows) is list and 3 <= len(rows) <= 32, "Declare independent headlamp, combined tail/brake and reverse emitter(s).")
    emitted, selected = [], {"front": [], "rear": []}
    seen_labels, seen_nodes, seen_meshes, required_roles = set(), set(), set(), set()
    material_owners = {}
    occupied = entities | resources | set(SCHEMAS) | set(authored.SCHEMAS) | {authored.RELATION}
    for row in rows:
        exact_fields(row, {"id", "role", "emitter", "mount_node", "optical_origin_node", "aim_tip_node", "light",
                           "lit_emissive_intensity", "brake_emissive_intensity", "tail_fraction"}, "individual lamp")
        label, kind = row["id"], row["role"]
        require(type(label) is str and re.fullmatch(r"[a-z0-9_-]{1,48}", label) and label not in seen_labels and kind in ROLES,
                "Lamp needs a unique stable ID and exact supported role.")
        seen_labels.add(label); required_roles.add(kind)
        part = ref(row["emitter"])
        node = row["emitter"]["node"]
        require(node not in seen_nodes and node not in body and part.mesh not in seen_meshes and part.mesh not in body_meshes and
                part.primitive == 0 and len(h.meshes[part.mesh]["primitives"]) == 1,
                "Emitter needs an isolated, non-instanced rigid mesh with exactly one primitive, never a body or lens atlas.")
        seen_nodes.add(node); seen_meshes.add(part.mesh)
        mat = doc["materials"][part.material]
        color = authored.vector(mat.get("emissiveFactor", [0, 0, 0]), 3, "source emitter color")
        require(all(0 <= c <= 1 for c in color) and any(c > 0 for c in color),
                "Source emitter has no positive authored color. Author its original emission and mask; no inferred lamp tint.")
        bindings = mat.get("pbrMetallicRoughness", {})
        primitive = h.meshes[part.mesh]["primitives"][0]
        texture_refs = [bindings.get("baseColorTexture"), bindings.get("metallicRoughnessTexture"),
                        mat.get("normalTexture"), mat.get("occlusionTexture"), mat.get("emissiveTexture")]
        charts = set()
        for tex in texture_refs:
            if tex is None:
                continue
            require(type(tex) is dict and not tex.get("extensions") and type(tex.get("texCoord", 0)) is int and
                    tex.get("texCoord", 0) >= 0 and "TEXCOORD_" + str(tex.get("texCoord", 0)) in primitive["attributes"],
                    "Emitter texture chart/transform is unsupported or absent; preserve exact authored UVs.")
            authored.index(tex.get("index"), doc.get("textures", []), "emitter texture")
            charts.add(tex.get("texCoord", 0))
        require(len(charts) <= 1, "Emitter channels must share the existing cooked UV chart; no flattening or UV inference.")
        record = material_map.get(str(part.material))
        exact_fields(record, {"resource_id", "sha256"}, "isolated cooked emitter material source")
        source_material = identifier(record["resource_id"], "isolated source material")
        require(source_material in resources, "The original cooked emitter material is not in the destination inventory.")
        source_hash = digest(record["sha256"], "isolated cooked emitter material")
        require(material_owners.setdefault(source_material, part.material) == part.material,
                "Different original glTF emitter materials cannot alias one cooked material ID.")

        def marker(name):
            return h.marker(authored.index(row[name], h.nodes, name), name)
        mount, origin, tip = (marker(k) for k in ("mount_node", "optical_origin_node", "aim_tip_node"))
        require(len({chassis, mount, origin, tip, node}) == 5 and h.under(mount, chassis) and
                h.under(node, mount) and h.under(origin, mount) and h.under(tip, origin),
                "Emitter, optical origin and aim tip must be explicitly authored under one separate chassis mount marker.")
        p, o, t = (authored.trans(relative(n)) for n in (mount, origin, tip))
        direction = tuple(b - a for a, b in zip(o, t))
        length = math.hypot(*direction)
        require(EPS < length <= 5 and math.hypot(*p) <= 20,
                "Mount/aim markers must supply a distinct physically local optical frame.")
        axis = tuple(v / length for v in direction)
        offset_vec = tuple(b - a for a, b in zip(p, o))
        offset = sum(a * b for a, b in zip(offset_vec, axis))
        require(0 <= offset <= 5 and math.hypot(*(v - a * offset for v, a in zip(offset_vec, axis))) <= EPS,
                "Optical origin must lie on its authored beam axis, ahead of the emitter mount; no runtime off-axis guess.")
        front = kind == "headlamp"
        require((p[2] > EPS and axis[2] > EPS and axis[1] <= 0) if front else (p[2] < -EPS and axis[2] < -EPS),
                "Authored dipped headlight must face chassis +Z and down/level, rear lamp -Z; no automatic mirroring.")
        light = row["light"]
        exact_fields(light, {"linear_rgb", "intensity", "range_m", "half_angle_degrees"}, "explicit spot light tuning")
        rgb = authored.vector(light["linear_rgb"], 3, "explicit light color")
        intensity, distance, cone = (authored.number(light[key], key) for key in ("intensity", "range_m", "half_angle_degrees"))
        lit, brake, tail = (authored.number(row[key], key) for key in ("lit_emissive_intensity", "brake_emissive_intensity", "tail_fraction"))
        require(all(0 <= c <= 1 for c in rgb) and any(fp32(c) > 0 for c in rgb) and fp32(intensity) > 0 and fp32(distance) > 0 and 1 <= cone <= 89 and
                fp32(lit) > 0 and 0 < tail < 1 and 0 < fp32(tail) < 1 and
                (fp32(brake) > fp32(lit) if kind == "tail_brake" else brake == lit),
                "Author valid spot intensity/color/range/cone and original-emitter material strengths; rear brake must be stronger than tail.")
        ids = {key: str(uuid.uuid5(namespace, "VICE.vehicle.lamp/" + label + "/" + key))
               for key in ("entity", "mesh", "off", "lit", "brake")}
        if kind != "tail_brake":
            ids["brake"] = ids["lit"]
        require(not occupied.intersection(ids.values()) and len(set(ids.values())) == (5 if kind == "tail_brake" else 4),
                "A deterministic lamp entity/mesh/material ID is occupied; never overwrite destination data.")
        occupied.update(ids.values())
        matrix = relative(node)
        bake = tuple(tuple(matrix[i][j] - (p[i] if i < 3 and j == 3 else 0.) for j in range(4)) for i in range(4))
        selected["front" if front else "rear"].append(part)
        variants = [{"id": ids[key], "emissive_intensity": val} for key, val in (("off", 0.), ("lit", lit), ("brake", brake))
                    if key != "brake" or kind == "tail_brake"]
        emitted.append({"id": label, "role": kind, "entity_id": ids["entity"], "mesh_resource": ids["mesh"],
                        "source_primitive": {"node": node, "mesh": part.mesh, "primitive": 0, "material": part.material,
                                             "apply_matrix_column_major": [bake[i][j] for j in range(4) for i in range(4)],
                                             "preserve_original_uv_and_vertex_channels": True},
                        "material_variants": {"source_resource": source_material, "source_cooked_sha256": source_hash,
                                              "copy_exact_except_stable_id_and_emissive_intensity": variants},
                        "off_render_material": ids["off"], "local_rotation_xyzw": [0, 0, 0, 1], "local_scale": [1, 1, 1],
                        "light": {"type": "spot", "color": list(rgb), "intensity": intensity, "range": distance,
                                  "spot_half_angle_degrees": cone, "spot_axis": list(axis), "spot_origin_offset": offset, "enabled": True},
                        "mount": component(MOUNT, [carrier, ROLES[kind], *p, ids["lit"], ids["brake"], tail]),
                        "placement": "derive_from_verified_existing_carrier_pose_and_region; runtime mount owns motion; no second relation",
                        "nonphysical_render_only": True})
    require(required_roles == set(ROLES), "All headlamp, tail/brake and reverse roles need isolated authored emitter(s).")
    declaration = Declaration(asset.digest, tuple(ref(q) for q in optics["cabin"]),
                              Lamp(ref(optics["front"]["assembly"]), ref(optics["front"]["cover"]), tuple(selected["front"])),
                              Lamp(ref(optics["rear"]["assembly"]), ref(optics["rear"]["cover"]), tuple(selected["rear"])))
    optical = authored_optics(doc, asset.digest, declaration, decode_rgba8)
    # Shared material changes may only affect exactly the declared role's
    # primitives. A body atlas/cabin sheet reused as an emitter is never valid.
    for material in {s.part.material for s in optical if s.thin is not None or s.can_bind_emitter}:
        allowed = {(s.part.mesh, s.part.primitive) for s in optical if s.part.material == material and (s.thin is not None or s.can_bind_emitter)}
        users = {(mi, pi) for mi, mesh in enumerate(h.meshes) for pi, primitive in enumerate(mesh.get("primitives", []))
                 if primitive.get("material") == material}
        require(users == allowed, "Emitter or optical-cover material also serves an unlisted primitive; preserve the body/atlas and split source first.")
    return {"status": "preflight_only", "format": "vice.vehicle-lamp-staging-plan.v1", "source_sha256": asset.digest,
            "destination_world_sha256": inventory["world_sha256"], "carrier_entity": carrier, "schemas": SCHEMAS,
            "initial_carrier_state": component(STATE, [False, False, False]),
            "planned_emitters": sorted(emitted, key=lambda x: x["id"]),
            "optics": [{"role": s.role, "node": s.node, "mesh": s.part.mesh, "primitive": s.part.primitive,
                        "source_material_index": s.part.material, "path": "normal_imported_thin_glass" if s.thin else "preserve_opaque_source"}
                       for s in optical],
            "no_changes": ["body", "existing cabin panes", "housing", "physics", "wheel and steering relations", "camera", "radio", "renderer quality"],
            "stage_gate": "recheck actual source and destination hashes, typed carrier, original cooked material bytes, mesh/UV geometry, new IDs and cooked resources; native visual review required"}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source_glb", type=Path)
    parser.add_argument("author_map", type=Path)
    parser.add_argument("destination_inventory", type=Path)
    args = parser.parse_args(argv)
    try:
        from vehicle_optics_bridge import embedded_texture_decoder
        def read(path):
            with path.open("rb") as source:
                return authored.decode_json(source.read(authored.MAX_JSON + 1), "author metadata")
        asset = authored.load_asset(args.source_glb)
        require(asset.storage == "glb", "Use one sealed embedded GLB, not external data.")
        plan = preflight(asset, read(args.author_map), read(args.destination_inventory),
                         embedded_texture_decoder(args.source_glb, asset.document))
        with args.source_glb.open("rb") as source:
            require(hashlib.file_digest(source, "sha256").hexdigest() == asset.digest,
                    "Source changed during preflight; re-export/reseal before staging.")
        print(json.dumps(plan, indent=2, sort_keys=True, allow_nan=False))
        return 0
    except (authored.PreflightError, UnresolvedOpticalRole, OSError, ValueError, TypeError, KeyError, IndexError, AttributeError) as exc:
        print(json.dumps({"status": "held", "detail": str(exc)}, allow_nan=False), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
