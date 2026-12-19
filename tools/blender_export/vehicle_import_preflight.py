#!/usr/bin/env python3
"""VICE tooling: verify an explicit vehicle author profile against glTF 2.0 structure."""
import argparse
from dataclasses import dataclass
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import sys
import uuid

FORMAT = "vice.vehicle-authoring.v1"  # sidecar for this tool, not a glTF extension
RELATION = "4a422162-09ab-48e9-a7bd-400100000001"
RENDER_PART = "4a422162-09ab-48e9-a7bd-400100000002"
STEERING_COLUMN = "4a422162-09ab-48e9-a7bd-400100000003"
SLOTS = ("FL", "FR", "RL", "RR")
MAX_JSON = 16 * 1024 * 1024
MAX_SOURCE = 512 * 1024 * 1024
MAX_NODES = 4096
AXIS_EPS = 1e-4
POSITION_EPS = 5e-5
SCHEMAS = {
    RENDER_PART: {"name": "Vehicle render part", "version": 1,
                  "fields": ("pivot_x:real", "pivot_y:real", "pivot_z:real", "wheel_slot:integer",
                             "rest_suspension:real", "roll:boolean")},
    STEERING_COLUMN: {"name": "Steering column", "version": 1,
                      "fields": ("pivot_x:real", "pivot_y:real", "pivot_z:real", "axis_x:real",
                                 "axis_y:real", "axis_z:real", "ratio:real", "lock:real")},
}
IDENTITY = ((1.,0.,0.,0.),(0.,1.,0.,0.),(0.,0.,1.,0.),(0.,0.,0.,1.))


class PreflightError(ValueError):
    def __init__(self, code, detail):
        super().__init__(detail)
        self.code = code


def require(ok, code, detail):
    if not ok:
        raise PreflightError(code, detail)


def identity(text, label):
    require(isinstance(text,str) and re.fullmatch("[0-9a-f-]{36}",text) is not None,
            "invalid_stage_id", label + " must be an explicitly supplied canonical UUID.")
    try:
        value=uuid.UUID(text)
    except ValueError as error:
        raise PreflightError("invalid_stage_id",label+" is not a UUID.") from error
    require(str(value)==text and value.int and text not in {RELATION,RENDER_PART,STEERING_COLUMN},
            "invalid_stage_id", label+" cannot be nil or a VICE registry identifier.")
    return value


def number(value,label):
    require(type(value) in (int,float) and abs(value)<=1e12 and math.isfinite(value),
            "invalid_numeric", label+" must be finite and in the supported numeric range.")
    return float(value)


def vector(value,count,label):
    require(isinstance(value,(list,tuple)) and len(value)==count,"invalid_vector",
            label+" must contain exactly "+str(count)+" numbers.")
    return tuple(number(x,label) for x in value)


def index(value, seq, label):
    require(type(value) is int and 0<=value<len(seq),"missing_node_or_mesh",
            label+" is missing or invalid. Pick the exact glTF array index in the author profile.")
    return value


def mul(a,b):
    return tuple(tuple(sum(a[i][k]*b[k][j] for k in range(4)) for j in range(4)) for i in range(4))


def trans(m):
    return tuple(m[i][3] for i in range(3))


def rigid(m,label):
    r=tuple(tuple(m[i][j] for i in range(3)) for j in range(3))
    column=lambda j:tuple(r[i][j] for i in range(3))
    require(all(abs(m[3][i]-IDENTITY[3][i])<=AXIS_EPS for i in range(4)) and
            all(abs(sum(a*b for a,b in zip(column(i),column(j)))-(i==j))<=AXIS_EPS
                for i in range(3) for j in range(3)),
            "apply_scale_or_affine_in_source",
            label+" is scaled or sheared. Apply object scale/transforms and export a rigid metre-based hierarchy.")
    x,y,z=column(0),column(1),column(2)
    cross=(x[1]*y[2]-x[2]*y[1],x[2]*y[0]-x[0]*y[2],x[0]*y[1]-x[1]*y[0])
    require(abs(sum(a*b for a,b in zip(cross,z))-1.)<=AXIS_EPS,"reflected_transform",
            label+" reflects the chassis frame. Apply the mirror in the model before exporting.")
    return m


