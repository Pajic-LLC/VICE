# VICE Visual Fidelity Program

Evaluate the engine with rendered images and controlled lighting tests. The program can use scenes from any consumer without depending on that project's gameplay or release milestones.

## Reference scenes

Run the [VICE Rendering Reference and Validation Suite](../../tools/render_reference/README.md)
to compare nine reusable fixtures against Cycles and gate native HDR, shadow,
material and temporal regressions. The runner also executes the analytic
lighting checks below.

Use simple fixtures with known geometry and radiance to test individual equations. Use a held camera in a real scene to expose lighting and material interactions. Archive the scene revision, engine revision, camera and frustum, lights, material inputs, rendering resolution, GPU, and relevant settings.

For an offline comparison, transfer mesh instances, camera, lights, texture color spaces, and material parameters from the same authored scene. Record shading and light models that differ across renderers. Preserve linear HDR buffers and show comparisons under a common display transform. Offline output provides an independent lighting reference. It can also reveal coarse geometry, repeated textures, and incoherent material choices shared by both renders.

## First priorities

| Area | Evidence to collect |
| --- | --- |
| Light transport and BRDF | Known linear radiance values for direct lighting, diffuse sky, reconstructed hits, emissive hits, and normal-incidence and grazing specular. Compare contact and indirect lighting against a path tracer. |
| Shadows and image reconstruction | Raw and resolved shadow edges, shadow detail at contact, and native HDR and display frames during startup, a stationary hold, and motion. Look for noise, blur, ghosting, and exposure drift. |
| HDR and atmosphere | Tone mapping and texture color-space checks, sky and sun agreement, and foreground-to-background contrast at fixed exposure. |
| Materials and vegetation | Near and distant crops of the same geometry and authored assets. Inspect roughness and normal response, leaf transmission, alpha coverage, LOD transitions, and movement. |
| Performance | Steady-state Release frame times and GPU pass timings with the visual configuration recorded. Compare image output when optimizing and report temporal or resolution changes explicitly. |

The first consumer reference is Hialeah's Redland nursery spawn. Blender Cycles imports the generated scene and saves diffuse and glossy lighting components. The first VICE change uses known RGB values at a non-unity sky intensity to check ray misses and preserves scene-linear radiance at reconstructed hits.

Additional work covers volumetrics and atmospheric scattering, screen and ray reflection reconstruction, glass and transparency, geometry and texture streaming, decals, and terrain blending. Each should be reviewed in a focused scene where its contribution is visible.

## Production Blender assets

Use the [VICE Blender production exporter](../../tools/blender_export/README.md)
to archive original textures and record unsupported shader inputs alongside
glTF interchange. Run the asset regression through the same project cook used
in production. At the render stage, keep the World, camera, exposure, texture
mips and shader mapping fixed when comparing dense and streamed geometry.
Record shadow, indirect, reflection and sky contributions independently when
a shared color difference makes the source ambiguous.

## Native lighting inspection

Use `RuntimeSceneRenderer::set_lighting_view` for a raw HDR inspection frame.
Capture the scene-color attachment before TAA, bloom and tonemapping. Warm
temporal passes with beauty frames before each inspection and restart history
before continuing ordinary rendering. The normal view stores signed VICE
world-space vectors. Roughness, metallic and material AO occupy R, G and B.
Transparent foliage uses its display coverage when compositing the inspection
views. Water reports the surface normal, medium color, and its reflection or
scattering term when those views apply.

Capture base color, normal, roughness and metallic, direct diffuse, direct
specular, directional visibility, diffuse GI, diffuse environment fallback,
ambient occlusion, and indirect specular. Diffuse GI includes sky misses
when the ray result is valid. The environment view records the diffuse
fallback contribution in this case, so the two views can be interpreted
alongside one another. Capture beauty separately as raw linear HDR and as
the presented, tonemapped frame.

Use `python scripts/validate_dielectric_transport.py --create <new-folder>`
for a flat water plane under a unit radiance environment. Use
`--create-direct <new-folder>` for a dielectric plane under a calibrated
directional light. Build the generated `water.viceproj`, capture the
water specular-environment view or the direct diffuse and specular views,
then pass the captured RGBA16F buffer to `--check` with the corresponding
`--view`. The checker compares the center sample with the analytic result.

Masked foliage materials cast directional cascaded shadows at the same
0.5 alpha cutoff as their coverage-preserving mip definition. Scenes using
this shader use cascades for directional visibility so cutout casters can be
represented. The opaque ray scene, point-shadow casters and motion vectors
retain their current coverage contracts. Water uses exact dielectric Fresnel
with prefiltered environment radiance and applies Beer attenuation to the
transmitted component. Its reflection sources are local probes and the
global fallback. The opaque reflection buffer represents different primary
surfaces from the transparent water surface.
