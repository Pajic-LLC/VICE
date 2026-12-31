# ADR 0048: Solar contact hardening and deterministic cloud shadows

Status: Accepted

## Context

The open-world directional light uses four stable cascaded shadow maps. The receiver currently uses a fixed 3 by 3 filter in every cascade. This is inexpensive, but it cannot model the finite angular size of the Sun: a shadow remains the same width regardless of the separation between an occluder and its receiver.

The procedural planetary sky derives the Sun from the simulation clock. Ground lighting should use that same solar angular radius and cloud motion must be deterministic across replay, capture, and networked simulation.

## Decision

Keep the existing cascaded depth maps and add a quality-tiered contact-hardening filter in the GPU PBR receiver. Medium and higher tiers perform a blocker search, estimate blocker-to-receiver separation from orthographic cascade depth, and derive filter radius from the existing physical solar angular radius. The variable-size disk filter is capped in cascade texels to protect the M2 Pro path. Low keeps the existing fixed 3 by 3 filter.

The blocker search radius is at least the tier's maximum penumbra radius, so pixels in the outer penumbra still find their blockers. Search and filter radii are measured in real cascade texels, not the widened legacy PCF spacing, so the world-space penumbra for a given blocker distance is the same in every cascade. The shared 3 by 3 receiver-plane kernel, including its texel-center snapping, is unchanged and still serves the low tier and the other material paths.

Clouds come from an engine-level weather input, RuntimeCloudWeatherSettings, set through RuntimeSceneRenderer::set_cloud_weather. It holds coverage, density, altitude, feature size, wind speed and wind direction. The setter only stores CPU state. Each frame builds one cloud frame from that state and the WorldClock, and uploads it to the active ring slot after the slot wait. A later volumetric weather system is expected to drive the same struct, with this analytic field kept as the low-cost fallback.

Use one analytic two-dimensional cloud field in the procedural sky and the directional-light receiver. Sky rays intersect the cloud layer. Ground receivers sample that same field at the point where the sun ray crosses the cloud layer. Receivers are shaded in camera-relative space, so the ground path adds the camera global position before sampling. Sky and ground therefore read the same global field wherever the camera is. The field shares coverage, altitude, feature size and simulation-time wind offset. Its 32-cell periodic noise domain matches the advection wrap distance of 32 feature sizes, so the phase wrap is spatially continuous for any feature size.

Coverage shapes the density threshold. Coverage 0 places the threshold above the noise maximum, so the sky is fully clear. Coverage 1 places it below the noise minimum, so the layer is fully overcast. Cloud opacity is the weather density times the atmospheric density factor. Density 1 under full coverage gives near-total sun occlusion, and the sky opacity and the ground shadow use the same value. Authored panorama backgrounds do not synthesize an additional cloud layer.

Cloud advection is a pure function of the WorldClock tick count. Wall-clock time and frame delta are not inputs. Per-frame solar, shadow, and cloud constants are written to the active frame-buffered slot only after the scene renderer completes the submission using that slot. Setters continue to store CPU state only.

Both HLSL/D3D12 and Metal shader sources implement the same equations and parameter packing. The implementation adds no ray-tracing dependency and uses original VICE code.

## Quality tiers

- Low: existing fixed 3 by 3 directional PCF, no sky clouds and no cloud shadow sampling, so the low tier look is unchanged.
- Medium: four blocker taps, four variable-radius filter taps, sky clouds and cloud shadow sampling.
- High: eight blocker taps, twelve filter taps, larger bounded penumbrae, sky clouds and cloud sampling.
- Ultra: twelve blocker taps, sixteen filter taps, the largest bounded penumbrae, sky clouds and cloud sampling.

## Consequences

The filter softens shadows only when blocker/receiver separation is positive. The Sun's angular radius controls the penumbra growth, so contact regions remain sharp. The maximum radius prevents very distant blockers from turning a cascade into a broad wash.

Clouds are a procedural analytic layer, not a weather simulation or volumetric cloud renderer. Weather is an explicit input rather than a simulation. The visible layer and its ground attenuation remain phase-locked to the WorldClock. The cloud field adds no texture residency or resource lifetime.

Contact hardening and cloud shadows apply to the GPU PBR material path. The fallback and stock surface paths keep the shared 3 by 3 filter, and the planetary terrain pass has its own unshadowed lighting.

Medium is budgeted for roughly 0.5 to 1.0 ms extra at the dynamically scaled scene resolution on the M2 Pro class target. This is an estimate, not a measured qualification result. Native Metal and D3D12 GPU timing remains a release gate.

## Validation

Unit tests cover tier budgets, the blocker search covering the maximum penumbra, cascade-independent penumbra size, solar penumbra scaling, deterministic WorldClock advection and wrap, weather validation, clear and overcast coverage endpoints, near-total occlusion at coverage 1 and density 1, low tier cloud disabling, and sky and ground cloud alignment away from the origin. Shader validation and CI must pass for both backend source variants. A native M2 Pro 16 GB capture must confirm the medium GPU-time budget before promotion.

## Amendment: celestial noon shadow visibility

After the engine celestial sun and moon became the directional shadow casters for scenes without an authored directional light, cast shadows at clear Miami noon were still nearly invisible. Three engine causes are fixed together:

- The ray-traced directional shadow hook after the camera depth prepass looked up the shadow light in the authored light list. A zero-environment scene has no authored directional light there, so on ray-tracing-capable devices the hook found nothing. It now uses the runtime light list that includes the celestial sun or moon.
- The celestial directional light was appended after the authored lights, which are already capped at max_runtime_lights (8). With eight local lights the packed array overflowed and the shaders, which clamp the light count to 8, dropped the sun. The celestial light now takes slot 0, the authored list is trimmed to leave room for it, and both light packing loops clamp to max_runtime_lights. The shadow view is rebuilt from the same list, so the shadowed-light index stays correct (0 for the celestial light).
- The fallback surface shaders (HLSL and Metal) and the planetary terrain contact shadow used a fixed normalized depth bias of 0.0015, which is about 0.55 to 3.8 m of world depth across the cascade ranges and removed shadows of 1 to 2 m objects. They now use a world-space bias, depth_per_metre * max(0.015, 0.75 * texel_metres), derived from the cascade matrix, in the same form as the GPU PBR receiver-plane bias.
- The celestial surface sun intensity rises from 4.2 to 5.4 while atmosphere.sun_intensity stays 4.2, so clear noon moves toward a 5-6:1 lit:shadow ratio with bluish sky-lit shadows and the sky brightness does not change.

tests/runtime_celestial_shadow_tests.cpp renders a ground plane and a 1.6 m box at clear noon and checks that lit ground is at least 3:1 brighter than shadowed ground, that the shadow is bluer than the lit ground, and that the sun still lights and shadows the scene when eight point lights are present.