def local(node,label):
    if "matrix" in node:
        require(not any(k in node for k in ("translation","rotation","scale")),"mixed_node_transform",
                label+" has both matrix and TRS. Export exactly one standard glTF transform.")
        a=vector(node["matrix"],16,label+".matrix")
        return rigid(tuple(tuple(a[4*j+i] for j in range(4)) for i in range(4)),label)
    t=vector(node.get("translation",[0,0,0]),3,label+".translation")
    q=vector(node.get("rotation",[0,0,0,1]),4,label+".rotation")
    s=vector(node.get("scale",[1,1,1]),3,label+".scale")
    require(all(abs(x-1)<=AXIS_EPS for x in s),"apply_scale_or_affine_in_source",
            label+" has object scale. Apply its scale before authoring this rigid vehicle.")
    d=math.hypot(*q)
    require(abs(d-1)<=AXIS_EPS,"bad_node_rotation",label+" must use a unit glTF xyzw quaternion.")
    x,y,z,w=(x/d for x in q)
    return ((1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w),t[0]),
            (2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w),t[1]),
            (2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y),t[2]),IDENTITY[3])


def inverse_rigid(m):
    t=trans(m)
    return tuple(tuple(m[j][i] for j in range(3))+
                 (-sum(m[j][i]*t[j] for j in range(3)),) for i in range(3))+(IDENTITY[3],)


def no_duplicate_keys(items):
    result={}
    for key,value in items:
        require(key not in result,"duplicate_json_key","Repeat key "+key+"; author declarations must be unambiguous.")
        result[key]=value
    return result


def decode_json(data, label):
    require(0<len(data)<=MAX_JSON,"metadata_budget",label+" exceeds the maximum metadata size.")
    try:
        def reject_constant(value):
            raise PreflightError("invalid_json","Non-JSON numeric constant "+value+" in "+label+".")
        v=json.loads(data,object_pairs_hook=no_duplicate_keys,parse_constant=reject_constant)
    except (json.JSONDecodeError,UnicodeDecodeError,RecursionError) as error:
        raise PreflightError("invalid_json",label+" is not a valid bounded JSON document.") from error
    require(isinstance(v,dict),"invalid_json",label+" must contain a JSON object.")
    return v


@dataclass(frozen=True)
class Asset:
    document: dict
    digest: str
    storage: str


def load_asset(path):
    size=path.stat().st_size
    require(path.is_file() and 0<size<=MAX_SOURCE,"source_budget","Choose one bounded .gltf or .glb file.")
    with path.open("rb") as stream:
        if path.suffix.lower()==".glb":
            header=stream.read(20)
            require(len(header)==20,"bad_glb_header","Export a glTF 2.0 GLB with an intact header.")
            magic,version,length,chunk_size,tag=struct.unpack("<4sIIII",header)
            require(magic==b"glTF" and version==2 and length==size
                    and tag==0x4E4F534A and 0<chunk_size<=min(MAX_JSON,size-20) and chunk_size%4==0,
                    "bad_glb_header","Export a glTF 2.0 GLB with its JSON chunk first.")
            document=decode_json(stream.read(chunk_size),"GLB JSON chunk")
            pos=20+chunk_size
            while pos<size:
                chunk=stream.read(8)
                require(len(chunk)==8,"bad_glb_chunk","GLB has an incomplete chunk header; re-export it.")
                n,kind=struct.unpack("<II",chunk)
                require(n%4==0 and pos+8+n<=size and kind!=0x4E4F534A,
                        "bad_glb_chunk","GLB chunk bounds or repeated JSON are invalid; re-export it.")
                stream.seek(n,1)
                pos+=8+n
            storage="glb"
        else:
            require(path.suffix.lower()==".gltf" and size<=MAX_JSON,"source_format",
                    "Use .gltf 2.0 or binary .glb 2.0.")
            document=decode_json(stream.read(MAX_JSON+1),"glTF metadata")
            storage="gltf"
        stream.seek(0)
        digest=hashlib.file_digest(stream,"sha256").hexdigest()
    return Asset(document,digest,storage)


