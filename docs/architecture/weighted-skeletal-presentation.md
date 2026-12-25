# Weighted skeletal presentation

VICE imports a bounded glTF 2.0 skeletal profile into version 2 rig assets. This extends the existing AnimationPlayer/RigPart contracts, so games control clip, clock, rate and play/loop flags through the same size-checked game module API. There is no new game-specific character type or ABI requirement.

Import with `vice rig import SOURCE OUTPUT RIG_UUID ROOT_UUID`, attach the generated binding source to the project World and register the rig/mesh assets. The importer accepts embedded glTF/GLB, up to eight normalized joint influences, inverse-bind matrices and LINEAR/STEP/CUBICSPLINE clips. The default material profile uses opaque vertex/base colors. Unsupported transforms, morph targets, excess influences and unsupported material features fail explicitly. Existing rigid assets continue to work unchanged.

### Opt-in opaque textured PBR for rigged models

```sh
vice rig import SOURCE OUTPUT RIG_UUID ROOT_UUID --textured-pbr [--derive-normal-tangents]
```

The flag stages glTF metallic/roughness PBR materials alongside the exact dense mesh and v2 rig. It emits `materials/*.vmat`, `textures/*.vtex` and decoded original RGB PPM maps (plus the same engine V3 forward shader under `shaders/`). Keep their relative directories when registering these files under your project's asset root. Merge the generated explicit material/mesh references from `bindings.vworld`; never overwrite an existing World. The normal VICE project cooker owns the material, shader and texture compilation. The texture assets are not embedded in the rig or the save.

- Opaque base color and emissive use sRGB source maps; metallic/roughness scalars, ORM and normal maps use linear values. Opaque alpha is deliberately ignored, as defined by glTF. Vertex RGB, UV0, and skin topology remain independent. The base factor is applied only through the material, not multiplied into vertex colors a second time.
- Images must be embedded 8-bit PNG (buffer view or strict base64 PNG data URI); no external reads. Maps use one untransformed UV0 and the same linear/trilinear sampler with repeat/clamp/mirror. Occlusion and metallic/roughness images must agree in dimensions when both present; pack occlusion strength into linear R to nearest 8-bit. The decoded input and staged output each have a 16 Mi-pixel cap; individual images at most 4096x4096 and 16 MiB encoded.
- A normal map keeps its authored RGB and glTF scale (0–16). With an authored TANGENT stream, its unit tangent and handedness must agree with the existing derivative frame at every bind triangle corner. When tangents are absent, `--derive-normal-tangents` explicitly admits the engine's derivative-frame approximation only after verifying nondegenerate UV/geometry and usable projected tangent/bitangent directions. It is not a drop-in MikkTSpace guarantee for smooth or deformed seams; no automatic green-channel flip or invented source tangent is used. A declared but incompatible tangent always fails, even with the opt-in.
- Each imported mesh node must have one explicitly authored material across all its primitives; the implicit glTF default material is not supported in this opt-in. Distinct materials must be authored as distinct rig mesh nodes. It does not infer material roles from names or silently split a skin. This profile does not yet support double-sided or transparent materials, extra UV charts for sampled input, nearest or explicitly non-mipmap filters, texture transforms, any declared glTF extensions (including optional ones), GPU instancing, morph targets, nonuniform transforms, strand/groom hair or GPU skinning. Unsupported declared input fails atomically, leaving no destination.

This uses the existing CPU-deformed position/normal stream and existing opaque V3 forward material; UV, color and indices remain the exact bind topology. No game module or cooked rig ABI changed. `vice_rig_pbr_import_tests` exercises original generated geometry and images, normal material/texture/mesh cook/decode, explicit World resource binding and moving CPU skinning with unchanged UV/color. Native color/lighting, normal-map appearance across animated seams and asset-specific appearance still require separately scoped native captures before claiming photorealistic characters or fur.

`examples/skinning-playground/presentation.viceproj` demonstrates one weighted eleven-joint mesh with idle/walk/ride clips, physical character and vehicle interaction, spatial audio, rules and checkpoint continuation. Its neutral mannequin and district are validation geometry. Reproduce the source with `scripts/create_skinning_example.py`; run the integration gate with `scripts/validate_skinning_workflow.py --vice PATH --run-runtime`.

World owns stable identities and playback intent. Renderer and Editor derive posed vertices, current/previous streams, deformed bounds and temporary resource aliases from that state. Save/restore and Play reset reconstruct the pose instead of persisting a GPU cache. Shared bind assets are never mutated. World root motion comes from simulation/gameplay; this slice does not extract animation root motion.

Runtime entity inspection includes `animation_state` skin counts and `skin_render` cache decisions, sample time, geometry fingerprints and upload confirmation. The Editor renders the same weighted pose and picks using displayed bounds. Color, depth, shadows, motion and ray geometry use the same deformed mesh. Motion has a previous-position stream; bind-pose meshlets and simplified geometry are excluded until animation-aware equivalents exist.

CPU deformation reuses the palette's inverse-transpose basis for vertices with
an exact unit weight on one joint. Blended vertices evaluate the inverse transpose
of the blended matrix. The renderer tracks bind topology, current vertices and
previous vertices independently so a pose change only uploads the affected streams.

CPU linear blend skinning is the current reference and live implementation. Full regions sample normally, reduced regions at 15 Hz, static palettes reuse geometry, and inactive/nonresident caches are evicted. CPU throughput, memory and upload costs must be profiled before population scaling. This is the first weighted foundation; blending, IK, retargeting and GPU skinning remain future work. See [ADR 0032](../adr/0032-weighted-skeletal-presentation.md) for contracts, limits, alternatives and persistence semantics.
