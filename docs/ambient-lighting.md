# Moving ambient lights

Include `vice/runtime/ambient_lighting.hpp` in a game module. A circuit dims
local fixtures on any spatial carrier. Author each as a separate nonphysical
entity with a housing mesh, material, spatial state, transform and point or
spot light. Set range, radius and local beam direction on the light. Keep
the housing origin at the emitter. Exclude it from vehicle lamp mounts to
avoid two pose writers.

```cpp
// Persist circuit in game state. Run once per update after reading the carrier.
circuit.step(power ? dimmer : 0.F, .25F, static_cast<float>(dt));
for (const auto& fixture : fixtures) {
    const auto result = circuit.apply(context, carrier, fixture);
    if (result != Result::success) return result;
}
```

Use one AmbientLighting per circuit. AmbientFixture stores the fixture ID,
local metre offset, linear RGB and full intensity. Fade time covers a full
0–1 change. Zero disables the light while keeping its housing aligned.
Material emission is independent. Switch backlit trim materials separately.
Use the same update phase and carrier sample as the camera. The pose write
precedes light control, so a missing light can report failure after the mesh
has moved. The helper uses existing host calls and does not change sky
exposure, add shadows or modify the physics body.
