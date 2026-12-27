# VICE Blender production export

Use the Blender 4.5 LTS background exporter with the saved production scene. Match viewport and render subdivision and modifier visibility first. Use an output directory outside the asset tree.

```sh
blender -b --factory-startup scene.blend --python-exit-code 1 \
  --python tools/blender_export/export.py -- --output build/scene
python tools/blender_export/package_audit.py build/scene --require-triangle-parity
```

The package contains uncompressed glTF 2.0 interchange and a versioned `scene.vice.json` sidecar. The sidecar records evaluated mesh inventories and placements, hierarchy, material assignments, the source hash, color management, cameras, lights, world inputs and shader graph wiring. `originals/` holds content-addressed source bytes with resolution, color space and alpha metadata. The optional `bakes/` hold explicitly requested Cycles channel maps. Asset paths and hashes are relative to the package. Keep the Blender source as the reference for graph behavior. `--fail-on-warning` rejects publication when any known translation needs attention.

The glTF payload carries supported modifiers, evaluated Geometry Nodes meshes, instances, normals, UVs, tangents, cameras, punctual lights, skins and animation. The evaluated inventory is sampled at the scene frame. Check triangle and per-material assignment parity for each production asset. The engine's current rig importer has independent limits on skinning, animation and materials. Keep animated glTF assets on the rig path and validate each against those limits.

## Authoring material channels

Blender material, object, world and scene custom properties whose names start with `vice_` appear in the respective `vice` object without the prefix. For example, author `vice_surface` as `water` and `vice_water_parameters` as a group containing `ior`, `absorption` and `depth_m`. These fields retain art intent for review and project adapters. The native water fragment still has a fixed IOR and uses vertex red for depth. A world shader, arbitrary layered BSDF, volume, displacement or special light shape requires an explicit approximation or a separate renderer implementation. Treat warnings as work items for the named owner or material.

Pass `--bakes bakes.json` for procedural inputs on an authored mesh and UV chart. Each target mesh must use exactly the named material and have a non-overlapping UV layout appropriate for the entire material. Shared consumers must use the same layout. Bake at the desired runtime resolution and leave enough margin for mip filtering.

```json
[
  {"object": "Leaf card", "material": "Leaf", "channel": "Roughness", "uv": "UVMap", "size": 2048}
]
```

The baker supports Base Color, Roughness, Metallic, Alpha, Emission Color, Transmission Weight, Ambient Occlusion and tangent Normal. Ambient Occlusion accepts an optional surface-distance parameter. A request can name the source shader `node` for emission bakes. Bakes and original files stay alongside glTF so an interchange reader can use the standard material subset while a VICE adapter chooses the explicit material mapping.

## Stage and cook static assets

Install NumPy and Pillow in the staging Python environment. Supply a JSON mapping keyed by Blender material name. This example binds original color and alpha and a procedural roughness bake. The runtime mapping selects UV0 and applies the existing thin-leaf lighting model with derivative-smoothed cutout coverage. The alpha-coverage mip cook uses the same 0.5 threshold.

```json
{
  "Leaf": {
    "id": "82b55f02-1147-4c6e-887a-2922846e7417",
    "surface": "masked_foliage",
    "uv": "UVMap",
    "texcoord": 0,
    "channels": {
      "base_color": {"image": "Leaf color.png"},
      "alpha": {"image": "Leaf color.png", "component": "A"},
      "roughness": {"bake": "Roughness"}
    }
  }
}
```

```sh
python tools/blender_export/stage_material.py build/scene project/assets material-map.json
python tools/blender_export/stage_meshes.py build/scene project/assets material-map.json \
  --namespace ffd00e2f-b935-4c05-b7b1-663260c21b85 --bindings build/static-bindings.json
vice project build project/example.viceproj
python tools/blender_export/cooked_audit.py --assets project/assets \
  --cooked path/to/content/project-id --world project/assets/worlds/example.vworld \
  --report build/cooked-fidelity.json
```

For tagged vehicle bundles, the same material step reads [authored optics and lamp covers](VEHICLE_OPTICS.md).

The static bindings report retains the glTF node hierarchy and associates each primitive with its VICE material ID and its cookable triangle chunks. Use that report when placing resources in a VICE World. Use one UV set per native primitive. Other UVs and authored tangents remain in the GLB. VICE computes a tangent frame from the selected UV winding. The material stager converts Blender normal green to that convention. Set `normal_y` to `vice` for prepared runtime maps. Original texture bytes remain in the package. Runtime texture outputs use RGBA8 or RGB8. Combined maps must already share a resolution and UV layout.

Available material surfaces are `opaque`, `skin`, `blend`, `architectural_glass`, `thin_foliage`, `opaque_thin_foliage`, `masked_foliage`, `masked_hair_cards` and `water`. Architectural glass uses the blended pass and prefiltered reflection probes. Author a closed pane with outward-facing normals. Plain untextured architectural glass defaults to zero absorption, not zero Fresnel reflection. Set a small base alpha for tinted extinction. Explicit base factors and bound color or alpha textures keep their authored absorption. Alpha-masked foliage still uses translucent compositing with opaque scene depth, coverage-aware mips and two-sided shading. Alpha-aware shadow, motion and ray visibility need a separate renderer path. Use `opaque_thin_foliage` only for fully covered modeled leaf geometry: it authors V6 indexed opaque material with diffuse thin-sheet transmission, requires explicit linear `optical_thickness`, and disallows alpha or metallic inputs. Keep stems/bark ordinary opaque. Existing masked and thin blended modes are not silently converted. Use `--geometry streamed` for static assets subject to a matched full-geometry comparison.

## Automatic tagged vehicle visuals on the normal static path

Keep the standard export, material stage, mesh stage and project build
commands above. No additional vehicle CLI is required. A tagged asset uses:

