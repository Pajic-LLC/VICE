"""Automatic VICE vehicle staging for the normal static Blender bundle entrypoint."""
import copy
import re
from pathlib import Path
import uuid

import numpy as np

from vehicle_import_preflight import Asset, FORMAT, PreflightError, preflight, require, validate_stage

TAGGED_FORMAT="vice.vehicle-authoring.tagged.v1"
BUDGET=128*1024*1024
MAX_CHILDREN=256


def vehicle_plan(profile,doc,sealed_digest,normal_namespace):
    require(isinstance(profile,dict) and profile.get("format")==TAGGED_FORMAT,"bad_vehicle_author_settings",
            "For an automatic VICE vehicle import, set scene vice_vehicle to a tagged v1 author group.")
    tags={}
    def tag_string(text,label):
        require(isinstance(text,str) and re.fullmatch("[A-Za-z0-9_-]{1,64}",text) is not None,
                "missing_explicit_vehicle_tag",label+" must refer to a stable authored vice_vehicle_node property, not a name or guessed index.")
        return text
    nodes=doc.get("nodes",[])
    require(isinstance(nodes,list),"bad_vehicle_author_settings","GLB does not contain a valid node array.")
    for i,node in enumerate(nodes):
        extras=node.get("extras",{}) if isinstance(node,dict) else {}
        if not isinstance(extras,dict) or "vice_vehicle_node" not in extras:
            continue
        tag=tag_string(extras["vice_vehicle_node"],"node "+str(i))
        require(tag not in tags,"duplicate_vehicle_source_tag","Author tag "+tag+" appears on multiple exported nodes.")
        tags[tag]=i
    def resolve(tag,label):
        name=tag_string(tag,label)
        require(name in tags,"missing_explicit_vehicle_tag",
                label+" references "+name+"; set that vice_vehicle_node custom property on the required object and export it.")
        return tags[name]
    author=copy.deepcopy(profile)
    author["format"]=FORMAT
    # The normal VICE bundle has already verified the GLB content digest. Do
    # not ask an artist to predict the post-export file hash or node indices.
    require(author.get("source_sha256",sealed_digest)==sealed_digest,"stale_author_map",
            "Explicit vehicle source hash is stale; re-export and check the authored role tags.")
    author["source_sha256"]=sealed_digest
    require(author.get("asset_namespace",str(normal_namespace))==str(normal_namespace),"conflicting_asset_namespace",
            "Use the same stable namespace as the normal static-mesh staging command.")
    author["asset_namespace"]=str(normal_namespace)
    author["chassis_node"]=resolve(author.get("chassis_node"),"chassis_node")
    body=author.get("body_mesh_nodes")
    require(isinstance(body,list),"missing_separate_mesh","List fixed body mesh tags under body_mesh_nodes.")
    author["body_mesh_nodes"]=[resolve(n,"body_mesh_nodes") for n in body]
    parts=author.get("parts")
    require(isinstance(parts,list) and all(isinstance(p,dict) for p in parts),"missing_roles","Supply an array of authored vehicle part objects.")
    for part in parts:
        label=str(part.get("kind","part"))
        part["pivot_node"]=resolve(part.get("pivot_node"),label+" pivot_node")
        group=part.get("mesh_nodes")
        require(isinstance(group,list),"missing_separate_mesh",label+" must name its separate mesh objects.")
        part["mesh_nodes"]=[resolve(x,label+" mesh") for x in group]
        if label=="steering_column":
            part["shaft_tip_node"]=resolve(part.get("shaft_tip_node"),label+" shaft_tip_node")
    inventory=author.pop("destination_inventory",None)
    plan=preflight(Asset(doc,sealed_digest,"glb"),author,inventory)
    required={member["mesh_index"] for row in plan["planned_parts"] for member in row["primitives_from"]}
    return plan,inventory,required


def stage_vehicle(plan,inventory,captured,folder,write_parts):
    placements=[]
    claimed=set()
    stage_paths=[]
    for role in plan["planned_parts"]:
        for member_i,member in enumerate(role["primitives_from"]):
            claimed.add(member["node_index"])
            matrix=np.asarray(member["apply_matrix_column_major"],dtype=np.float64).reshape(4,4,order="F")
            for part_i,(data,faces,material) in enumerate(captured[member["mesh_index"]]):
                prepared=data.copy()
                prepared[:,0:3]=data[:,0:3]@matrix[0:3,0:3].T+matrix[0:3,3]
                prepared[:,6:9]=data[:,6:9]@matrix[0:3,0:3].T
                require(np.isfinite(prepared).all(),"bad_vehicle_bake","Vehicle pivot bake produced invalid native vertex data.")
                label=f"member/{member_i}/primitive/{part_i}"
                source=uuid.uuid5(uuid.UUID(role["mesh_resource"]),label)
                # All these runtime objects are rigid moving children, even a
                # fixed pane riding on the chassis. Leave static geometry mode untouched.
                chunks=write_parts(folder,source,prepared,faces,"dense")
                for j,chunk in enumerate(chunks):
                    entity=str(uuid.uuid5(uuid.UUID(role["child_entity"]),label+f"/chunk/{j}"))
                    require(len(placements)<MAX_CHILDREN,"vehicle_child_budget",
                            "This vehicle exceeds the native render-child limit. Merge same-material submeshes appropriately.")
                    row={"role":role["role"],"carrier_entity":role["carrier_entity"],
                         "child_entity":entity,"mesh_resource":chunk["id"],"material_resource":material,
                         "relation_kind":role["relation_kind"],"components":[role["component"]],
                         "source_node":member["node_index"],"source_primitive":part_i}
                    placements.append(row)
                    stage_paths.append("meshes/"+chunk["id"]+".vmesh")
    expanded_ids=[row[k] for row in placements for k in ("child_entity","mesh_resource")]
    require(len(set(expanded_ids))==len(expanded_ids),"stage_tag_collision","Vehicle source chunks generated overlapping UUIDs.")
    clearance=validate_stage(inventory,placements[0]["carrier_entity"],placements)
    schema_ids={row["components"][0]["type"] for row in placements}
    return {"schema":"vice.blender.vehicle-bindings","version":1,"source_sha256":plan["source_sha256"],
            "relation_schemas":{k:v for k,v in plan["relation_schemas"].items() if k in schema_ids},
            "claims_static_nodes":sorted(claimed),"placements":placements,"native_mesh_sources":stage_paths,
            "destination_inventory":clearance,"warnings":plan["warnings"],
            "world_attachment_applied":False}


def admit_vehicle_files(scratch,dest,report):
    # Do not overwrite a different tagged runtime resource under an occupied
    # mesh ID; exact re-staging of the same source bytes remains idempotent.
    require(not (dest/"meshes").is_symlink(),"stage_tag_collision",
            "The vehicle mesh destination is a symbolic link; use the intended ordinary asset directory.")
    import hashlib
    def digest(p):
        with p.open("rb") as file:
            return hashlib.file_digest(file,"sha256").hexdigest()
    for rel in report["native_mesh_sources"]:
        p=dest/Path(rel)
        if not p.exists() and not p.is_symlink():
            continue
        require(p.is_file() and not p.is_symlink() and digest(p)==digest(scratch/rel),
                "stage_tag_collision","Staged vehicle mesh "+p.name+" collides with existing data; preserve the prior asset.")
