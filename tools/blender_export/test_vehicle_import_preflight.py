"""Executable VICE vehicle preflight regression: only authored synthetic glTF/GLB inputs."""
import copy
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

import vehicle_import_preflight as imp

NS="b87d1564-5146-4b29-a882-a3e6951cfaf2"
CARRIER="fad573a2-f400-442f-9519-14cc77fe216a"


def fixture():
    nodes=[]
    def node(parent=None,**props):
        # All names intentionally misleading and duplicated. Only explicit indices count.
        i=len(nodes)
        nodes.append({"name":"door left glass wheel",**props})
        if parent is not None:
            nodes[parent].setdefault("children",[]).append(i)
        return i
    root=node(translation=[12,3,4],rotation=[0,math.sin(.31),0,math.cos(.31)])
    body=node(root,mesh=0)
    roles=[]
    for slot,x,z in (("FL",-.78,1.51),("FR",.78,1.51),("RL",-.78,-1.22),("RR",.78,-1.22)):
        pivot=node(root,translation=[x,-.37,z])
        n=node(pivot,mesh=1)  # Valid mesh instancing: different rigid vehicle nodes.
        roles.append({"kind":"wheel","slot":slot,"pivot_node":pivot,"mesh_nodes":[n],"neutral_suspension_m":.30})
    hub=roles[0]["pivot_node"]
    caliper=node(hub,mesh=2)
    roles.append({"kind":"caliper","slot":"FL","pivot_node":hub,"mesh_nodes":[caliper],"neutral_suspension_m":.30})
    column=node(root,translation=[.31,.34,.48],rotation=[math.sin(math.pi/12),0,0,math.cos(math.pi/12)])
    # One more submesh on the same authored column, not inferred from its name.
    rod=node(column,mesh=3,translation=[.02,.05,0])
    rim=node(column,mesh=4)
    tip=node(column,translation=[0,0,.12])
    roles.append({"kind":"steering_column","pivot_node":column,"shaft_tip_node":tip,"mesh_nodes":[rod,rim],
                  "signed_ratio":-14.5,"lock_radians":7.5})
    gp=node(root,matrix=[1,0,0,0, 0,1,0,0, 0,0,1,0, 0,.45,.78,1])
    g=node(gp,mesh=5)
    roles.append({"kind":"fixed","id":"window-control","pivot_node":gp,"mesh_nodes":[g]})
    doc={"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[root]}],"nodes":nodes,
         "meshes":[{"primitives":[{"attributes":{"POSITION":0},"material":0}]} for _ in range(6)],
         "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3",
                       "min":[0,0,0],"max":[1,1,0]}],
         "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36,"target":34962}],
         "buffers":[{"byteLength":36}],"materials":[{"alphaMode":"OPAQUE","doubleSided":False}]}
    a={"format":imp.FORMAT,"asset_namespace":NS,"carrier_entity":CARRIER,"chassis_node":root,
       "body_mesh_nodes":[body],"suspension_travel_m":.5,"parts":roles}
    i={"entity_ids":[CARRIER],"resource_ids":[],"component_types":{}}
    return doc,a,i


def encoded(doc):
    return json.dumps(doc,sort_keys=True,separators=(",",":")).encode()


def sealed(doc,a,storage="glb"):
    dig=hashlib.sha256(encoded(doc)).hexdigest()
    a["source_sha256"]=dig
    return imp.Asset(doc,dig,storage)


def write_glb(filename,doc):
    data=encoded(doc)
    data+=b" "*((-len(data))%4)
    triangle=struct.pack("<9f",0,0,0, 1,0,0, 0,1,0)
    total=12+8+len(data)+8+len(triangle)
    filename.write_bytes(struct.pack("<4sII",b"glTF",2,total)+struct.pack("<II",len(data),0x4E4F534A)+data+
                         struct.pack("<II",len(triangle),0x004E4942)+triangle)


