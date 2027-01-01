# ADR 0049: Layered weather and volumetric cloud transport

Status: Proposed

## Context

ADR 0048 introduced a deterministic analytic cloud field that is shared by the sky and ground cloud shadows. The analytic field remains a useful low-cost path, but a weather system needs layered cloud types, vertical structure, precipitation, haze, physically motivated light transport, and a predictable quality budget. It must run on the M2 Pro class without hardware ray tracing while allowing higher-end tiers to spend more work.

Weather is also simulation state. Replays, deterministic tests, and game-controlled weather must not depend on wall-clock time or an engine-owned network connection.

## Decision

The engine exposes a plain RuntimeWeatherState with five typed cloud layers: stratus, stratocumulus, cumulus, cumulonimbus, and cirrus. Each layer carries coverage, density, base and top altitude, feature scale, and a wind vector. The state also carries precipitation rate and turbidity. Games and external adapters supply this value directly.

RuntimeWeatherTransition stores its endpoints, start tick, and duration. The renderer evaluates smoothstep interpolation from WorldClock ticks. No weather system code reads wall-clock time or accesses a network. Presets cover clear, partly cloudy, overcast, storm, and doomsday conditions.

Low quality retains the analytic cloud field from ADR 0048 and does not dispatch a volume raymarch. Medium uses quarter-linear-resolution tracing with short view and light marches, temporal reuse, and depth-aware reconstruction. High uses half-linear-resolution tracing with a larger march budget. Ultra traces at full resolution with the largest budget. The cloud pass uses the current frame upload slot and writes its frame constants only after the scene renderer has waited for that slot's previous submission.

The volumetric density field combines a type-specific vertical profile, procedural 3D base shape, and high-frequency erosion. Cloud lighting uses Beer extinction, a powder approximation, a dual-lobe Henyey-Greenstein phase, sky ambient, and a short sun-direction light march. Camera-relative sample positions are combined with per-layer double-precision world-origin remainders so the field remains stable in large worlds. Cloud shell intersections and density heights use a local planetary-curvature approximation so low-angle views continue to intersect the atmosphere's cloud layers.

The same layer data drives the sky cloud volume and PBR sun transmittance. Precipitation and turbidity increase aerial haze, while the overcast ambient term reduces direct and environment lighting without making the scene black.

Shaders are original VICE implementations. HLSL is the D3D12 source and the paired Metal source is maintained with the same bindings, constants, and algorithm.

## Follow-up decisions (PR #607)

Wind offsets are integrated per layer over WorldClock tick deltas by RuntimeWeatherWindIntegrator, using the trapezoidal rule on the previous and current wind velocity. Both the volumetric path and the Low tier analytic path (make_runtime_cloud_shadow_frame) use the integrated offsets, so changing wind never teleports clouds. A backward clock jump reseeds the integrator from the current tick. Offsets are stored unwrapped and deterministic for a given tick sequence.

Shaders sample the cloud field at position plus the negated wind offset (runtime_cloud_sample_offset_m, wrapped to the noise period). Clouds therefore move with the wind vector in the volumetric Metal and HLSL shaders, the Low tier sky and the PBR analytic shadow.

Altitude and curvature are computed relative to the planet body centre and the local radial up vector. The planet centre is passed in camera-relative form together with the radius and a spherical flag (RuntimeWeatherPlanetFrame). When no planet body exists, the flat-world fallback uses global +Y as up with the configured planetary radius for the curvature term.

Cloud shadows reach every receiver. PBR materials, fallback materials and planetary terrain all evaluate the same analytic cloud shadow term, including planet-aware altitude and local up. Fallback materials receive the weather data appended to their frame constant buffer and convert their global-space positions to camera-relative positions. Terrain binds a separate weather constant buffer at b1 (Metal buffer 1), which does not collide with the per-tile frame at b0, and multiplies its sun term by the cloud shadow. Terrain shades in camera space, so the buffer carries the camera-to-world rotation. Struct sizes and offsets are checked with static_assert against the shader layouts.

The procedural sky background is attenuated by the diffuse sky ambient factor, not by direct sun transmittance. Direct transmittance only attenuates direct sunlight on surfaces; the sky composite applies cloud coverage locally. This keeps the ground and sky from being crushed to black before tone mapping.

