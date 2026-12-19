"""Exercise the ordinary stage_material.py CLI with a generated vehicle GLB."""
from copy import deepcopy
import hashlib
from io import BytesIO
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from PIL import Image
from uuid import UUID, uuid5

names = ["CabinPane", "FrontHousing", "RearHousing", "RearCover"]
ids = {name: f"aaaa0000-0000-4000-8000-{i:012d}" for i, name in enumerate(names, 1)}
keys = ["cabin_01", "front_assembly", "rear_assembly", "rear_cover"]
def expect(status, msg):
    if not status:
        raise AssertionError(msg)

def glb(doc, bin_bytes):
    j = json.dumps(doc).encode()
    j += b" " * (-len(j) % 4)
    b = bin_bytes + b"\0" * (-len(bin_bytes) % 4)
    return struct.pack("<4sII", b"glTF", 2, 28 + len(j) + len(b)) + struct.pack("<I4s", len(j), b"JSON") + j + struct.pack("<I4s", len(b), b"BIN\0") + b

def main():
    stage_script, original_stage, verify_cooker = map(Path, sys.argv[1:4])
    with tempfile.TemporaryDirectory() as td:
        out = Path(td); bundle = out/"bundle"; bundle.mkdir()
        p = BytesIO(); Image.new("RGBA", (1,1),(208,170,140,155)).save(p,format="PNG")
        i0=p.getvalue()
        p = BytesIO(); Image.new("RGBA", (1,1),(211,33,44,4)).save(p,format="PNG")
        i1=p.getvalue()
        data=i0+i1
        def pane(name,rgb):
            return {"name":name,"doubleSided":True,"alphaMode":"BLEND","pbrMetallicRoughness":{
              "metallicFactor":0,"baseColorTexture":{"index":0},"baseColorFactor":[*rgb,1]},
              "extensions":{"KHR_materials_transmission":{"transmissionFactor":1,"transmissionTexture":{"index":1}}}}
        x={"asset":{"version":"2.0"},"buffers":[{"byteLength":len(data)}],
           "bufferViews":[{"buffer":0,"byteLength":len(i0)},{"buffer":0,"byteOffset":len(i0),"byteLength":len(i1)}],
           "materials":[pane(names[0],(1,.9,.8)),{"name":names[1],"emissiveFactor":[.1,.1,.1]},
                        {"name":names[2],"emissiveFactor":[.1,0,0]},pane(names[3],(.95,.22,.15))],
           "images":[{"bufferView":i,"mimeType":"image/png"} for i in range(2)],
           "textures":[{"source":i} for i in range(2)],
           "meshes":[{"primitives":[{"material":i,"attributes":{"POSITION":0,"TEXCOORD_0":1}}]} for i in range(4)],
           "nodes":[*[{"mesh":i,"extras":{"vice_vehicle_node":key}} for i,key in enumerate(keys)],
                    {"children":[0,1,2,3],"extras":{"vice_vehicle_node":"test_chassis"}}],
           "scenes":[{"nodes":[4]}],"scene":0}
        def ref(key):return {"node":key,"primitive":0}
        scene={"schema":"vice.blender.scene","version":1,"materials":{n:{} for n in names},"warnings":[],
               "scene":{"vice":{"vehicle":{"format":"vice.vehicle-authoring.tagged.v1","chassis_node":"test_chassis","optics":{
                    "format":"vice.vehicle-optics.v1","cabin":[ref(keys[0])],
                    "front":{"assembly":ref(keys[1])},"rear":{"assembly":ref(keys[2]),"cover":ref(keys[3])}}}}}}
        mapping={n:{"id":uid,"uv":"UV0","texcoord":0,"channels":{}} for n,uid in ids.items()}
        def fixture(doc, sidecar, map=mapping):
            b=glb(doc,data)
            (bundle/"scene.glb").write_bytes(b)
            c=deepcopy(sidecar);c["glb"]={"path":"scene.glb","sha256":hashlib.sha256(b).hexdigest(),"bytes":len(b)}
            (bundle/"scene.vice.json").write_text(json.dumps(c))
            (out/"material-map.json").write_text(json.dumps(map))
        def run(path,label):
            p=subprocess.run([sys.executable,"-B",str(path),str(bundle),str(out/label),str(out/"material-map.json")],
                             capture_output=True,text=True)
            return p
        fixture(x,scene)
        res=run(stage_script,"authored")
        expect(res.returncode==0,res.stderr)
        assets=out/"authored"
        mat=lambda n: assets/"materials"/(ids[n]+".vmat")
        for label in ("CabinPane","RearCover"):
            text=mat(label).read_text()
            expect("thin_glass_two_sided 1\n" in text and "fragment vice_imported_thin_glass_fs\n" in text,label)
            texture=lambda role:uuid5(UUID(ids[label]),role)
            with Image.open(assets/"textures"/f"{texture('orm')}.png") as rgba:
                expect(rgba.convert("RGBA").getpixel((0,0))==(211,255,255,255),"wrong exact packed transmission")
            with Image.open(assets/"textures"/f"{texture('base_color')}.png") as rgba:
                expect(rgba.convert("RGBA").getpixel((0,0))==(208,170,140,155),"alpha/color loss")
        for label in ("FrontHousing","RearHousing"):
            expect("fragment vice_gpu_pbr_fs\n" in mat(label).read_text() and
                   "thin_glass_two_sided" not in mat(label).read_text(),label)
        subprocess.run([str(verify_cooker),str(mat("CabinPane")),str(mat("RearCover"))],check=True)
        # No tag group / no extra normal command; output is byte-for-byte the established stock path.
        plain=deepcopy(scene);plain["scene"]["vice"]={}
        fixture(x,plain)
        p=run(original_stage,"old-stock");expect(p.returncode==0,p.stderr)
        p=run(stage_script,"new-stock");expect(p.returncode==0,p.stderr)
        tree=lambda base:{str(f.relative_to(base)):f.read_bytes() for f in base.rglob("*") if f.is_file()}
        expect(tree(out/"old-stock")==tree(out/"new-stock"),"no opt-in changed stock bytes")
        # No output on invalid authored tags, implicit shared visual changes or manual override.
        v=deepcopy(x);v["nodes"][3]["extras"]["vice_vehicle_node"]=keys[2];fixture(v,scene)
        p=run(stage_script,"bad-tag");expect(p.returncode!=0 and not (out/"bad-tag").exists(),"duplicate tag was staged")
        v=deepcopy(x);v["meshes"].append({"primitives":[{"material":0,"attributes":{"TEXCOORD_0":1}}]});fixture(v,scene)
        p=run(stage_script,"bad-shared");expect(p.returncode!=0 and not (out/"bad-shared").exists(),"unlisted material share propagated")
        bad=deepcopy(mapping);bad["CabinPane"]["base_factor"]=[1,0,0,1];fixture(x,scene,bad)
        p=run(stage_script,"bad-override");expect(p.returncode!=0 and not (out/"bad-override").exists(),"manual optical override admitted")
    print("normal vehicle-optics CLI: standard channel bytes and typed V5 compile preserved; untagged stock exact; 3 no-write rejects")

if __name__=="__main__":
    main()
