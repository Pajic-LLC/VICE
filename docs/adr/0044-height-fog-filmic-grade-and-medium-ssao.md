# 0044 Height fog, filmic grade, and medium-tier screen-space occlusion

Status: Accepted

## Context

Receivers used uniform distance haze. The terminal display path used an
ACES-fitted curve that clipped saturated highlights. When hardware ray
tracing was unavailable, ambient occlusion stayed at 1 and contact regions
lost grounding.

## Decision

Runtime integrates exponential height fog from the existing atmosphere
settings. Ground-level density remains `aerial_density`. Height falloff and
fog base height are data-driven, with outdoor defaults. Aerial radiance keeps
the disk-free sky color and adds a Mie sun glow so looking toward the sun
warms distant silhouettes.

The terminal pass applies an engine-owned color grade, then a tuned ACES
filmic curve that desaturates bright highlights, then the existing sRGB OETF.
Bloom defaults use a higher threshold and lower strength.

When ray ambient occlusion is unavailable or disabled by quality tier,
Runtime runs a screen-space horizon occlusion pass and binds that visibility
through the existing ambient-occlusion path. Specular IBL uses a
Lagarde-style specular occlusion term. Medium is the default tier on devices
without hardware ray tracing.

## Rejected alternatives

Keeping uniform haze would not thin fog with altitude.

A full froxel volume would add a new persistent lighting format and a heavier
medium-tier cost.

Leaving ACES unchanged would keep clipped neon highlights on sunlit speculars.

## Consequences

Default outdoor scenes gain height-aware aerial perspective, a filmic display
grade, and contact occlusion on the non-RT path. Authored zero aerial density
still disables transport. Reference captures that assumed the old haze,
tonemap, or unoccluded fallback need updated gates. Windows D3D12 execution
still has to be confirmed on a D3D12 host.
