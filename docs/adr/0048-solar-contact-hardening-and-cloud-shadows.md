# ADR 0048: Solar contact hardening and deterministic cloud shadows

Status: Accepted

## Context

The open-world directional light uses four stable cascaded shadow maps. The receiver currently uses a fixed 3 by 3 filter in every cascade. This is inexpensive, but it cannot model the finite angular size of the Sun: a shadow remains the same width regardless of the separation between an occluder and its receiver.

The procedural planetary sky derives the Sun from the simulation clock. Ground lighting should use that same solar angular radius and cloud motion must be deterministic across replay, capture, and networked simulation.

## Decision

Keep the existing cascaded depth maps and add a quality-tiered contact-hardening filter in the GPU PBR receiver. Medium and higher tiers perform a small blocker search, estimate blocker-to-receiver separation from orthographic cascade depth, and derive filter radius from the existing physical solar angular radius. The variable-size disk filter is capped in cascade texels to protect the M2 Pro path. Low keeps the existing fixed 3 by 3 filter.

Use one analytic two-dimensional cloud field in the procedural sky and the directional-light receiver. Sky rays intersect a deterministic cloud layer. Ground receivers sample that same field at the point where the sun ray crosses the cloud layer. The field shares a coverage threshold, altitude, world-space scale, and simulation-time wind offset. Its 32-cell periodic noise domain matches the advection wrap distance, so the phase wrap is spatially continuous. Its visibility fade is derived from the same atmospheric density factor supplied to the sky. Authored panorama backgrounds do not synthesize an additional cloud layer.

Cloud advection is a pure function of the WorldClock tick count. Wall-clock time and frame delta are not inputs. Per-frame solar, shadow, and cloud constants are written to the active frame-buffered slot only after the scene renderer completes the submission using that slot. Setters continue to store CPU state only.

Both HLSL/D3D12 and Metal shader sources implement the same equations and parameter packing. The implementation adds no ray-tracing dependency and uses original VICE code.

## Quality tiers

- Low: existing fixed 3 by 3 directional PCF, no cloud shadow sampling.
- Medium: four blocker taps, four variable-radius filter taps, cloud shadow sampling.
- High: eight blocker taps, twelve filter taps, larger bounded penumbrae and cloud sampling.
- Ultra: twelve blocker taps, sixteen filter taps, the largest bounded penumbrae and cloud sampling.

## Consequences

The filter softens shadows only when blocker/receiver separation is positive. The Sun's angular radius controls the penumbra growth, so contact regions remain sharp. The maximum radius prevents very distant blockers from turning a cascade into a broad wash.

Clouds are a procedural analytic layer, not a weather simulation or volumetric cloud renderer. The visible layer and its ground attenuation remain phase-locked to the WorldClock. The cloud field adds no texture residency or resource lifetime.

Medium is budgeted for roughly 0.5 to 1.0 ms extra at the dynamically scaled scene resolution on the M2 Pro class target. This is an estimate, not a measured qualification result. Native Metal and D3D12 GPU timing remains a release gate.

## Validation

Unit tests cover tier budgets, solar penumbra scaling, deterministic WorldClock advection, and active ring-slot selection. Shader validation and CI must pass for both backend source variants. A native M2 Pro 16 GB capture must confirm the medium GPU-time budget before promotion.
