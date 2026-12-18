# Brickell lighting surfaces

The indexed PBR path reads two confidence values. A reconstructed diffuse sample uses the existing history ramp. A reflection uses the valid fraction in alpha, or zero when the current frame has no valid texture. For either lobe, let h denote that confidence and w denote the local probe blend. The intended contribution before the lobe response is

    h × hit + (1 − h) × AO × ((1 − w) × sky + w × normalizedLocal)

The shader retains the already evaluated hit. For specular it subtracts just the fallback part of the global response as the local contribution rises. This keeps ray visibility out of the resolved hit, applies sky intensity once and preserves the direct and indirect debug views. A probe at full weight used to remove all history, including confirmed hits. The change affects indexed materials using this shader and leaves the tracer, confidence ramp, history acceptance and probe selection intact.

## Opt-in V3 surfaces

The automotive fragment entry point uses the existing V3 samplers. Bind a linear coat texture in the emissive slot, with red for weight and green for perceptual roughness. Use zero emissive intensity. The base material still supplies pigment colour, normal, occlusion, roughness and metallic fraction. A dielectric lobe over the pigment attenuates the underlying response and samples a separate prefiltered mip. The layered specular debug view includes this attenuation. The paint and glass still rely on box-projected environment maps. They cannot reproduce arbitrary live objects or accurate transmission.

The skin fragment uses a 0.028 normal-incidence reflectance and an RGB wrapped cosine for diffuse direct light. Each channel uses max(cosine + wrap, 0) / (1 + wrap)² so its integral over the sphere is π. The specular lobe remains on the lit hemisphere. This approximates a softer colour transition. It does not transport light across geometry. Neither entry point changes the ordinary V3 material entry point.

## Validation

With tests enabled, build and run vice_runtime_gpu_pbr_batch_tests, vice_runtime_ray_ambient_occlusion_shader_tests and vice_runtime_ray_reflections_tests. These include source checks and a scalar check at 27 combinations of hit, probe and visibility weights. The scalar check alone cannot validate shader execution. Also compile the entry points and capture the application at identical poses. Compare wheel contact, dark paint, facades, skin and shadowed roads together. The Brickell game tools supply these poses in check.py.
