"""Generated neutral chassis only; no imported vehicle model or user data."""
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

import vehicle_import_preflight as imported
from vehicle_optics import UnresolvedOpticalRole
import vehicle_lamp_preflight as lamps


def uid(n):
    return f"70000000-0000-4000-8000-{n:012x}"


def fixture():
    chassis = 0
    nodes = [{"children": []}]
    meshes = []
    def node(parent, **kw):
        n = len(nodes); nodes.append(kw)
        nodes[parent].setdefault("children", []).append(n)
        return n
    def mesh(parent, mat, **kw):
        n = node(parent, mesh=len(meshes), **kw)
        meshes.append({"primitives": [{"material": mat, "attributes": {"POSITION": 0}}]})
        return n
    def ref(n):
        return {"node": n, "primitive": 0}
    body = mesh(chassis, 0)
    front_housing, rear_housing = mesh(chassis, 1), mesh(chassis, 2)
    front_cover, rear_cover = mesh(chassis, 3), mesh(chassis, 4)
    pane = mesh(chassis, 5)
    def glass(color):
        return {"doubleSided": True, "alphaMode": "BLEND", "pbrMetallicRoughness": {
            "metallicFactor": 0, "baseColorFactor": [*color, 1], "roughnessFactor": .2},
            "extensions": {"KHR_materials_transmission": {"transmissionFactor": 1}}}
    mats = [{"alphaMode": "OPAQUE"}] * 3 + [glass((1, 1, 1)), glass((.8, .2, .1)), glass((.9, .9, 1))]
    rows = []
    for i, (kind, x, z) in enumerate((("headlamp", -.5, 2.), ("headlamp", .5, 2.),
                                      ("tail_brake", -.5, -2.), ("tail_brake", .5, -2.), ("reverse", .2, -2.)), 6):
        front = z > 0
        marker = node(chassis, translation=[x, .6, z])
        visual = mesh(marker, i, translation=[0, .02, 0])
        rgb = [1, .85, .65] if front else [1, .05, .02] if kind == "tail_brake" else [1, 1, 1]
        mats.append({"alphaMode": "OPAQUE", "emissiveFactor": rgb})
        origin = node(marker, translation=[0, -.01, .1 if front else -.1])
        tip = node(origin, translation=[0, -.1, 1 if front else -1])
        rows.append({"id": f"lamp-{i}", "role": kind, "emitter": ref(visual), "mount_node": marker,
                     "optical_origin_node": origin, "aim_tip_node": tip,
                     "light": {"linear_rgb": rgb, "intensity": 7, "range_m": 16, "half_angle_degrees": 28},
                     "lit_emissive_intensity": 1.5, "brake_emissive_intensity": 3.5 if kind == "tail_brake" else 1.5,
                     "tail_fraction": .2})
    doc = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [chassis]}], "nodes": nodes,
           "meshes": meshes, "materials": mats, "accessors": [{"bufferView": 0, "componentType": 5126,
                  "count": 3, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0]}],
           "bufferViews": [{"buffer": 0, "byteLength": 36}], "buffers": [{"byteLength": 36}]}
    profile = {"format": lamps.FORMAT, "source_sha256": "a"*64, "destination_world_sha256": "b"*64,
               "asset_namespace": uid(77), "carrier_entity": uid(1), "scene": 0, "chassis_node": chassis,
               "body_mesh_nodes": [body], "optics": {"cabin": [ref(pane)],
                  "front": {"assembly": ref(front_housing), "cover": ref(front_cover)},
                  "rear": {"assembly": ref(rear_housing), "cover": ref(rear_cover)}}, "lamps": rows}
    inventory = {"format": lamps.INVENTORY_FORMAT, "source_sha256": "a"*64, "world_sha256": "b"*64,
                 "entity_ids": [uid(1)], "vehicle_carrier_ids": [uid(1)], "configured_lamp_carrier_ids": [],
                 "resource_ids": [uid(i) for i in range(6, 11)], "component_types": {},
                 "isolated_emitter_materials": {str(i): {"resource_id": uid(i), "sha256": "c"*64} for i in range(6, 11)}}
    return doc, profile, inventory


def plan(doc, profile, inventory):
    def no_raster(_):
        raise AssertionError("constant neutral optics should not read a raster")
    return lamps.preflight(imported.Asset(doc, "a"*64, "glb"), profile, inventory, no_raster)


