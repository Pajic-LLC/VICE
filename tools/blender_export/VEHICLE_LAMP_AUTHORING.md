# Author an original separated vehicle lamp rig

The ordinary [vehicle optics/staging path](VEHICLE_OPTICS.md) preserves the stock opaque reflector/housing and authored transmissive cover. The shared [runtime lamp v1](../../docs/architecture/vehicle-lamps.md) needs one **independent original emitter mesh/material plus a real spot** per lamp. This optional read-only preflight bridges these existing paths. It does not add geometry, alter an atlas, decide what color a light should be, write an existing World, install content or accept an unreviewed car.

## 1. Prove the original asset first

Work from the owner-supplied, legally usable original asset in a separate authoring copy. Do not try to reconstruct lamp surfaces from the flattened cooked body or a paint-atlas channel. Inspect the exact source hierarchy and primitives: preserve original body, cabin panes, reflector/housing and UVs. If a hood/body or optical cover contains the emitter geometry, split the exact original emitter from that source. Preserve its material/color and emissive mask, or author the missing independent emission deliberately before exporting; a base-color photograph, emissive-looking paint coat or component name is not evidence of a functional emitter. Each emitter must have an isolated single rigid triangle primitive and a distinct emissive material from cover/housing/body. All touched material users must be declared. Keep the original exterior intact and review the final fit from multiple viewpoints.

Export one complete **embedded GLB** in normalized VICE chassis meters (+Y up, +Z front). In the existing chassis hierarchy, give each independent emitter an empty `mount` marker and one emitter mesh beneath it. Create a separate `optical origin` empty beneath the mount and a separate `aim tip` empty below the optical origin along the optical beam axis. The actual light origin is the mount plus the authored axial offset. The marker must place it just beyond the physical shell; this cannot be proven from node names, bounding boxes, or a material. An off-axis origin cannot be represented in v1 and the tool holds. Dipped front beams must point forward and level/down; rear emitters rearward. Use the normal importer's rigid metre transforms; do not bake the vehicle's runtime orientation or collider scale into a mount.

## 2. Seal the source and destination metadata

Use the real source SHA-256, exact existing stage World SHA-256 and verified, unambiguous component/resource inventory. The metadata is **supplied evidence**, not live-world verification; someone applying the plan must compare it with the current decoded World before editing it. Derive `vehicle_carrier_ids` from actual typed dynamic vehicles and `configured_lamp_carrier_ids` from existing valid lamp state/mount bindings. Existing UUID ownership (including new generated IDs) is checked against the whole inventory. The reserved schema descriptors use World canonical `bool`, `integer`, `real`, `id` kind names in ordered `field:kind` strings. `isolated_emitter_materials` maps a GLB material index (decimal string) to the **original separate cooked ordinary material** resource ID and file SHA-256. Obtain these from the ordinary material cooker and retain its original shader, base, normal, ORM, emissive channels and source UVs; do not substitute the vehicle body material or retune its paint/coating.

The author profile is `vice.vehicle-lamps-authoring.v1`: exact source and destination digests, stable `asset_namespace` UUID, existing `carrier_entity` UUID, explicit numeric glTF `scene`, `chassis_node`, all preserved `body_mesh_nodes`, `optics` and `lamps`. `optics` contains `cabin` (array, possibly empty), `front` and `rear` (each an `assembly` and `cover`); each selection is `{ "node": <actual GLB node index>, "primitive": <actual GLB primitive index> }`. A cover must pass the normal two-sided positive glTF transmission validation, not share an opaque role, and use the normal source optical material path. No new blanket recolor is implied.

Each `lamps` row has these explicit fields; the profile must represent headlamp, tail/brake and reverse roles. There are no example beam values to copy into another car:

| Field | Author-supplied evidence |
|---|---|
| `id` | Stable lowercase slug unique to the lamp. |
| `role` | `headlamp`, `tail_brake`, or `reverse`. The current v1 rear mode combines running and braking; a different optical assembly requires a reviewed extended contract instead of pretending a separate dedicated brake surface is a tail lamp. |
| `emitter` | Exact separate `{node, primitive}`; only primitive 0 in its own unique mesh. |
| `mount_node`, `optical_origin_node`, `aim_tip_node` | Explicit empty marker node indices from the exact sealed GLB. |
| `light` | Explicit `linear_rgb` (three normalized source/author-tuned values), positive `intensity`, positive `range_m`, `half_angle_degrees` in 1..89. |
| `lit_emissive_intensity`, `brake_emissive_intensity`, `tail_fraction` | Original material's independent emission strengths (off is 0). Tail/brake brake strength must exceed lit; for head/reverse both strengths coincide. Fraction strictly between 0 and 1. |

`vice.vehicle-lamps-inventory.v1` requires `world_sha256`, `source_sha256`, `entity_ids`, `resource_ids`, `component_types`, `vehicle_carrier_ids`, `configured_lamp_carrier_ids`, `isolated_emitter_materials`. For a concrete complete generated profile and destination inventory, see the neutral fixture in `test_vehicle_lamp_preflight.py`.

```sh
python3 tools/blender_export/vehicle_lamp_preflight.py original.glb reviewed-lamps.json destination-inventory.json > lamp-plan.json
python3 -m unittest discover -s tools/blender_export -p test_vehicle_lamp_preflight.py
```

The CLI checks embedded GLB source bytes again after optical decoding; it outputs only JSON. Failure leaves the original car and stage untouched. Geometry, node transform and material classification are structural evidence; this does not inspect all position/index payloads or prove an artist selected the intended polygons. The normal cooker and actual native review remain mandatory.

## 3. Apply to a new staged content candidate, then package normally

Use the existing VICE mesh/material cooker with the planned exact source primitive and `apply_matrix_column_major` to retain the emitter vertices/normals/UVs in chassis axes about its mount. Keep the original housing and cover unchanged on the ordinary path; do not also bind the new emitter as a game-side moving render-child relation. Use the verified isolated cooked material as the template, clone to the planned separate UUIDs with only stable ID and emissive intensity changed, and verify the original decoded metadata/file digest and all texture/shader resource bindings. An off variant is non-emitting; lit and brake variants differ by the authored strength only. Never point the new render material IDs at the shared paint atlas. Register only the exact v1 schemas and generated resources after verifying all IDs and source/World digests against actual inputs. Add a false/false/false initial lamp-state row to the existing carrier; its physics stays unchanged. Place new nonphysical emitter entities from the actual existing carrier global pose and region, mount with the exact local identity rotation/scale, render mesh/off material and spot/mount payload from the plan. Runtime projection then follows the car. Existing lamp bindings require an explicit reviewed migration instead of duplicate registration.

After cooking, read back all staged World/resource references, each separate material variant's exact fields, actual source primitive/UV/transform and each original preserved optic. A new resource ID without actual cooked data is not a usable lamp. Use accepted resolved vehicle control state with the existing game SDK; do not make the actual brake signal depend on drag or parking force. Conduct day/night, head/tail/brake/reverse independence, road illumination, cabin visibility, two-car, moving/turning checks in the actual native scene under normal quality and light budget. No pin advancement or final authoring success claim until native validation.
