# Window rooms for inaccessible facades

Use ordinary architectural glass on storefronts, walkable lobbies and rooms with real geometry. For distant non-enterable tower bays, `window_room` adds stable room parallax to the same dielectric reflection and transmission model. It is explicit per material. Existing glazing, foliage, water and opaque material defaults are unchanged.

Give each pane one front-facing rectangular planar UV chart spanning `[0, 1]`. U increases across the pane; V is zero at the ceiling and one at the floor. Do not tile the room UV chart. Separate mullions and overhangs are geometry. Supply a stable material UUID and seed per bay, not per frame or camera. Reuse a seed deliberately for matching rooms. Choose depth in pane widths, for example a 3 m-deep room behind a 2 m-wide pane has ratio 1.5.

Example Blender material map record:

```json
{
  "id": "1149fc85-e72a-4e23-9750-6672c70ede7a",
  "uv": "UVMap",
  "surface": "window_room",
  "room_depth_ratio": 1.5,
  "room_seed": 24,
  "channels": {},
  "base_factor": [0.98, 0.99, 1.0, 0.03],
  "roughness": 0.10,
  "emissive_factor": [0.85, 0.75, 0.64],
  "emissive_intensity": 0.4
}
```

Depth is restricted to 0.25–4 pane widths and seed to the integers 0–65535. Do not author metallic for a dielectric room. The new version-5 material entry uses the existing unused metallic scalar and emissive alpha slots for depth and seed in the cooked binary. In a manual source VMAT use the normal `vice_surface_v3.hlsl`/`vice_surface_vs` bindings, fragment `vice_window_room_fs`, explicit `metallic 0`, and lines `window_room_depth_ratio 1.5` and `window_room_seed 24`. Old VMATs do not need editing.

Optional `channels.emissive` maps to a single 2:1 sRGB equirectangular room panorama; the default white source uses the seeded palette and simple room geometry shading alone. It is a scene-radiance tint for what the room would look like, not an image pasted onto the window. Use neutral physically plausible tint and a controlled intensity. In both daylight and night, the room stays behind the dielectric transmission and exterior probe reflection. The seed gives stable dark and lit rooms without changing in motion. This is not a substitute for illuminated real geometry or simulated light exchange, and does not vary room lights with time-of-day; author actual light control separately when needed.

The fragment makes one bounded analytic box exit and one room texture lookup with explicit mip LOD. It adds no ray tracing, extra draw, or volume. Roughness and the authored normal map affect the existing reflection, while the geometric normal controls the room. Invalid, strongly skewed, or extreme-grazing UV charts use the optical-only glass fallback without flat room emission. Do not use this blended material for overlapping room panes or as a depth/occlusion proxy.

## Native review fixture

```sh
python tools/render_reference/window_room_fixture.py --output build/window-room
```

The generator produces matching day and dark-sky test projects. Open `day/reference.viceproj` and `night/reference.viceproj` in the native player, or cook both with `vice project build` and use the existing native capture command. The left two panes fake depth with distinct seeds and no room geometry. The right pane uses ordinary architectural glass with real geometry behind it. Use the same eye pose, exposure and camera translate for both. Inspect the pane borders, several oblique angles, and time stability during lateral movement. Capture at both near and distant scales and record wall-frame timing. The geometry control compares qualitative parallax and transparency; it is not a matched Cycles reference or proof of improved GPU performance.

`tests/render_material_asset_tests.cpp` verifies the exact material parser and cooked v5 fields. The reference suite checks fixture determinism and the Blender handoff. Windows CI cooks the new and existing glass entries through DXC. Real-device night quality and GPU timing are separate review gates.