Volumetric temporal history resets on weather jumps (runtime_weather_state_jumped) in addition to resize, camera cuts and discontinuities.

Volumetric cloud resources are lazy. Pipelines, constant buffers and fallback textures are created on the first resize for a raymarch tier. Low tier releases them and creates none. On Low the sky pass binds the existing motion-vector texture at slot 1, which the shader does not read while the cloud volume flag is off.

An upload-ring slot mismatch between the cloud constants and the scene frame is reported as a diagnostic and fails the dispatch instead of being skipped silently.

The raymarch computes layer intervals for rays looking up or down, with the camera above, inside or below a layer. The march is clamped to the scene depth reconstructed from the depth buffer, so cloud segments behind opaque geometry are cut and downward rays do not draw clouds through terrain. Compositing clouds below the camera over geometry with depth-aware blending is out of scope for this change and tracked as a follow-up issue.

## Consequences

Weather can be authored by a game, replayed deterministically, or adapted from external data without embedding a provider or network stack in the engine.

Cloud work is bounded by quality tier. The Low path preserves compatibility and performance. The volumetric path uses temporal history and rejects it after resize, camera cuts, or large camera discontinuities.

The medium cost target is 1.5 to 2.5 ms at the runtime's scaled scene resolution on an M2 Pro class device. This is a profiling target, not a measured result until native hardware captures are available.

## Validation

Tests cover preset content, deterministic transition evaluation, quality-tier budgets, frame-ring slot matching, temporal-history reset conditions, clear-sky zero transmittance loss, and near-total direct-sun extinction for a fully covered dense weather profile. Backend shader compilation and native frame-time captures remain CI and hardware validation requirements. Tests also cover wind integration continuity across wind changes, the CPU-side cloud sample offset direction, planet-frame altitude for spherical and flat worlds, and weather jump detection.

## Amendment: Default engine weather simulation (ADR 0058)

When no debug override, runtime weather API call, or authored `.venv` weather preset is active, the engine now evaluates the deterministic planetary weather simulation (`weather_sim.hpp`, ADR 0058) to produce `RuntimeWeatherState` instead of falling back to the legacy static `0.52` cloud coverage default. The five typed cloud layers, `RuntimeWeatherTransition`, and `RuntimeWeatherWindIntegrator` remain unchanged.

## Amendment: Moonlit clouds and lunar corona

At midnight with a full moon at 45 degrees and partly cloudy weather, clouds barely showed and did not read as moonlit. Two causes in the volumetric cloud scatter:

- The phase cosine was `dot(-ray_direction, light_direction)`. `ray_direction` points from the camera toward the sample and the light direction points toward the light, so looking at the light gave -1. Forward scattering and the silver lining peaked on the anti-light side. The sun and moon phase cosines now use `dot(ray_direction, light_direction)`, matching the atmosphere scattering convention already used for the aerial perspective Mie phase. Daytime clouds now brighten toward the sun, which is the physical forward-scattering lobe.
- The direct light march ran only when `direct_sun_intensity > 0.001`, so the moon never lit clouds directly. The march now uses the dominant celestial light: the sun while its direct intensity is above 0.001, otherwise the moon when `moon_direct_intensity * moon_horizon_visibility` exceeds `1e-5`. The moon uses the same dual-lobe Henyey-Greenstein phase, silver lining and powder, scaled by moon color and intensity, with the light march stepped toward the moon.

A soft lunar corona and aureole is added when thin high cloud (cirrus, or any layer based at or above 4000 m) is present and the moon is the direct light. It is concentrated within a few degrees of the moon, scaled by the moon intensity, and hidden by thick cloud through the remaining view transmittance.

The moonlight used by the ground is pre-attenuated by the weather's global cloud transmittance. Volumetric clouds now receive the incident moonlight before that attenuation, which equals the ground value under a clear sky, and apply their own local light march. This avoids attenuating the same moonlight twice. Partly cloudy full-moon light at the ground was 0.00489, while the incident moonlight was 0.02024. Ground lighting is unchanged.