class Hierarchy:
    def __init__(self, doc):
        self.nodes=doc.get("nodes",[])
        self.meshes=doc.get("meshes",[])
        self.accessors=doc.get("accessors",[])
        require(isinstance(doc.get("asset"),dict) and doc["asset"].get("version")=="2.0" and
                all(isinstance(a,list) for a in (self.nodes,self.meshes,self.accessors)) and
                0<len(self.nodes)<=MAX_NODES and all(isinstance(n,dict) for n in self.nodes),
                "source_format","Export glTF 2.0 with a bounded node/mesh hierarchy.")
        self.parent={}
        for i,node in enumerate(self.nodes):
            children=node.get("children",[])
            require(isinstance(children,list),"invalid_hierarchy","Node children must be an array.")
            for child in children:
                j=index(child,self.nodes,"child of node "+str(i))
                require(j not in self.parent,"ambiguous_hierarchy",
                        "Node "+str(j)+" has repeated/multiple parents. Export one strict hierarchy.")
                self.parent[j]=i
        self.animated=set()
        animations=doc.get("animations",[])
        require(isinstance(animations,list),"invalid_hierarchy","Animations must be an array.")
        for animation in animations:
            require(isinstance(animation,dict) and isinstance(animation.get("channels"),list),
                    "invalid_hierarchy","Invalid glTF animation channels.")
            for channel in animation["channels"]:
                target=channel.get("target",{}) if isinstance(channel,dict) else None
                require(isinstance(target,dict),"invalid_hierarchy","Invalid glTF animation target.")
                if "node" in target:
                    self.animated.add(index(target["node"],self.nodes,"animation target"))

    def ancestors(self,n):
        seen=set()
        while n is not None:
            require(n not in seen and len(seen)<128,"invalid_hierarchy","A selected node has a cycle or excessive depth.")
            seen.add(n)
            yield n
            n=self.parent.get(n)

    def under(self,n,ancestor):
        return ancestor in self.ancestors(n)

    def bind(self,n):
        chain=list(self.ancestors(n))
        require(not self.animated.intersection(chain),"animated_author_part",
                "Node "+str(n)+" is already animated under this hierarchy. Bake a neutral static source first.")
        w=IDENTITY
        for j in reversed(chain):
            w=mul(w,local(self.nodes[j],"node "+str(j)))
        return w

    def mesh(self,n):
        node=self.nodes[n]
        require("mesh" in node,"missing_separate_mesh",
                "Node "+str(n)+" is not a separate mesh part. Split the moving component or select its actual mesh node.")
        require(not any(k in node for k in ("skin","weights","camera")),"nonrigid_part",
                "Node "+str(n)+" is rigged, morphed, or a camera. Export a static, separate rigid visual part.")
        m=index(node["mesh"],self.meshes,"mesh of node "+str(n))
        mesh=self.meshes[m]
        primitives=mesh.get("primitives",[]) if isinstance(mesh,dict) else []
        require(isinstance(primitives,list) and len(primitives)>0,"missing_separate_mesh",
                "Node "+str(n)+" has no mesh primitives.")
        for primitive in primitives:
            a=primitive.get("attributes",{}) if isinstance(primitive,dict) else {}
            require(isinstance(a,dict) and "POSITION" in a and primitive.get("mode",4)==4
                    and not primitive.get("targets"),"unsupported_primitive",
                    "Node "+str(n)+" has a non-triangle or morphed primitive. Export rigid triangle geometry.")
            accessor=self.accessors[index(a["POSITION"],self.accessors,"POSITION of node "+str(n))]
            require(isinstance(accessor,dict) and accessor.get("type")=="VEC3"
                    and type(accessor.get("count")) is int and accessor["count"]>=3,
                    "unsupported_primitive","Node "+str(n)+" has no usable VEC3 position accessor.")
        return m

    def marker(self,n,description):
        node=self.nodes[n]
        ext=node.get("extensions",{})
        require(not any(k in node for k in ("mesh","skin","camera","weights")) and
                isinstance(ext,dict) and "KHR_lights_punctual" not in ext,
                "pivot_not_separate",description+" is not an empty transform node. Author a separate pivot/shaft marker.")
        return n


def registry_schema(stage,id_,kind):
    value=stage.get(id_)
    if value is None:
        return
    required=SCHEMAS[id_]
    require(value=={"name":required["name"],"version":required["version"],"fields":list(required["fields"])},
            "stage_tag_collision","Reserved "+kind+" component ID is already used by a different schema.")


