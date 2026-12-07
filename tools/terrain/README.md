# Terrain tiles

Use `write_tile` to cook an indexed terrain surface from an elevation function in metres. Adjacent tiles share the same sample origin and spacing. Tile positions stay local to their World entity so the CPU and GPU can use region-relative coordinates. An authoring tool can reserve whole cells for bridges, water, and other separately modeled surfaces. `triangle_height` gives placement tools the elevation of the same triangle used in the exported mesh.

Use `geometry='streamed'` for the mesh cooker's hierarchical virtual geometry path. Author material maps at the tile scale and supply a UV border when those maps have gutters. Use `tile_texture` to sample repeating scans in world coordinates and `composite_layers` to bake artist-controlled weights into base color, normal and ORM maps. Games own the source elevation, maps, control weights and scatter recipe.

The World entity can refer to the same cooked mesh for rendering and static collision:

```text
entity <entity-id> spatial <x> <y> <z> <region> resource render_mesh <mesh-id> resource render_material <material-id> resource static_collision_mesh <mesh-id>
```

A static collision mesh can also use a dedicated mesh resource. Its authoritative vertices and indices create a static body in the authored simulation when the World starts. Rendering can select a virtual geometry proxy while physics keeps the authored triangles resident. Editing the pose or bound mesh requires rebuilding the simulation. A static collision mesh entity cannot also own a rigid box or character. A shared physical material can override its friction and restitution.