- The existing Blender scene custom property **vice_vehicle**, exported to
  scene.vice.vehicle in scene.vice.json.
- Unique **vice_vehicle_node** custom properties on the exact author-selected
  objects. The normal Blender exporter already carries these application
  properties through the standard glTF node extras field. Object names,
  display labels and untagged nodes never assign a role.

The authored group has format **vice.vehicle-authoring.tagged.v1** and uses
the fields in [Vehicle authoring](VEHICLE_AUTHORING.md), with stable string
tags instead of numeric glTF indices for **chassis_node**, **body_mesh_nodes**,
each **pivot_node**, **mesh_nodes**, and the optional **shaft_tip_node**.
The normal staging namespace flag supplies the UUID namespace, the bundle's
existing verified GLB entry seals the source, and the group identifies the
existing World carrier UUID. Place an optional **destination_inventory**
inside the group to verify World target entity/resource/registry clearance.
These identifiers come from author/deployment metadata, not an assumed
vehicle role or a filename.

The ordinary mesh stage now automatically resolves these explicit tags, bakes
each linked primitive around its authored pivot, and adds its native dense
mesh resources and typed vehicle placements to the usual bindings report.
Independent material primitives keep their original material mapping.
Claimed geometry is marked as delegated in the report to avoid a static
duplicate; fixed body and unrelated meshes keep their existing path. The
optional optics subfield is independent of mesh/authority validation. Without
the group, existing normal and strict output remains unchanged.

This generic stage writes mesh sources and the normal placement report; it
does not directly overwrite an existing World, alter vehicle dynamics,
choose optics, or rewrite the authored model. The existing project authoring
surface must place these typed rows under the declared carrier and verify the
destination IDs before build. A failed tagged admission never publishes a
partial set of meshes. A split mesh and actual authored pivot/shaft are
required for cabin steering. Merged or mislabeled sources are held with a
part-specific diagnostic rather than guessed.

### Opt-in skin swatches

Select `"surface": "skin"` in a VICE material mapping for opaque, dielectric skin. This uses the renderer’s skin-specific red/green/blue wrapped direct diffuse lobe and its 0.028 normal-incidence dielectric reflectance. Supply authored base color in sRGB, roughness/normal data in linear, with metallic zero and opaque alpha. No material is classified by its name or color. The default remains ordinary opaque PBR. This is an opaque per-draw approximation, not thickness-based subsurface transport, a strand hair BSDF, or support for skin-specific skeletal materials. The weighted rig intake's derivative normal-approximation mode has its own explicit admission checks. The separate rig importer has an explicit bounded opaque metallic/roughness PBR intake; see [weighted skeletal presentation](../../docs/architecture/weighted-skeletal-presentation.md).

To check the staged skin and ordinary surfaces with identical inputs on macOS, run `python tools/render_reference/skin_mapping_gate.py --tools <native-build>/tools --out <new-scratch-directory>` with NumPy and Pillow installed.

## Repeatable regression

Run the synthetic fixture with a built VICE CLI and shader tools. Make Pillow importable in Blender's Python 3.11 environment. The fixture builds a source scene with modifiers, Geometry Nodes, instances, custom material data and a procedural bake, exports it, stages it, then verifies the actual outputs of `vice project build`.

```sh
PYTHONPATH="$PILLOW_DIR" blender -b --factory-startup --python-use-system-env --python-exit-code 1 \
  --python tools/blender_export/regression.py -- --vice /path/to/vice
```

For matched native captures, run `compare_frames.py dense.ppm optimized.ppm
--settings tolerances.json --report comparison.json`. The settings object
contains `regions` keyed by name with pixel bounds `[x0,y0,x1,y1]`, and
`limits` keyed by `frame` or region name. Each limit is normalized to
0–1. Available metrics are `mae`, `p95_pixel`, `max_pixel`, and
`fraction_over_5_levels`. Repeat at the same sample indices on a held
camera and on the same scripted camera path.

## Admission for new static production assets

Stage an isolated dry run before integrating a model into a World. Supply the
asset's source hash and license with the project material mapping. Pass
`--strict-geometry` to `stage_meshes.py` to reject zero-area geometry, zero
normals, collapsed normal-map UVs, absent tangent evidence and differences
between authored and runtime tangent frames. The report includes per-primitive
diagnostics when staging legacy content without the strict flag. Blender 4.5
retains the positive-V bitangent sign in its exported tangents, so the audit
converts that sign for its 1−V interchange UVs before measuring the difference.

Approve the cooked asset in the native renderer next to its offline reference
with the same lens, light, texture color spaces and exposure. Use motion to
review alpha edges, normal-map seams and texture minification. An asset that
uses several UV charts, layered material graphs or animated deformation may
need a different intake path. Static geometry admission does not supply those
features.

### Static masked hair cards

Use an explicit `"surface": "masked_hair_cards"` material mapping on an authored static mesh, with `"uv"` set to the baking chart and `"texcoord"` selecting the same glTF chart (default 0). Align +U along the strands. The renderer derives direction from positions and that UV chart, not from the archived glTF tangent attribute. Collapsed charts are not accepted by static staging.

Explicitly bind linear `"alpha"` (a grayscale map or the A component of a color texture), with texels both below and above the fixed 0.5 coverage threshold. Keep the fourth component of `"base_factor"` at 1 and metallic at zero. The cooker preserves mask coverage through mips; the renderer uses the existing blended coverage and alpha-tested directional cascades without borrowing foliage transmission.

This supports two-sided **static cards** with directional direct-light highlights, not a strand or groom importer. IBL is isotropic. Hair does not supply alpha-aware ray or point-light shadows, its own depth/motion vectors, or a rigged-character workflow. Check a moving neutral preview before using an authored material.
