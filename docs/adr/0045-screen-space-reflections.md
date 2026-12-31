# ADR 0045: Screen-space reflections for non-ray-traced quality tiers

Status: Accepted. The default and override behavior are updated by
ADR 0055.

## Context

ADR 0041 selects the medium tier on devices without hardware ray tracing.
On that tier, traced reflections stay off and surfaces reflect only the
global environment and local probes. Cars, wet roads, glass, and water then
lack nearby scene reflections.

The renderer is forward. Medium interactive frames may omit the reflection
surface guide when no ray consumer needs it. Screen-space reflections
therefore cannot require that guide.

## Decision

Runtime adds a generic screen-space reflection pass for tiers that do not
run ray-traced reflections. The pass traces a mirror ray, clips it to the
screen rectangle, and marches in screen space with perspective-correct
depth. A hit is accepted when a step interval straddles the surface. Mirror
rays do not accumulate temporal history.

When a published surface guide is available, the pass uses its normal.
When the guide is missing, the pass reconstructs normals from depth and
traces a mirror-like ray. The shading surface then applies its own
roughness, Fresnel, and BRDF to the stored incoming radiance.
A miss, a first frame without lit history, or a ray that leaves the screen
keeps the existing probe and environment reflection.

Screen-space reflections were originally opt-in. Since ADR 0055 they are
enabled by default on Medium, High and Ultra and disabled on Low.
`VICE_SCREEN_SPACE_REFLECTIONS` overrides the tier default, and the
`screen_space_reflections` diagnostics flag controls the pass when that
variable is unset. The pass runs only when traced reflections are inactive.

Screen-space reflections currently start from opaque camera depth only.
Glass, water, and foliage keep the existing probe and environment
reflection because those surfaces are not in the traced depth.

Per-frame constants use the existing three-slot ring. The pass writes the
active slot every frame after the slot wait. Quality setters only store
requested state.

## Rejected alternatives

Requiring the reflection surface guide would conflict with skipping that
guide when it has no ray consumer.

A deferred G-buffer would change the forward lighting contract.

Sampling only previous-frame color without a miss fallback would replace
probes with black or stale hits at screen edges.

## Consequences

Opaque fallback captures can show a contact reflection. GPU PBR and
surface v3 have not been rendered on this path, so the pass stays opt-in.
The pass does not change ray-traced reflection replacement, history, or
the surface-guide consumer contract.

## What could change this

Default-on needs a rendered GPU PBR or surface v3 frame where the
reflection starts at the contact, plus a measured medium-tier cost. A
later hierarchical depth march, a dedicated roughness target from the
forward pass, or a blended depth source could then change sample counts
or add glass, water, and foliage reflections.