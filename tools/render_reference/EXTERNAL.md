# Independent asset validation

The external fixtures cook uncompressed static glTF 2.0 through the ordinary
VICE project builder. The native capture uses the gameplay renderer with the
standard Metal profile. Blender Cycles imports the original interchange file
and uses the fixture's camera and Radiance panorama. Both outputs retain
scene-linear data. For a matched display review use the metrics module's
common display transform.

```sh
VA=build/release/tools/vice_cli/vice
CAP=build/release/tools/render_reference/vice_render_reference
BLENDER=/Applications/Blender.app/Contents/MacOS/Blender
MODEL=/absolute/path/to/asset.glb
FIXTURE=/absolute/path/to/new-fixture

python tools/render_reference/external_assets.py "$MODEL" "$FIXTURE" exhibit
"$VA" project build "$FIXTURE/reference.viceproj" > "$FIXTURE/cook.json"
# Use runtime_manifest and runtime_content_root from cook.json.
mkdir "$FIXTURE"/{native,cycles}
"$CAP" "$MANIFEST" "$CONTENT" "$FIXTURE/native" 1920 1080 32 1 0 1 0
"$BLENDER" --background --factory-startup --python-exit-code 1 \
  --python tools/render_reference/external_cycles.py -- \
  "$MODEL" "$FIXTURE" "$FIXTURE/cycles/0.exr" 1920 1080 64
PYTHONPATH=tools/render_reference FIXTURE="$FIXTURE" python -c \
  'import json,os,pathlib,metrics; print(json.dumps(metrics.evaluate(pathlib.Path(os.environ["FIXTURE"]),1920,1080,1),indent=2))'
```

The admission record includes SHA-256 hashes, triangle counts, tangent-frame
diagnostics and known material losses. By default an unsupported material
binding prevents the project manifest from being emitted. Use
`--allow-lossy` to produce a diagnostic view with the recorded fallback.
Geometry is restricted to dense accessor streams, static triangles and a
single runtime UV and sampler configuration per material. Static nodes that
share a primitive and linear transform reuse one cooked mesh. Their positions
are kept on World entities. The receipt includes unique and placed triangle
counts. Different linear transforms are baked into separate resources to
preserve shear and mirrored winding. `EXT_mesh_gpu_instancing` still requires
support for its instance accessors. A common
`KHR_texture_transform` is applied to the staged UVs. A transformed normal
basis still requires verification. `--unit-scale` scales both render
inputs and is useful for samples authored at miniature dimensions.
`--geometry streamed` runs the virtual-geometry cooker on the same triangles.

Use `--pose pose.json` for a supplied position, rotation quaternion in xyzw
order and vertical `fov` in degrees. This adds the fixture's native camera
movement module. The comparison capture uses a held camera and exposure. A
separate gameplay replay can move laterally by holding A or D with the normal
gameplay exposure and postprocessing.

```sh
mkdir "$FIXTURE/gameplay"
"$CAP" "$MANIFEST" "$CONTENT" "$FIXTURE/gameplay" 1920 1080 32 144 0 1 0 \
  --gameplay input.txt 4
```

The script below is a static USD interchange control through Blender 4.5.
It validates dependencies in the composed stage and records the original
units, up-axis and source face count before converting the import to GLB.

```sh
"$BLENDER" --background --factory-startup --python-exit-code 1 \
  --python tools/render_reference/external_usd.py -- source.usdc intermediate.glb
```

Use the authored stage for reference review when assessing USD material
translation. The GLB comparison isolates renderer differences after this
conversion. Arbitrary USD shader graphs, skeletons, point instancers and
runtime USD composition require independent implementation and validation.

Run the Metal regression for the split-sum BRDF lookup with:

```sh
python tools/render_reference/validate_brdf_lut.py \
  --vice "$VA" --capture "$CAP" --output /absolute/path/to/new-endpoint-fixture
```
