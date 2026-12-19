# Author a reusable VICE vehicle visual binding

This is an optional authoring preflight, not a new glTF extension, a material
converter, physics setup, or a World editor. An ordinary glTF file remains
ordinary. The plan will not decide that an object is a wheel from its name,
an atlas colour, a node origin or an unspecified "extras" value.

## Model once, reuse the contract

1. Export glTF 2.0 or GLB with the carrier hierarchy in metres and the
   normalized **VICE** frame: +Y up, +Z front, negative X left for these slots.
   Use rigid node transforms; apply object scale and mirrored geometry before
   export. An imported root may be translated/rotated because the plan uses
   chassis-local pivots, not scene offsets or collider scale.
2. Use an empty transform at each road-wheel hub with the actual separate
   rigid mesh nodes underneath. Use the existing FL/FR/RL/RR labels as explicit
   data, not names. Distinct GLB node instances may share a wheel mesh. A
   caliper, if included, is its own rigid mesh group with the matching hub and
   neutral length; it steers with the hub but does not roll. Body meshes and
   unlisted meshes stay on the original body path.
3. For cabin steering, create an **empty at the shaft centre**, and another
   empty below it along the **positive rotation axis**. Explicitly select the
   rim/spokes/hub mesh nodes underneath the pivot. Leave the dash, trim and
   stationary column cover out. If those vertices share one mesh object,
   split it in the model and re-export; no automatic triangle selection.
   Supply a signed column/road steering ratio and a maximum absolute column
   angle in radians. Sign is chosen by the author viewing the shaft from the
   cabin. An unconfigured cabin stays static.
4. Create the separate **VICE author sidecar**. Indices below are illustrative,
   not magic numbers. The source digest seals the exported file's indices;
   **asset_namespace** is the stable, unique UUID for this vehicle's authoring
   identity. **carrier_entity** is the existing VICE World vehicle carrier,
   never a node index. **suspension_travel_m** is its previously authored
   physics travel. This tool does not rewrite the vehicle or collider.

~~~json
{
  "format": "vice.vehicle-authoring.v1",
  "source_sha256": "<sha256 of this exact .glb or .gltf>",
  "asset_namespace": "<stable author asset UUID>",
  "carrier_entity": "<existing World vehicle entity UUID>",
  "chassis_node": 0,
  "body_mesh_nodes": [1],
  "suspension_travel_m": 0.5,
  "parts": [
    {"kind":"wheel","slot":"FL","pivot_node":2,"mesh_nodes":[3],"neutral_suspension_m":0.3},
    {"kind":"wheel","slot":"FR","pivot_node":4,"mesh_nodes":[5],"neutral_suspension_m":0.3},
    {"kind":"wheel","slot":"RL","pivot_node":6,"mesh_nodes":[7],"neutral_suspension_m":0.3},
    {"kind":"wheel","slot":"RR","pivot_node":8,"mesh_nodes":[9],"neutral_suspension_m":0.3},
    {"kind":"steering_column","pivot_node":10,"mesh_nodes":[11,12],"shaft_tip_node":13,
     "signed_ratio":14.5,"lock_radians":7.5}
  ]
}
~~~

A scene field may select a non-default scene explicitly. Optional caliper rows
use the wheel slot, exact hub and exact neutral suspension length. A fixed
row uses a stable id string, a pivot, and separate mesh nodes; assigning a
fixed row does not make a material glass, transparent, tinted, or double-sided.

~~~sh
python3 tools/blender_export/vehicle_import_preflight.py car.glb car.vice-vehicle.json \
  --inventory destination-inventory.json > vehicle-plan.json
python3 -m unittest discover -s tools/blender_export -p test_vehicle_import_preflight.py
~~~

The read-only destination inventory is metadata for the exact staging revision:
**entity_ids**, **resource_ids**, **component_types** keyed by UUID with name,
version and ordered field_name:type strings, and optional
**vehicle_relation_semantics: "vice.vehicle_render_part"**. Without it, the
tool can emit a draft, but it explicitly marks destination tag collision
checks unverified. It will never overwrite occupied UUIDs or reassign a carrier.
Use the existing VICE namespace/registry contracts, not object names and not
author-supplied guesses of component IDs.

Each output row declares existing VICE render-child or steering-column typed
relation fields, immutable child and mesh IDs derived from the author UUID,
and a transform per selected source mesh. Apply **apply_matrix_column_major**
to put that mesh in **chassis axes about the declared pivot** during the
existing separate mesh cook. After baking, the runtime places the child at
its metric pivot and applies the intended wheel, caliper, column, or fixed-part
motion. The JSON is a plan, not a cooked mesh or an instruction to enable a
feature on an already-installed car.

This checks structural isolation, containment and transforms, not that the
artist selected the aesthetically right polygons. It neither opens nor
trusts external buffers and does not alter material channels, shader
selection, skinning, light controls, camera, radio, collider, suspension
travel, or wheel forces. Actual mesh data, authored position/axis, cooker
bindings, dependencies and native behavior still need normal asset QA.

References: [Khronos glTF 2.0 Nodes and Transformations](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#nodes-and-hierarchy)
and [glTF node schema](https://raw.githubusercontent.com/KhronosGroup/glTF/main/specification/2.0/schema/node.schema.json).
