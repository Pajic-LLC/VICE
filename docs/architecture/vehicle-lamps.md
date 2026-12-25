# Vehicle lamps

Use a separate emitter mesh and a real light. A texture can make a bulb look bright; it cannot illuminate the street. Keep the stock opaque reflector, transmissive lens and cabin glass on their ordinary import paths. A vehicle with only a baked photograph of a lamp needs asset work first. Do **not** recolor the entire cover or atlas. The [normal vehicle optics importer](../../tools/blender_export/VEHICLE_OPTICS.md) verifies isolated inputs; it does not invent any of these mount parameters.

## Author once per vehicle

For separately authored source GLB optics, use the optional [read-only source-to-mount preflight](../../tools/blender_export/VEHICLE_LAMP_AUTHORING.md). It requires explicit verified geometry, original material bindings, local mount/optical-origin/aim markers and an exact destination metadata inventory; it cannot recover lamp geometry from a flattened body atlas.

In the cooked World, attach the following typed schemas. UUIDs, names, version, field IDs and kinds are part of the contract.

```text
component 1db2ef12-eebf-42c9-b6b5-235e671b6cfb 1 "Vehicle lamp state" fields 3 1 bool "headlamps" 2 bool "reverse_gear" 3 bool "service_brake"
component ccf4f149-ba8b-4ea9-83fc-bd75fe219781 1 "Vehicle lamp mount" fields 8 1 id "carrier" 2 integer "role" 3 real "x" 4 real "y" 5 real "z" 6 id "lit_material" 7 id "brake_material" 8 real "tail_fraction"
```

- Add one **state** row to each actual dynamic vehicle carrier. A preview, player vehicle and traffic car can have different modes. The World saves those modes along with the existing brake state.
- For each isolated bulb/LED emit surface, author a **new nonphysical render entity** with a render mesh, explicit **off** render material (zero emission), its real spot or point light, and one **mount** row. Leave world-physics material, collision, camera and probe off the emitter. Do not also attach it as a moving game-side render child. The mount follows the car's final pose itself; lens and housing remain on their existing fixed child bindings.
- x/y/z are **chassis-local meters**, independent of collider scale. Mesh vertices are local to that mount; the emitter entity's authored rotation is its *local* orientation, and its scale is retained. VICE cars face **+Z**. Give headlights an explicit normalized forward and slightly down local spot axis, useful range, cone and optical-origin offset. The default spot axis is **−Z**. Place the optical origin just outside the car's solid shell so the car doesn't shadow its own beam. Choose values for the actual car; never derive placement from vertex color or a mesh name.
- **Role 1 (dipped headlight):** spot required; write the lit material ID to both material fields. **Role 2 (combined rear running/brake):** separate off, lit and braking variants; authored warm red local light at full brake intensity. With headlights on, running intensity is multiplied by authored `tail_fraction` (strictly 0..1); braking takes precedence even with headlights off. **Role 3 (reverse):** use the white reverse element, independent of braking, and put its lit ID in both fields. Supply a valid fraction for all roles; only role 2 uses it. Disabled authored light, unavailable supply or missing state never produces a powered emitter.
- Each material variant must be a **cooked resource in the package**, not just a UUID. Reuse the original base, normal, ORM and emissive mask/UVs of the independent emitter; change *emissive intensity*, not the whole car's base color. Missing World resources or an orphaned carrier do not leave a hot lamp behind at the spawn position.
- The renderer projects the mesh, its material, the optical origin, beam axis and residency from the same chassis pose before selecting lights for the frame. Existing eight-light budget and culling policy remain; this is not unlimited traffic lighting or a demonstrated GPU speed-up. Authored World transforms, source materials and old scenes are not rewritten.

## Game controls

On entry or restore, read the current car's modes with `context.read_vehicle_lamp_mode(carrier, headlamps, reverse_gear, service_brake)`. Submit changes via `context.set_vehicle_lamp_mode(carrier, headlamps, reverse_gear, service_brake)` on accepted driver or AI state changes. The helper needs no additional ABI marker and cannot create a lamp setup for an unconfigured car. Service braking is an explicit accepted driver/AI signal. Do **not** use solver braking force: that force can represent engine drag, an unoccupied car restraint, or the parking brake. Reverse is the actual selected drive mode, **never** a guess from negative throttle, signed speed or an unprocessed controller trigger. Local mappings belong to the consumer.

To avoid querying the schema on each frame, one driver can own a `VehicleLampDriver` helper. Apply accepted controls on the writable tick; an absent gear value retains the selected gear on coast. Release the previous carrier before a handoff and forget cached state when restoring a different checkpoint. A missing capability does not create an emitter or component.

See the [playable neutral lamp bench](../../examples/vehicle-lamp-test/README.md) for a portable World source generator and a keyboard-driven game module.

## Acceptance

Exercise headlights off/on, tail versus brake with headlights off and on, reverse independent of braking, a turning/moving vehicle, and two independently driven cars. Compare day and night at the same camera and exposure: lens/reflector detail in both, a forward headlight pool on the road/wall, a lit element instead of a red sheet, normal interior visibility and no light left behind on the street. Run the packaged game against its stated engine SHA before advancing its pin. An engine test is not the final visual or performance gate on Metal or D3D12.
