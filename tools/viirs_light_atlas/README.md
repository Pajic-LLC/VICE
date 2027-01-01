# VIIRS Nighttime-Light Atlas Builder

This offline content tool converts an annual global VIIRS nighttime-radiance GeoTIFF into a compact set of geographically anchored artificial-light sources for VICE.

## Data source

Recommended input: Earth Observation Group (EOG), Payne Institute, Annual VIIRS Nighttime Lights VNL v2.2 global product. EOG publishes the data under CC BY 4.0 and specifies the radiance unit as nW/cm²/sr, geographic EPSG:4326 coverage and approximately 15-arc-second source resolution. See:

- https://eogdata.mines.edu/products/vnl/
- https://eogdata.mines.edu/nighttime_light/annual/v20

Use the annual `average-masked` or `median-masked` layer where available to suppress non-light background. The VNL V2 product provides average/median masked and unmasked radiance, cloud-free coverage and coverage bands. Keep the source product's year/version and EOG attribution with the generated content.

## Build

1. Download an annual global VNL v2.2 GeoTIFF from EOG.
2. If the download is a `.gz` or `.tgz`, decompress it.
3. Run:

```bash
python3 tools/viirs_light_atlas/build_atlas.py input_global_vnl.tif generated/viirs_light_sources.inc --band 1
```

Dependencies: Python 3, NumPy and Rasterio.

The tool downsamples the selected GeoTIFF band to a 0.25-degree analysis grid, selects spatially separated high-radiance cells, and emits at most 4096 C++ aggregate initializers compatible with `RuntimeArtificialLightSource`. EOG's documented VNL V2 coverage is 180W–180E and 75N–65S; regions beyond that coverage receive no generated light sources. Set `--band` to the band containing the chosen masked radiance variable (verify the band order with `gdalinfo`). It converts VIIRS broadband radiance to approximate photopic luminance/illuminance using a documented 555-nm efficacy assumption and assigns a warm-white default spectrum. These are rendering inputs, not a scientific skyglow inversion.

## Integration

Compile the generated `.inc` into a game/content translation unit as a `std::array<RuntimeArtificialLightSource, N>`, then pass the array to `RuntimeSceneRenderer::set_artificial_light_sources()`. Do not check the generated raster or source list into the engine binary by default; games can ship regional atlas chunks according to world coverage and memory budget.

## Limitations

- The current engine frame uses exponential geographic falloff from selected urban source centres. It does not yet perform full 3D radiative transfer or terrain-shadowed light propagation.
- The 0.25-degree source reduction is intended for skyglow, not visible street lamps or individual buildings.
- VIIRS measures upward-emitted nighttime radiance; local ground illuminance and spectral colour are approximations.
- Keep annual product year and processing version in the game's content manifest so a world can reproduce its night environment.