def validate_stage(stage, carrier, emitted):
    if stage is None:
        return {"checked":False,"reason":"NO_DESTINATION_INVENTORY; verify UUID/type reservations before staging"}
    require(isinstance(stage,dict) and isinstance(stage.get("entity_ids"),list)
            and isinstance(stage.get("resource_ids"),list) and isinstance(stage.get("component_types"),dict),
            "invalid_stage_inventory","Supply destination entity/resource IDs and component type registry.")
    ents={str(identity(x,"entity inventory label")) for x in stage["entity_ids"]}
    resources={str(identity(x,"resource inventory label")) for x in stage["resource_ids"]}
    require(len(ents)==len(stage["entity_ids"]) and len(resources)==len(stage["resource_ids"]),
            "stage_tag_collision","Destination inventory already contains duplicate entity/resource tags.")
    require(carrier in ents,"unknown_runtime_carrier","Select the exact already-authored destination carrier; no replacement body is created.")
    for row in emitted:
        require(row["child_entity"] not in ents and row["child_entity"] not in resources
                and row["mesh_resource"] not in ents and row["mesh_resource"] not in resources,
                "stage_tag_collision","Destination UUID collision for authored part "+row["role"]+".")
    for tag in SCHEMAS:
        registry_schema(stage["component_types"],tag,tag)
    semantics=stage.get("vehicle_relation_semantics")
    require(semantics in (None,"vice.vehicle_render_part"),"stage_tag_collision",
            "Reserved vehicle child relation kind is in use by another subsystem.")
    return {"checked":True,"status":"ids_available_in_supplied_metadata_not_a_live_world_write"}


