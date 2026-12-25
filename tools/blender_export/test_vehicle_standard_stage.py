"""Run exact ordinary static stage CLI on two fictional standard vehicle bundles."""
import copy
import hashlib
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

from test_vehicle_import_preflight import fixture, NS, CARRIER
from vehicle_stage_bridge import TAGGED_FORMAT
from vehicle_import_preflight import STEERING_COLUMN

HERE=Path(__file__).resolve().parent
LEGACY=Path(os.environ["VICE_EXACT_LEGACY_STAGER"]) if "VICE_EXACT_LEGACY_STAGER" in os.environ else None
MATERIALS={"Same material name": {"id":"8c55bdc7-b6d1-446b-90a0-2b3f4f8fac83","channels":{}},
           "Separate material": {"id":"49904b6e-f4e4-4653-a0b7-49ae25c701e4","channels":{}}}


def filename_fingerprint(root):
    return {str(p.relative_to(root)):p.read_bytes() for p in sorted(root.rglob("*")) if p.is_file()}


def package(path,*,vehicle):
    d,a,i=fixture()
    # Stock stage consumes actual native vertices and split normals.
    d["buffers"][0]["byteLength"]=72
    d["bufferViews"].append({"buffer":0,"byteOffset":36,"byteLength":36,"target":34962})
    d["accessors"].append({"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"})
    d["materials"]=[{"name":n,"alphaMode":"OPAQUE","doubleSided":False} for n in MATERIALS]
    for mesh in d["meshes"]:
        for primitive in mesh["primitives"]:primitive["attributes"]["NORMAL"]=1
    d["meshes"][3]["primitives"].append({"attributes":{"POSITION":0,"NORMAL":1},"material":1})
    if vehicle:
        for n,node in enumerate(d["nodes"]):
            node["extras"]={"vice_vehicle_node":"author_"+str(n)}
        authored=copy.deepcopy(a)
        authored["format"]=TAGGED_FORMAT
        reduce_index=lambda index:"author_"+str(index)
        authored["chassis_node"]=reduce_index(a["chassis_node"])
        authored["body_mesh_nodes"]=[reduce_index(n) for n in a["body_mesh_nodes"]]
        for part in authored["parts"]:
            part["pivot_node"]=reduce_index(part["pivot_node"])
            part["mesh_nodes"]=[reduce_index(n) for n in part["mesh_nodes"]]
            if "shaft_tip_node" in part:
                part["shaft_tip_node"]=reduce_index(part["shaft_tip_node"])
        authored["destination_inventory"]=i
    else:
        authored=None
    return d,authored


def write_bundle(path,d,author):
    path.mkdir(exist_ok=True)
    data=json.dumps(d,separators=(",",":")).encode()
    data+=b" "*((-len(data))%4)
    vertices=struct.pack("<18f",0,0,0, 1,0,0, 0,1,0, 0,0,1, 0,0,1, 0,0,1)
    raw=struct.pack("<4sII",b"glTF",2,12+8+len(data)+8+len(vertices))+struct.pack("<II",len(data),0x4E4F534A)+data
    raw+=struct.pack("<II",len(vertices),0x004E4942)+vertices
    (path/"scene.glb").write_bytes(raw)
    side={"schema":"vice.blender.scene","version":1,"glb":{"path":"scene.glb","sha256":hashlib.sha256(raw).hexdigest()},
          "scene":{"vice":{"vehicle":author} if author is not None else {}}}
    (path/"scene.vice.json").write_text(json.dumps(side))
    return path


def invoke(executable,bundle,assets,binding_file,materials,strict=False):
    return subprocess.run([sys.executable,str(executable),str(bundle),str(assets),str(materials),
                           "--namespace",NS,"--bindings",str(binding_file),"--geometry","streamed"]+
                          (["--strict-geometry"] if strict else []),text=True,capture_output=True)


