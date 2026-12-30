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

## Consequences

Weather can be authored by a game, replayed deterministically, or adapted from external data without embedding a provider or network stack in the engine.

Cloud work is bounded by quality tier. The Low path preserves compatibility and performance. The volumetric path uses temporal history and rejects it after resize, camera cuts, or large camera discontinuities.

The medium cost target is 1.5 to 2.5 ms at the runtime's scaled scene resolution on an M2 Pro class device. This is a profiling target, not a measured result until native hardware captures are available.

## Validation

Tests cover preset content, deterministic transition evaluation, quality-tier budgets, frame-ring slot matching, temporal-history reset conditions, clear-sky zero transmittance loss, and near-total direct-sun extinction for a fully covered dense weather profile. Backend shader compilation and native frame-time captures remain CI and hardware validation requirements.