class LampAuthoringTest(unittest.TestCase):
    def test_actual_schema_material_preservation_and_axis(self):
        doc, profile, inventory = fixture()
        before = deepcopy((doc, profile, inventory))
        p = plan(doc, profile, inventory)
        self.assertEqual((doc, profile, inventory), before)
        self.assertEqual(plan(doc, profile, inventory), p)
        self.assertEqual(p["status"], "preflight_only")
        self.assertEqual(p["schemas"], lamps.SCHEMAS)
        self.assertEqual(p["initial_carrier_state"]["fields"], [{"id": i, "value": False} for i in (1, 2, 3)])
        self.assertEqual(len(p["planned_emitters"]), 5)
        distinct = []
        for row in p["planned_emitters"]:
            field = [x["value"] for x in row["mount"]["fields"]]
            self.assertEqual(field[:2], [uid(1), lamps.ROLES[row["role"]]])
            self.assertAlmostEqual(row["light"]["spot_origin_offset"], (.1**2+.01**2)**.5)
            self.assertEqual(row["light"]["spot_axis"][2] > 0, row["role"] == "headlamp")
            self.assertAlmostEqual(row["source_primitive"]["apply_matrix_column_major"][13], .02)
            self.assertTrue(row["source_primitive"]["preserve_original_uv_and_vertex_channels"])
            self.assertTrue(row["nonphysical_render_only"])
            variants = row["material_variants"]["copy_exact_except_stable_id_and_emissive_intensity"]
            self.assertEqual([v["emissive_intensity"] for v in variants], [0, 1.5, 3.5] if row["role"] == "tail_brake" else [0, 1.5])
            self.assertEqual(field[5] == field[6], row["role"] != "tail_brake")
            distinct.extend([row["mesh_resource"], row["entity_id"], *(v["id"] for v in variants)])
        self.assertEqual(len(distinct), len(set(distinct)))
        self.assertTrue(all(x["path"] == "preserve_opaque_source" for x in p["optics"] if "assembly" in x["role"]))
        self.assertEqual(sum(x["path"] == "normal_imported_thin_glass" for x in p["optics"]), 3)

    def test_no_inference_and_no_occupied_ids(self):
        def hold(change):
            d, a, i = fixture(); change(d, a, i)
            with self.assertRaises((imported.PreflightError, UnresolvedOpticalRole)):
                plan(d, a, i)
        hold(lambda d,a,i: a.update(source_sha256="d"*64))
        hold(lambda d,a,i: i.update(world_sha256="d"*64))
        hold(lambda d,a,i: i.update(vehicle_carrier_ids=[]))
        hold(lambda d,a,i: i.update(configured_lamp_carrier_ids=[uid(1)]))
        hold(lambda d,a,i: i["component_types"].update({lamps.MOUNT: {"version": 2}}))
        hold(lambda d,a,i: a["lamps"][0].update(emitter={"node":a["body_mesh_nodes"][0],"primitive":0}))
        hold(lambda d,a,i: a["lamps"][0].update(emitter=deepcopy(a["optics"]["front"]["cover"])))
        hold(lambda d,a,i: d["meshes"][d["nodes"][a["lamps"][0]["emitter"]["node"]]["mesh"]]["primitives"].append({"material":0,"attributes":{"POSITION":0}}))
        hold(lambda d,a,i: d["materials"][6].update(emissiveFactor=[0,0,0]))
        hold(lambda d,a,i: d["meshes"][0]["primitives"][0].update(material=6))
        hold(lambda d,a,i: d["nodes"][a["lamps"][0]["aim_tip_node"]].update(translation=[0,0,-1]))
        hold(lambda d,a,i: d["nodes"][a["lamps"][0]["optical_origin_node"]].update(translation=[.3,0,.1]))
        hold(lambda d,a,i: a["lamps"][2].update(brake_emissive_intensity=1.5))
        hold(lambda d,a,i: a["lamps"].pop())
        hold(lambda d,a,i: i["isolated_emitter_materials"].pop("6"))
        hold(lambda d,a,i: i["isolated_emitter_materials"]["7"].update(resource_id=uid(6)))
        hold(lambda d,a,i: a["lamps"][0]["light"].update(intensity=1e-100))
        hold(lambda d,a,i: a["lamps"][2].update(brake_emissive_intensity=1.500000000001))
        with self.assertRaises(imported.PreflightError):
            lamps.fp32(1e39)
        hold(lambda d,a,i: i["entity_ids"].append(plan(d,a,i)["planned_emitters"][0]["entity_id"]))
        hold(lambda d,a,i: d["materials"][3].update(doubleSided=False))
        hold(lambda d,a,i: d["materials"][6].update(emissiveTexture={"index":0, "texCoord":1}))

    def test_generated_glb_cli_reads_source_but_writes_no_assets(self):
        with tempfile.TemporaryDirectory(prefix="vice-lamp-preflight-") as tmp:
            root=Path(tmp); d,a,i=fixture(); j=json.dumps(d,separators=(",",":")).encode(); j+=b" "*((-len(j))%4)
            tri=struct.pack("<9f",0,0,0,1,0,0,0,1,0)
            blob=struct.pack("<4sII",b"glTF",2,28+len(j)+len(tri))+struct.pack("<I4s",len(j),b"JSON")+j+struct.pack("<I4s",len(tri),b"BIN\0")+tri
            glb=root/"neutral.glb"; glb.write_bytes(blob)
            a["source_sha256"]=i["source_sha256"]=hashlib.sha256(blob).hexdigest()
            author=root/"author.json"; author.write_text(json.dumps(a)); inv=root/"inventory.json"; inv.write_text(json.dumps(i))
            before={x.name:x.read_bytes() for x in root.iterdir()}
            result=subprocess.run([sys.executable,"-B",str(Path(lamps.__file__)),str(glb),str(author),str(inv)],capture_output=True,text=True,check=False)
            self.assertEqual(result.returncode,0,result.stderr)
            self.assertEqual(json.loads(result.stdout)["source_sha256"],a["source_sha256"])
            self.assertEqual({x.name:x.read_bytes() for x in root.iterdir()},before)
            a["source_sha256"]="d"*64; author.write_text(json.dumps(a))
            result=subprocess.run([sys.executable,"-B",str(Path(lamps.__file__)),str(glb),str(author),str(inv)],capture_output=True,text=True,check=False)
            self.assertEqual(result.returncode,2)
            self.assertEqual(json.loads(result.stderr)["status"],"held")


if __name__ == "__main__":
    unittest.main()