def preflight(asset, author, inventory=None):
    require(isinstance(author,dict) and author.get("format")==FORMAT,"missing_explicit_author_map",
            "Provide the VICE authoring sidecar. Names, extras and glTF node origins alone do not assign roles.")
    require(author.get("source_sha256")==asset.digest,"stale_author_map",
            "The vehicle file no longer matches the author map. Review its node indices and reseal it.")
    namespace=identity(author.get("asset_namespace"),"asset_namespace")
    carrier=str(identity(author.get("carrier_entity"),"carrier_entity"))
    h=Hierarchy(asset.document)
    chassis=index(author.get("chassis_node"),h.nodes,"chassis_node")
    scene_list=asset.document.get("scenes",[])
    require(isinstance(scene_list,list) and len(scene_list)>0,"missing_body_scene",
            "Choose or export a scene containing the entire authored car hierarchy.")
    chosen=author.get("scene",asset.document.get("scene",0 if len(scene_list)==1 else None))
    selected=scene_list[index(chosen,scene_list,"chosen scene")]
    scene_roots=selected.get("nodes",[]) if isinstance(selected,dict) else []
    require(isinstance(scene_roots,list) and scene_roots and
            all(type(n) is int and 0<=n<len(h.nodes) and n not in h.parent for n in scene_roots)
            and len(set(scene_roots))==len(scene_roots) and any(n in scene_roots for n in h.ancestors(chassis)),
            "missing_body_scene","The chosen scene does not uniquely contain the configured carrier hierarchy.")
    to_chassis=inverse_rigid(h.bind(chassis))
    relative=lambda node:mul(to_chassis,h.bind(node))
    on_chassis=lambda node:h.under(node,chassis)
    body=author.get("body_mesh_nodes")
    require(isinstance(body,list) and body,"missing_separate_mesh",
            "Declare at least one fixed body mesh node to guard against importing the dash/body as a moving part.")
    body_nodes=set()
    body_meshes=set()
    for node in body:
        n=index(node,h.nodes,"body mesh")
        require(on_chassis(n) and n not in body_nodes,"merged_or_duplicate_part","Fixed body nodes must belong to the chassis and be unique.")
        body_nodes.add(n)
        body_meshes.add(h.mesh(n))
        relative(n)
    parts=author.get("parts")
    require(isinstance(parts,list) and 1<=len(parts)<=64 and all(isinstance(x,dict) for x in parts),
            "missing_roles","Supply explicit moving-part rows and each wheel position.")
    travel=number(author.get("suspension_travel_m"),"suspension_travel_m")
    travel_fp32=struct.unpack("<f",struct.pack("<f",travel))[0]
    require(.01<=travel<=10.,"invalid_neutral_suspension",
            "Copy the existing vehicle physics travel in metres; the preflight does not tune it.")
    seen=set()
    claim={n:"fixed body" for n in body_nodes}
    shared={}
    rolling={}
    calipers=[]
    steering_pivot=None
    emitted=[]
    for p in parts:
        kind=p.get("kind")
        slot=p.get("slot")
        if kind in ("wheel","caliper"):
            require(slot in SLOTS,"unknown_wheel_slot","Use explicitly authored FL/FR/RL/RR vehicle slots.")
            key=kind+"/"+slot
        elif kind=="fixed":
            name=p.get("id")
            require(isinstance(name,str) and re.fullmatch("[a-z0-9_-]{1,48}",name) is not None,
                    "invalid_fixed_id","Assign a stable non-display ID to each fixed visual part.")
            key="fixed/"+name
        elif kind=="steering_column":
            key="steering_column"
        else:
            raise PreflightError("unknown_part_role","Use wheel, caliper, fixed or steering_column; no guessed tags.")
        require(key not in seen,"duplicate_role","Role "+key+" is configured twice.")
        seen.add(key)
        pv=h.marker(index(p.get("pivot_node"),h.nodes,key+" pivot_node"),key+" pivot")
        require(pv!=chassis and on_chassis(pv),"foreign_part",key+" pivot must be an authored marker under the carrier.")
        loc=relative(pv)
        point=trans(loc)
        require(math.hypot(*point)<=20,"invalid_pivot",key+" pivot is more than 20 m from its metric carrier.")
        if kind in ("wheel","caliper"):
            x,_,z=point
            require(abs(x)>POSITION_EPS and abs(z)>POSITION_EPS and (x<0)==slot.endswith("L") and
                    (z>0)==slot.startswith("F"),
                    "wrong_wheel_quadrant",key+" pivot doesn't match the explicit normalized VICE frame. "
                    "Orient the carrier and markers in +Y up, +Z front, X− left; no automatic mirror or slot swap.")
        group=p.get("mesh_nodes")
        require(isinstance(group,list) and len(group)>0,"missing_separate_mesh",
                key+" has no separate visuals. Split it from the body/interior and assign the resulting mesh node(s).")
        g=[]
        for raw in group:
            n=index(raw,h.nodes,key+" mesh")
            require(n not in claim,"merged_or_duplicate_part",
                    key+" shares node "+str(n)+" with "+claim.get(n,"another part")+
                    ". Split the source geometry; do not animate the body or share a visual child.")
            require(n!=pv and h.under(n,pv),"unbound_pivot",
                    key+" mesh "+str(n)+" must be underneath its explicitly declared pivot marker.")
            m=h.mesh(n)
            require(kind=="fixed" or m not in body_meshes,"merged_or_duplicate_part",
                    key+" reuses fixed-body mesh "+str(m)+". Export this moving submesh on its own.")
            earlier=shared.setdefault(m,[])
            require(not earlier or all(old_kind==kind and (kind in ("wheel","caliper","fixed") or old_key==key)
                                      for old_kind,old_key in earlier),
                    "merged_or_duplicate_part","Mesh "+str(m)+" is shared by incompatible runtime roles: "+key+".")
            earlier.append((kind,key))
            claim[n]=key
            matrix=relative(n)
            out=tuple(tuple(matrix[i][j]-(point[i] if i<3 and j==3 else 0.)
                            for j in range(4)) for i in range(4))
            g.append({"node_index":n,"mesh_index":m,"apply_matrix_column_major":
                      [out[i][j] for j in range(4) for i in range(4)]})
        if kind in ("wheel","caliper"):
            neutral=number(p.get("neutral_suspension_m"),key+" neutral_suspension_m")
            require(0<=neutral<=travel_fp32,"invalid_neutral_suspension",
                    key+" neutral length would exceed the existing VICE binary32 suspension travel; "
                    "use the exact verified rest length (do not round it up).")
            if kind=="wheel":
                rolling[slot]=(point,neutral)
            else:
                calipers.append((slot,point,neutral))
            type_id=RENDER_PART
            value=[*point,SLOTS.index(slot),neutral,kind=="wheel"]
        elif kind=="fixed":
            type_id=RENDER_PART
            value=[*point,-1,0.,False]
        else:
            end=h.marker(index(p.get("shaft_tip_node"),h.nodes,key+" shaft_tip_node"),key+" shaft tip")
            require(end!=pv and h.under(end,pv),"missing_shaft_axis",
                    "Place a distinct empty shaft-tip node below the authored steering pivot.")
            tip=trans(relative(end))
            axis=tuple(v-u for u,v in zip(point,tip))
            d=math.hypot(*axis)
            require(d>POSITION_EPS and d<=5,"missing_shaft_axis",
                    "Steering pivot and shaft tip must be distinct, physically local markers; a coincident origin is not an axis.")
            k=number(p.get("signed_ratio"),key+" signed_ratio")
            lock=number(p.get("lock_radians"),key+" lock_radians")
            require(1<=abs(k)<=64 and 0<lock<=4*math.pi,"invalid_steering_ratio_or_lock",
                    "Provide a signed cabin/front ratio (abs 1..64) and an explicit lock (0..4π radians).")
            steering_pivot=point
            type_id=STEERING_COLUMN
            value=[*point,*(v/d for v in axis),k,lock]
        eid=str(uuid.uuid5(namespace,"VICE.vehicle.part/entity/"+key))
        mid=str(uuid.uuid5(namespace,"VICE.vehicle.part/mesh/"+key))
        emitted.append({"role":key,"relation_kind":RELATION,"carrier_entity":carrier,
                        "child_entity":eid,"mesh_resource":mid,"pivot_node":pv,"primitives_from":g,
                        "component":{"type":type_id,"version":1,
                                     "fields":[{"id":i+1,"value":v} for i,v in enumerate(value)]}})
    missing=set(SLOTS)-set(rolling)
    require(not missing,"missing_wheel_slots","Declare distinct rolling mesh/pivot roles for "+", ".join(sorted(missing))+".")
    if steering_pivot is not None:
        require(all(math.dist(steering_pivot,wheel_pivot)>POSITION_EPS for wheel_pivot,_ in rolling.values()),
                "cabin_pivot_matches_road_hub","The steering shaft has a road-wheel hub origin. Export its own cabin pivot.")
    for slot,pivot,neutral in calipers:
        wp,wn=rolling[slot]
        require(math.dist(wp,pivot)<=POSITION_EPS and abs(neutral-wn)<=POSITION_EPS,"caliper_pivot_mismatch",
                "The "+slot+" caliper must share the matching road-wheel hub and neutral length, but does not roll.")
    ids=[r[k] for r in emitted for k in ("child_entity","mesh_resource")]
    require(len(ids)==len(set(ids)) and carrier not in ids and not set(ids).intersection({RELATION,*SCHEMAS}),
            "stage_tag_collision","Generated child, mesh, carrier, or registry IDs overlap.")
    clearance=validate_stage(inventory,carrier,emitted)
    warnings=[]
    if "steering_column" not in seen:
        warnings.append({"code":"steering_left_static","detail":"No explicit separate steering-column role; cabin remains static."})
    buffers=asset.document.get("buffers",[])
    require(isinstance(buffers,list),"source_format","glTF buffers must be an array.")
    if asset.storage=="gltf" or any(isinstance(b,dict) and "uri" in b for b in buffers):
        warnings.append({"code":"external_buffers_not_read","detail":"Structural preflight only; verify referenced buffers in the bounded existing asset cooker."})
    used={r["component"]["type"] for r in emitted}
    return {"status":"preflight_only","source_sha256":asset.digest,"asset_namespace":str(namespace),
            "stage_inventory":clearance,"relation_schemas":{k:SCHEMAS[k] for k in sorted(used)},
            "asset_changes":False,"physics_changes":False,"shader_changes":False,"runtime_changes":False,
            "planned_parts":sorted(emitted,key=lambda row:row["role"]),"warnings":warnings}


def main(argv=None):
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("asset",type=Path)
    p.add_argument("author_map",type=Path)
    p.add_argument("--inventory",type=Path)
    a=p.parse_args(argv)
    try:
        asset=load_asset(a.asset)
        with a.author_map.open("rb") as file:
            author=decode_json(file.read(MAX_JSON+1),"VICE authoring sidecar")
        inventory=None
        if a.inventory:
            with a.inventory.open("rb") as file:
                inventory=decode_json(file.read(MAX_JSON+1),"destination inventory")
        print(json.dumps(preflight(asset,author,inventory),sort_keys=True,indent=2,allow_nan=False))
    except (PreflightError,OSError) as error:
        print(json.dumps({"status":"held","code":getattr(error,"code","cannot_read_input"),"detail":str(error)}),
              file=sys.stderr)
        return 2
    return 0


if __name__=="__main__":
    raise SystemExit(main())
