# 0041 Default dielectric fallback and procedural sky IBL

Status: Accepted

## Context

Meshes without an authored render material used a vertex-color Lambert shader
with a fixed hemisphere fill. Scenes without a cooked `.venvc` left
`environment_metadata` at zero, so even authored PBR materials received no sky
irradiance or environment reflections. The procedural sky was only a background.

## Decision

Runtime now shades unmaterialed meshes as opaque dielectrics: vertex-color
albedo, metallic 0, roughness 0.5, and the same GGX/Smith/Schlick direct lobe as
indexed GPU PBR.

When no cooked global environment is present, Runtime builds split-sum IBL from
the procedural atmosphere. The bake omits the solar disk. The live sky pass
still draws the background. A cooked `.venvc` stays authoritative for authored
sky lighting policy, including night panoramas and aerial density.

The procedural IBL is rebuilt when the atmosphere lighting fingerprint changes.
It is not written as a persistent asset format.

## Rejected alternatives

Routing unmaterialed meshes through cooked GPU PBR shaders would require every
playground to ship a material catalog and cooked shader pair.

Keeping the hemisphere fill and only adding a constant ambient would not match
the visible sky or authored PBR energy.

Including the solar disk in IBL would double-count the directional sun.

## Consequences

Default scenes receive sky fill, reflections, and specular highlights on both
Metal and D3D12. Authored environment fixtures keep their cooked maps.
Reference captures of unmaterialed meshes and unauthored skies change and need
updated gates. Windows execution still has to be confirmed on a D3D12 host.
