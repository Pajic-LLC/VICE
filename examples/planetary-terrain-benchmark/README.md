# Planetary Terrain Benchmark

This is an engine-owned performance fixture for `vice_render_reference` and
`vice_player`. It generates a deterministic north-pole terrain world, 400
opaque GPU-PBR prop instances, one physics-backed vehicle, and the supporting
original mesh/material/texture source assets. No external downloads or Blender
steps are used.

The project game module follows a fixed WorldClock-driven path: a high fly-over
transitions into a near-ground drive segment. The renderer adapter streams
PlanetaryTerrainWorld tiles, binds the shared atmosphere, and applies the
selected weather preset in both the player and reference-capture hosts.

The GPU-PBR material cooker uses VICE's normal shader toolchain. Supply DXC
and, on macOS, Apple's Metal Shader Converter when configuring VICE. The
generated geometry, materials and textures are original local source assets;
they do not depend on external art downloads or Blender.

Generate the project and build its cooked content with:

```sh
python scripts/generate_planetary_terrain_benchmark.py
vice project build examples/planetary-terrain-benchmark/planetary-terrain-benchmark.viceproj
```

Run the project normally with `vice project run` or launch its staged
`vice_player` executable. Set `VICE_PLANETARY_TERRAIN_WEATHER=clear` for the
clear-sky variant; the default is overcast.

For the reference matrix, follow the commands in
`docs/architecture/planetary-terrain-benchmark.md`. The matrix records
per-frame `frames.csv` data and aggregates GPU time and memory into one
summary CSV.