class StandardStage(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root=Path(self.temp.name)
        self.materials=self.root/"materials.json"
        self.materials.write_text(json.dumps(MATERIALS))
        self.current=HERE/"stage_meshes.py"
    def assert_stage(self,*args,**kw):
        result=invoke(*args,**kw)
        self.assertEqual(result.returncode,0,result.stdout+result.stderr)
        return result
    @unittest.skipUnless(LEGACY,"exact original stager path supplied when auditing byte parity")
    def test_ordinary_cli_asset_bytes_report_and_public_output_unchanged(self):
        d,a=package(self.root,vehicle=False)
        bundle=write_bundle(self.root/"untagged",d,a)
        for strict in (False,True):
            for label,stage in (("old",LEGACY),("new",self.current)):
                assets=self.root/(label+str(strict))
                result=self.assert_stage(stage,bundle,assets,self.root/(label+str(strict)+".json"),self.materials,strict=strict)
                if label=="old": original=result.stdout
                else:self.assertEqual(original,result.stdout)
            self.assertEqual(filename_fingerprint(self.root/("old"+str(strict))),
                             filename_fingerprint(self.root/("new"+str(strict))))
            self.assertEqual((self.root/("old"+str(strict)+".json")).read_bytes(),
                             (self.root/("new"+str(strict)+".json")).read_bytes())
    def test_tagged_standard_import_automatically_bakes_and_emits_world_binding_plan(self):
        d,a=package(self.root,vehicle=True)
        bundle=write_bundle(self.root/"tagged",d,a)
        out=self.root/"typed.json";assets=self.root/"assets"
        self.assert_stage(self.current,bundle,assets,out,self.materials,strict=True)
        payload=json.loads(out.read_text())
        p=payload["vehicle"]
        self.assertTrue(p["destination_inventory"]["checked"])
        self.assertFalse(p["world_attachment_applied"])
        self.assertEqual(len(p["placements"]),9)  # 6 other roles, 3 actual cabin material primitives
        cabin=[x for x in p["placements"] if x["role"]=="steering_column"]
        self.assertEqual(len(cabin),3)
        self.assertEqual({x["material_resource"] for x in cabin},{v["id"] for v in MATERIALS.values()})
        for part in p["placements"]:
            self.assertEqual(part["carrier_entity"],CARRIER)
            self.assertNotIn("mesh",payload["nodes"][part["source_node"]])
            self.assertIn("virtual_geometry dense",(assets/"meshes"/(part["mesh_resource"]+".vmesh")).read_text())
        self.assertIn("mesh",payload["nodes"][1]) # body remains in original static path
        values=[x["value"] for x in cabin[0]["components"][0]["fields"]]
        self.assertEqual(cabin[0]["components"][0]["type"],STEERING_COLUMN)
        self.assertAlmostEqual(values[4],-.5)
        vc=(assets/"meshes"/(cabin[0]["mesh_resource"]+".vmesh")).read_text().splitlines()
        v=[float(x) for x in next(x for x in vc if x.startswith("vertex ")).split()[1:]]
        self.assertAlmostEqual(v[0],.02)
        self.assertAlmostEqual(v[1],.05*math.sqrt(.75))
        self.assertAlmostEqual(v[2],.025)
        saved=filename_fingerprint(assets)
        self.assert_stage(self.current,bundle,assets,out,self.materials,strict=True)
        self.assertEqual(filename_fingerprint(assets),saved)
    def test_incomplete_and_colliding_or_ambiguous_authoring_never_writes(self):
        d,a=package(self.root,vehicle=True)
        stage=self.current; assets=self.root/"existing-assets";assets.mkdir()
        (assets/"protected.txt").write_bytes(b"unrelated existing asset")
        out=self.root/"bindings.json";out.write_bytes(b"previous bindings")
        before=filename_fingerprint(assets)
        bad=copy.deepcopy(a);bad["parts"][5]["shaft_tip_node"]="no-authored-tip"
        invalid=write_bundle(self.root/"missing-tag",d,bad)
        result=invoke(stage,invalid,assets,out,self.materials)
        self.assertNotEqual(result.returncode,0)
        self.assertIn("no-authored-tip",result.stderr)
        self.assertEqual(filename_fingerprint(assets),before)
        self.assertEqual(out.read_bytes(),b"previous bindings")
        dup=copy.deepcopy(d);dup["nodes"][6]["extras"]=copy.deepcopy(dup["nodes"][7]["extras"])
        invalid=write_bundle(self.root/"duplicate-tag",dup,a)
        self.assertIn("multiple exported nodes",invoke(stage,invalid,assets,out,self.materials).stderr)
        self.assertEqual(filename_fingerprint(assets),before)
        true=write_bundle(self.root/"valid",d,a)
        self.assert_stage(stage,true,assets,out,self.materials)
        good=json.loads(out.read_text())["vehicle"]
        victim=assets/good["native_mesh_sources"][0];victim.write_bytes(b"conflicting destination mesh")
        intact=filename_fingerprint(assets);old=out.read_bytes()
        result=invoke(stage,true,assets,out,self.materials)
        self.assertNotEqual(result.returncode,0)
        self.assertIn("collides with existing data",result.stderr)
        self.assertEqual(filename_fingerprint(assets),intact)
        self.assertEqual(out.read_bytes(),old)


if __name__=="__main__":
    unittest.main(verbosity=2)
