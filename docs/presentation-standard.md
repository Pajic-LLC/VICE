# VICE presentation standard

All VICE-powered projects use the native shipping player as the authority for
presentation. Cycles fixtures and free-camera renders diagnose materials and
lighting. A presentation candidate also needs repeatable gameplay evidence from
its cooked executable, authored camera, normal controls and the same render
configuration. Use the standard profile. Balanced and probes remain explicit
development profiles.

| Review | Required evidence |
|---|---|
| Visible assets | Full presentation-route asset review across LODs and camera distances. Replace placeholders and overly coarse silhouettes before approval. Review background geometry at the distance where it appears. |
| Materials and light | Physically based material bindings, correct color spaces and UV scale, stock surface semantics for glass and foliage, and verified lighting and reflections in each supported look. Compare against authored references in motion. |
| Humans | Tyler and NPC silhouettes, anatomy, skin, eyes, hair, layered clothing, rigging and locomotion at gameplay distance and in close-ups. Include representative people and lighting conditions. |
| Commercial interiors | Review each visible tenant individually. Layout, fixtures, furnishings, merchandise and lighting must be appropriate to that tenant and hold up from street and interior cameras. |
| Vegetation | Check species, trunk and leaf silhouettes, value variation, transmission, shadows and stability in motion and in each lighting profile. Review all visible LOD transitions. |
| Gameplay rendering | Retain fixed-input native routes, a reviewed baseline, named regions and day and night views. Reject missing frames, changed capture protocol, effect fallback in required views and image regressions above the project limits. Retain render timings and investigate performance separately. |

## Shared lighting and material calibration

The native player and gameplay capture use the same center-weighted HDR luminance
meter and exposure response. The meter samples the scene before bloom, adapts
faster to bright light than to darkness, and bounds the gain to preserve nighttime
contrast. Static radiometric fixtures use their fixed exposure. Review entrances,
shop interiors and street views as one continuous exposure sequence.

Author direct light from identifiable sources. Use light direction, falloff,
fixture angle and color together with sky radiance and local probes. An authored
night sky with the sun off receives no procedural fallback sunlight. Refresh
sky-specific probes when nearby materials, geometry or lighting change. Review
character contact and facial lighting with the same environment and camera as
street materials.

Record the scan source, calibrated tile size and color space. Use independent
base color, roughness and normal maps at gameplay scale. Preserve real edges,
glazing reveals, window depth and recognizable foliage silhouettes as geometry.
Use street-level photos under comparable lighting to review each material family
and the hierarchy of shadows, highlights and signs of occupation.

The project owns its view list, region limits and approval evidence. The shared
`tools/render_reference/gameplay_gate.py` checks every required image and region
against an approved baseline and binds visual sign-off to the exact candidate
build. Keep baseline images and their capture receipt together. Store the named
review and its reference with the release evidence. A baseline changes only
after review of the previous and proposed images and the gameplay motion.
A newly generated replay or a successful numeric comparison alone cannot
approve asset quality.

Projects gate presentation packaging on this check. Development builds and
deliberate isolation experiments remain available. When either visual acceptance
or steady gameplay performance fails, keep the area in development and fix the
cause before expanding its presentation footprint.
