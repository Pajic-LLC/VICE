"""Joint generated controls/optics fixture using both ordinary staging commands."""
import copy
from io import BytesIO
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from uuid import UUID, uuid5

from PIL import Image

from test_vehicle_standard_stage import MATERIALS, NS, filename_fingerprint, invoke, package

HOME=Path(__file__).resolve().parent

class NormalJoinedVehicle(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root=Path(self.temp.name)
        self.legacy=os.environ.get('VICE_TEST_LEGACY_STATIC_STAGE')
        self.native_cooker=os.environ.get('VICE_TEST_V5_MATERIAL_COOKER')
        self.material_ids={'Cabin glazing': 'f6100000-0000-4000-8000-000000000001',
                           'Tail cover': 'f6100000-0000-4000-8000-000000000002'}
        self.mapping=copy.deepcopy(MATERIALS)
        for k,v in self.mapping.items():
            v.update({'uv':'UV0','texcoord':0})
        for k,v in self.material_ids.items():
            self.mapping[k]={'id':v,'uv':'UV0','texcoord':0,'channels':{}}
        self.material_mapping=self.root/'mapping.json'
        self.material_mapping.write_text(json.dumps(self.mapping))

    def make_vehicle(self):
        d,a=package(self.root,vehicle=True)
        pad=struct.pack("<6f",0,0,1,0,0,1)
        positions=struct.pack("<18f",0,0,0,1,0,0,0,1,0,0,0,1,0,0,1,0,0,1)
        p=BytesIO();Image.new("RGBA",(1,1),(208,170,140,155)).save(p,format="PNG")
        color=p.getvalue()
        p=BytesIO();Image.new("RGBA",(1,1),(211,33,44,4)).save(p,format="PNG")
        optical=p.getvalue()
        data=positions+pad+color+optical
        d["buffers"][0]["byteLength"]=len(data)
        d["bufferViews"].extend([{"buffer":0,"byteOffset":72,"byteLength":24},
                                 {"buffer":0,"byteOffset":96,"byteLength":len(color)},
                                 {"buffer":0,"byteOffset":96+len(color),"byteLength":len(optical)}])
        d["accessors"].append({"bufferView":2,"componentType":5126,"count":3,"type":"VEC2"})
        d["images"]=[{"bufferView":3+i,"mimeType":"image/png"} for i in range(2)]
        d["textures"]=[{"source":0},{"source":1}]
        def mat(n,rgb):
            return {"name":n,"doubleSided":True,"alphaMode":"BLEND","pbrMetallicRoughness":{
              "metallicFactor":0,"baseColorTexture":{"index":0},"baseColorFactor":[*rgb,1]},
              "extensions":{"KHR_materials_transmission":{"transmissionFactor":1,"transmissionTexture":{"index":1}}}}
        d["materials"].extend([mat('Cabin glazing',(1,.9,.8)),mat('Tail cover',(.95,.22,.15))])
        d["materials"][1]["emissiveFactor"]=[.1,.1,.1]
        d["meshes"][5]["primitives"][0]["material"]=2
        d["meshes"][5]["primitives"][0]["attributes"]["TEXCOORD_0"]=2
        cabin_tag=next(p["mesh_nodes"][0] for p in a["parts"] if p.get("id")=="window-control")
        def fixed(name,material):
            node=len(d["nodes"]);mesh=len(d["meshes"])
            node_tag="role-"+name; pivot_tag="pivot-"+name
            d["nodes"].extend([{"extras":{"vice_vehicle_node":pivot_tag},"children":[node+1]},
                               {"extras":{"vice_vehicle_node":node_tag},"mesh":mesh}])
            d["nodes"][0]["children"].append(node)
            d["meshes"].append({"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"material":material}]})
            a["parts"].append({"id":name,"kind":"fixed","pivot_node":pivot_tag,"mesh_nodes":[node_tag]})
            return {"node":node_tag,"primitive":0}
        front=fixed('front-housing',1)
        rear=fixed('rear-housing',1)
        cover=fixed('rear-cover',3)
        a["optics"]={"format":"vice.vehicle-optics.v1", "cabin":[{"node":cabin_tag,"primitive":0}],
                     "front":{"assembly":front},"rear":{"assembly":rear,"cover":cover}}
        return d,a,data

    def make_bundle(self,name,d,author,binary):
        path=self.root/name;path.mkdir()
        data=json.dumps(d,separators=(",",":")).encode()
        data+=b" "*((-len(data))%4)
        bin_data=binary+b"\0"*((-len(binary))%4)
        raw=struct.pack("<4sII",b"glTF",2,28+len(data)+len(bin_data))+struct.pack("<I4s",len(data),b"JSON")+data
        raw+=struct.pack("<I4s",len(bin_data),b"BIN\0")+bin_data
        (path/"scene.glb").write_bytes(raw)
        s={"schema":"vice.blender.scene","version":1,"glb":{"path":"scene.glb","sha256":hashlib.sha256(raw).hexdigest()},
           "scene":{"vice":{"vehicle":author} if author is not None else {}},
           "materials":{n:{} for n in self.mapping},"warnings":[]}
        (path/"scene.vice.json").write_text(json.dumps(s))
        return path

    def material(self,bundle,destination,script=None):
        path=script or HOME/"stage_material.py"
        return subprocess.run([sys.executable,"-B",str(path),str(bundle),str(destination),str(self.material_mapping)],
                              capture_output=True,text=True)

    def joined(self,bundle,dest,binding,legacy=None):
        m=self.material(bundle,dest,None if legacy is None else legacy/"stage_material.py")
        self.assertEqual(m.returncode,0,m.stderr)
        x=invoke(HOME/"stage_meshes.py" if legacy is None else legacy/"stage_meshes.py",bundle,dest,binding,self.material_mapping,strict=True)
        self.assertEqual(x.returncode,0,x.stdout+x.stderr)

    def test_actual_standard_material_and_mesh_pipeline_one_shared_pane(self):
        d,a,data=self.make_vehicle()
        bundle=self.make_bundle("full-vehicle",d,a,data); dest=self.root/"assets"
        bindings=self.root/"bindings.json"
        self.joined(bundle,dest,bindings)
        p=json.loads(bindings.read_text())["vehicle"]
        by_role={x['role']:x for x in p['placements']}
        self.assertFalse(p["world_attachment_applied"])
        self.assertEqual(len(p["placements"]),12)
        self.assertEqual(by_role['fixed/window-control']['material_resource'],self.material_ids['Cabin glazing'])
        self.assertEqual(by_role['fixed/rear-cover']['material_resource'],self.material_ids['Tail cover'])
        self.assertEqual(by_role['fixed/front-housing']['material_resource'],MATERIALS['Separate material']['id'])
        self.assertEqual(by_role['fixed/rear-housing']['material_resource'],MATERIALS['Separate material']['id'])
        for role in ('fixed/window-control','fixed/rear-cover'):
            asset_id=by_role[role]['material_resource']
            path=dest/"materials"/f"{asset_id}.vmat"
            self.assertIn("fragment vice_imported_thin_glass_fs\n",path.read_text())
            self.assertIn("thin_glass_two_sided 1\n",path.read_text())
            self.assertTrue((dest/"meshes"/(by_role[role]['mesh_resource']+".vmesh")).is_file())
            optics=uuid5(UUID(asset_id),'orm')
            with Image.open(dest/"textures"/f"{optics}.png") as im:
                self.assertEqual(im.convert("RGBA").getpixel((0,0)),(211,255,255,255))
        if self.native_cooker is not None:
            paths=[str(dest/"materials"/f"{uid}.vmat") for uid in self.material_ids.values()]
            tool=subprocess.run([self.native_cooker,*paths],capture_output=True,text=True)
            self.assertEqual(tool.returncode,0,tool.stdout+tool.stderr)
        old=filename_fingerprint(dest)
        first_report=bindings.read_bytes()
        self.joined(bundle,dest,bindings)
        self.assertEqual(old,filename_fingerprint(dest))
        self.assertEqual(first_report,bindings.read_bytes())

    @unittest.skipUnless(os.environ.get('VICE_TEST_LEGACY_STATIC_STAGE'),"verified optional legacy worktree for exact stock byte comparison")
    def test_both_untagged_commands_have_exact_stock_bytes(self):
        d,_,data=self.make_vehicle()
        b=self.make_bundle("untagged",d,None,data)
        for name,legacy in (("old",Path(self.legacy)),("new",None)):
            self.joined(b,self.root/name,self.root/(name+".json"),legacy)
        self.assertEqual(filename_fingerprint(self.root/"old"),filename_fingerprint(self.root/"new"))
        self.assertEqual((self.root/"old.json").read_bytes(),(self.root/"new.json").read_bytes())

    def test_material_phase_rejects_bad_vehicle_scope_without_touching_old_output(self):
        d,a,data=self.make_vehicle()
        dest=self.root/"parent";dest.mkdir()
        (dest/"previous-artifact").write_bytes(b"preserve")
        keep=filename_fingerprint(dest)
        # Invalid namespaces/tags, disconnected authored chassis, stale digest,
        # independently valid sidecar syntax with cross-vehicle optical anchor.
        invalid=[]
        v=copy.deepcopy(d); first=v["nodes"][0]["children"][0]
        v['nodes'][first]['extras']['vice_vehicle_node']="not.valid/vehicle"
        invalid.append((v,a))
        v=copy.deepcopy(d); cover=next(i for i,n in enumerate(v["nodes"])
                                   if n.get("extras",{}).get("vice_vehicle_node")=="pivot-rear-cover")
        v["nodes"][0]["children"].remove(cover)
        v["scenes"][0]["nodes"].append(cover);invalid.append((v,a))
        bad=copy.deepcopy(a);bad["source_sha256"]="a0"*32;invalid.append((d,bad))
        for i,(glb,author) in enumerate(invalid):
            bundle=self.make_bundle(f"bad-{i}",glb,author,data)
            p=self.material(bundle,dest)
            self.assertNotEqual(p.returncode,0)
            self.assertEqual(filename_fingerprint(dest),keep)

if __name__=="__main__":
    unittest.main()
