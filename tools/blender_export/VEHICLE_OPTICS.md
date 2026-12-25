# Vehicle glass and lamp covers in the ordinary static import

Export the normal VICE Blender bundle. On the existing `vice_vehicle` scene authoring group, place an optional `optics` object. The normal export carries it in `scene.vice.json`, inside `scene.vice.vehicle`. Use the same stable `vice_vehicle_node` object tags as the wheel and steering setup, and the authored primitive ordinal within that mesh. No separate conversion command or name matching is involved.

```json
{
  "format": "vice.vehicle-optics.v1",
  "cabin": [{"node": "cabin_glazing", "primitive": 0}],
  "front": {"assembly": {"node": "headlamp_housing", "primitive": 0}},
  "rear": {
    "assembly": {"node": "rear_housing", "primitive": 0},
    "cover": {"node": "rear_cover", "primitive": 0}
  }
}
```

On declared two-sided sheets, the material pass uses the source glTF `doubleSided`, alpha mode/factor/base texel coverage, color, roughness and `KHR_materials_transmission` values and texture. A single runtime material serves front and back; it never substitutes geometry or tint based on the camera. Keep the existing material mapping for its stable ID, authored UV chart and Blender material alias; don't supply manual channels or tint overrides for this optical path. Use a supported embedded 8-bit PNG or JPEG and linear trilinear sampler; unknown volume/layered optical features are rejected rather than flattened.

A lamp's opaque housing or original lighting atlas remains its unchanged imported material. A cover must be a distinct authored transmissive primitive. A mixed glass/housing mesh or texture name does not establish a usable cover or an independently controllable emitter. Separately declared `emitters` are only optic-role candidates; mounting, signaling and game controls are not inferred or enabled here.

Use the same `stage_material.py`, `stage_meshes.py` and ordinary project cook already documented in the static pipeline. Keep pane and cover geometry under the declared chassis and author any required fixed vehicle render-child attachment in the existing vehicle role group. Ordinary untagged bundles continue through the legacy paths.

To power separated lamp elements and drive actual mounted spotlights through the renderer, see [shared runtime vehicle lamp bindings](../../docs/architecture/vehicle-lamps.md). Binding a bulb is separate from classifying its cover.