class Checks(unittest.TestCase):
    def case(self,change,code):
        d,a,i=fixture()
        change(d,a,i)
        source=sealed(d,a)
        with self.assertRaises(imp.PreflightError) as raised:
            imp.preflight(source,a,i)
        self.assertEqual(raised.exception.code,code,str(raised.exception))

    def test_semantic_plan_keeps_frames_and_types(self):
        d,a,i=fixture()
        # Even an exact schema already reserved for the same component is compatible.
        data=imp.SCHEMAS[imp.RENDER_PART]
        i["component_types"][imp.RENDER_PART]={**data,"fields":list(data["fields"])}
        a0=sealed(d,a)
        source_before=copy.deepcopy(d)
        plan=imp.preflight(a0,a,i)
        self.assertEqual(d,source_before)
        self.assertEqual(plan,imp.preflight(a0,a,i))
        self.assertTrue(plan["stage_inventory"]["checked"])
        self.assertFalse(any(plan[k] for k in ("asset_changes","physics_changes","shader_changes","runtime_changes")))
        roles={row["role"]:row for row in plan["planned_parts"]}
        self.assertEqual(len(roles),7)
        self.assertEqual(len(set(row["mesh_resource"] for row in roles.values())),7)
        self.assertEqual(roles["wheel/FL"]["primitives_from"][0]["mesh_index"],
                         roles["wheel/FR"]["primitives_from"][0]["mesh_index"])
        self.assertEqual(roles["wheel/FL"]["component"]["fields"][-1],{"id":6,"value":True})
        self.assertEqual(roles["caliper/FL"]["component"]["fields"][-1],{"id":6,"value":False})
        self.assertEqual(roles["fixed/window-control"]["component"]["fields"][3],{"id":4,"value":-1})
        shaft=roles["steering_column"]
        self.assertEqual(shaft["carrier_entity"],CARRIER)
        self.assertEqual(shaft["component"]["type"],imp.STEERING_COLUMN)
        vals=[field["value"] for field in shaft["component"]["fields"]]
        for p,q in zip(vals,[.31,.34,.48,0.,-.5,math.sqrt(.75),-14.5,7.5]):
            self.assertAlmostEqual(p,q,places=7)
        baked=shaft["primitives_from"][0]["apply_matrix_column_major"]
        self.assertAlmostEqual(baked[12],.02)
        self.assertAlmostEqual(baked[13],.05*math.sqrt(.75))
        self.assertAlmostEqual(baked[14],.025)

    def test_both_asset_containers_use_actual_cli_and_never_fetch_external(self):
        # The .gltf references a nonexistent buffer; metadata-only preflight is
        # useful and flags the separate cooker/authenticated closure requirement.
        d,a,i=fixture()
        with tempfile.TemporaryDirectory() as local:
            p=Path(local)
            profile = p/"sidecar.json"
            stage = p/"stage.json";stage.write_text(json.dumps(i))
            glb=p/"fiction.glb";write_glb(glb,d)
            a["source_sha256"]=hashlib.sha256(glb.read_bytes()).hexdigest()
            profile.write_text(json.dumps(a))
            def invoke(path):
                return subprocess.run([sys.executable,imp.__file__,str(path),str(profile),"--inventory",
                                       str(stage)],capture_output=True,check=True,text=True)
            self.assertEqual(len(json.loads(invoke(glb).stdout)["planned_parts"]),7)
            d["buffers"][0]["uri"]="not-read-at-all.bin"
            gltf=p/"fiction.gltf";gltf.write_bytes(encoded(d))
            a["source_sha256"]=hashlib.sha256(gltf.read_bytes()).hexdigest()
            profile.write_text(json.dumps(a))
            out=json.loads(invoke(gltf).stdout)
            self.assertIn("external_buffers_not_read",{w["code"] for w in out["warnings"]})

    def test_existing_nonopted_cabin_is_static(self):
        d,a,i=fixture()
        a["parts"]=[x for x in a["parts"] if x["kind"]!="steering_column"]
        plan=imp.preflight(sealed(d,a),a)
        self.assertNotIn(imp.STEERING_COLUMN,plan["relation_schemas"])
        self.assertIn("steering_left_static",{w["code"] for w in plan["warnings"]})
        self.assertFalse(plan["stage_inventory"]["checked"])

    def test_negative_explicit_asset_contract(self):
        cases=(
          ("wrong version",lambda d,a,i:d["asset"].update(version="1.0"),"source_format"),
          ("different scene",lambda d,a,i:d["scenes"][0].update(nodes=[]),"missing_body_scene"),
          ("guessed from names",lambda d,a,i:a.pop("format"),"missing_explicit_author_map"),
          ("roles overlap",lambda d,a,i:a["parts"][1].update(mesh_nodes=a["parts"][0]["mesh_nodes"]),"merged_or_duplicate_part"),
          ("merged into dash",lambda d,a,i:a["parts"][5].update(mesh_nodes=a["body_mesh_nodes"]),"merged_or_duplicate_part"),
          ("has zero separated components",lambda d,a,i:a["parts"][5].update(mesh_nodes=[]),"missing_separate_mesh"),
          ("wrong parent",lambda d,a,i:a["parts"][5].update(pivot_node=a["parts"][0]["pivot_node"]),"unbound_pivot"),
          ("wheel quadrant promise incorrect",lambda d,a,i:a["parts"][0].update(slot="RR"),"wrong_wheel_quadrant"),
          ("missing rear",lambda d,a,i:a["parts"].pop(3),"missing_wheel_slots"),
          ("wheel rest too long",lambda d,a,i:a["parts"][0].update(neutral_suspension_m=.51),"invalid_neutral_suspension"),
          ("caliper rest differs",lambda d,a,i:a["parts"][4].update(neutral_suspension_m=.35),"caliper_pivot_mismatch"),
          ("coincident axis",lambda d,a,i:d["nodes"][a["parts"][5]["shaft_tip_node"]].update(translation=[0,0,0]),"missing_shaft_axis"),
          ("zero ratio",lambda d,a,i:a["parts"][5].update(signed_ratio=0),"invalid_steering_ratio_or_lock"),
          ("cockpit pivot equals road hub",lambda d,a,i:d["nodes"][a["parts"][5]["pivot_node"]].update(
              translation=d["nodes"][a["parts"][0]["pivot_node"]]["translation"]),"cabin_pivot_matches_road_hub"),
          ("binary32 travel rounding",lambda d,a,i:(a.update(suspension_travel_m=.35),
              a["parts"][0].update(neutral_suspension_m=.35)),"invalid_neutral_suspension"),
          ("bad mirrored scale",lambda d,a,i:d["nodes"][0].update(scale=[-1,1,1]),"apply_scale_or_affine_in_source"),
          ("edited shaft art on animation",lambda d,a,i:d.update(animations=[{"channels":[{"target":
              {"node":a["parts"][5]["pivot_node"],"path":"rotation"}}]}]),"animated_author_part"),
          ("registry ID collision",lambda d,a,i:i["component_types"].update({imp.RENDER_PART:
              {"version":1,"name":"other kind","fields":[]}}),"stage_tag_collision"),
          ("unrelated relation meaning",lambda d,a,i:i.update(vehicle_relation_semantics="other"),"stage_tag_collision"),
          ("unknown vehicle",lambda d,a,i:i.update(entity_ids=[]),"unknown_runtime_carrier"),
        )
        for name,mutate,code in cases:
            with self.subTest(name=name):
                self.case(mutate,code)

    def test_stage_tags_and_digest_are_exact(self):
        d,a,i=fixture()
        z=sealed(d,a)
        plan=imp.preflight(z,a)
        i["resource_ids"]=[plan["planned_parts"][0]["child_entity"]]
        with self.assertRaises(imp.PreflightError) as c:
            imp.preflight(z,a,i)
        self.assertEqual(c.exception.code,"stage_tag_collision")
        a["source_sha256"]="0"*64
        with self.assertRaises(imp.PreflightError) as c:
            imp.preflight(z,a)
        self.assertEqual(c.exception.code,"stale_author_map")

    def test_missing_mesh_distinct_author_geometry_does_not_get_auto_guessed(self):
        def merged(d,a,i):
            n=a["parts"][5]["mesh_nodes"][0]
            d["nodes"][n]["mesh"]=d["nodes"][a["body_mesh_nodes"][0]]["mesh"]
        self.case(merged,"merged_or_duplicate_part")


if __name__=="__main__":
    unittest.main(verbosity=2)
