#!/usr/bin/env python3
"""Build compact VICE artificial-light source points from a VIIRS GeoTIFF."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path

import numpy as np


def sha256_file(path: Path) -> str:
    """Hash large source products without loading the complete file into memory."""
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def rank_candidates(grid: np.ndarray, threshold: float) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Return qualifying cells ordered by radiance, then stable row/column."""
    values_grid = np.asarray(grid, dtype=np.float32)
    if values_grid.ndim != 2:
        raise ValueError("radiance grid must be two-dimensional")
    if not math.isfinite(threshold) or threshold < 0.0:
        raise ValueError("threshold must be finite and non-negative")
    rows, cols = np.where(values_grid >= threshold)
    values = values_grid[rows, cols]
    order = np.lexsort((cols, rows, -values))
    return rows[order], cols[order], values[order]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input_tif", type=Path)
    parser.add_argument("output_inc", type=Path)
    parser.add_argument("--manifest", type=Path, default=None,
                        help="provenance JSON path (default: output_inc + .json)")
    parser.add_argument("--year", type=int, default=None,
                        help="source product year, recorded in the manifest")
    parser.add_argument("--band", type=int, default=1,
                        help="GeoTIFF band containing average-masked or median-masked radiance")
    parser.add_argument("--max-sources", type=int, default=4096)
    parser.add_argument("--threshold", type=float, default=1.0,
                        help="minimum radiance in nW/cm^2/sr")
    parser.add_argument("--spacing-degrees", type=float, default=0.25)
    args = parser.parse_args()

    if args.max_sources < 1 or args.max_sources > 4096:
        parser.error("--max-sources must be between 1 and 4096")
    if not math.isfinite(args.spacing_degrees) or not 0.05 <= args.spacing_degrees <= 1.0:
        parser.error("--spacing-degrees must be finite and between 0.05 and 1.0")
    if not math.isfinite(args.threshold) or args.threshold < 0.0:
        parser.error("--threshold must be finite and non-negative")
    if args.year is not None and args.year < 1:
        parser.error("--year must be a positive calendar year")

    import rasterio
    from rasterio.enums import Resampling

    with rasterio.open(args.input_tif) as src:
        if src.crs is None or src.crs.to_epsg() != 4326:
            parser.error("input must be a geographic EPSG:4326 GeoTIFF")
        if args.band < 1 or args.band > src.count:
            parser.error(f"--band must be between 1 and {src.count}")
        if abs(src.transform.b) > 1.0e-12 or abs(src.transform.d) > 1.0e-12:
            parser.error("rotated GeoTIFF grids are not supported; warp to north-up EPSG:4326 first")
        west, south, east, north = src.bounds
        if not all(math.isfinite(value) for value in (west, south, east, north)):
            parser.error("input GeoTIFF has non-finite geographic bounds")
        if east <= west or north <= south:
            parser.error("input GeoTIFF has an empty geographic extent")
        if west < -180.0 or east > 180.0 or south < -90.0 or north > 90.0:
            parser.error("input GeoTIFF bounds must be within longitude [-180, 180] and latitude [-90, 90]")
        source_tags = dict(src.tags())
        band_tags = dict(src.tags(args.band))
        band_description = src.descriptions[args.band - 1]
        input_width = int(src.width)
        input_height = int(src.height)
        input_nodata = src.nodatavals[args.band - 1]
        width = max(1, int(round((east - west) / args.spacing_degrees)))
        height = max(1, int(round((north - south) / args.spacing_degrees)))
        data = src.read(
            args.band,
            out_shape=(height, width),
            resampling=Resampling.average,
            masked=True,
        )
        grid = np.asarray(np.ma.filled(data, 0.0), dtype=np.float32)
        nodata = input_nodata

    if nodata is not None:
        grid[grid == nodata] = 0.0
    grid[~np.isfinite(grid)] = 0.0
    grid = np.maximum(grid, 0.0)

    rows, cols, values = rank_candidates(grid, args.threshold)
    if rows.size == 0:
        raise SystemExit("No lit cells exceed --threshold")

    occupied = np.zeros(grid.shape, dtype=np.bool_)
    selected: list[tuple[float, float, float, float, float]] = []

    cell_km = args.spacing_degrees * 111.195
    for index in range(values.size):
        row = int(rows[index])
        col = int(cols[index])
        if occupied[row, col]:
            continue

        radiance = float(values[index])
        latitude = north - (row + 0.5) * (north - south) / height
        longitude = west + (col + 0.5) * (east - west) / width

        # A selected cell represents an urban cluster. The source radius grows
        # slowly with radiance and is capped to keep distant falloff bounded.
        radius_km = min(120.0, max(12.0, 12.0 + 5.0 * math.sqrt(radiance)))
        radius_y = max(1, int(math.ceil(radius_km / cell_km)))
        radius_x = max(1, int(math.ceil(
            radius_km / max(cell_km * abs(math.cos(math.radians(latitude))), 1.0)
        )))

        r0, r1 = max(0, row - radius_y), min(height, row + radius_y + 1)
        c0, c1 = max(0, col - radius_x), min(width, col + radius_x + 1)
        occupied[r0:r1, c0:c1] = True

        # VNL radiance is nW/cm^2/sr. Approximate photopic conversion assumes
        # a 555-nm source (683 lm/W); the engine applies distance/cloud falloff.
        skyglow_nits = min(10.0, radiance * 0.00683)
        ground_lux = min(100000.0, radiance * 0.0214)
        selected.append((latitude, longitude, skyglow_nits, ground_lux, radius_km))
        if len(selected) >= args.max_sources:
            break

    args.output_inc.parent.mkdir(parents=True, exist_ok=True)
    with args.output_inc.open("w", encoding="utf-8", newline="\n") as output:
        output.write("// This product was made utilizing VIIRS Nighttime Lights (VNL) data produced by the Earth Observation Group, Payne Institute for Public Policy, Colorado School of Mines.\n")
        output.write("// Source: EOG, Colorado School of Mines. https://eogdata.mines.edu/products/vnl/ (CC BY 4.0).\n")
        output.write("// VICE modifications: spatial reduction and approximate 555-nm photopic conversion.\n")
        output.write("// See tools/viirs_light_atlas/README.md for methodology and limitations.\n")
        for latitude, longitude, skyglow, lux, radius in selected:
            output.write(
                "    RuntimeArtificialLightSource{"
                f"{latitude:.6f}, {longitude:.6f}, "
                f"{skyglow:.7g}F, {lux:.7g}F, {radius:.4g}F, "
                "1.0F, 0.82F, 0.62F},\n"
            )

    include_digest = hashlib.sha256(args.output_inc.read_bytes()).hexdigest()
    manifest_path = args.manifest or args.output_inc.with_suffix(
        args.output_inc.suffix + ".json"
    )
    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    source_digest = sha256_file(args.input_tif)
    manifest = {
        "format_version": 1,
        "producer": "VICE VIIRS light-atlas builder",
        "license": "CC BY 4.0",
        "attribution": (
            "This product was made utilizing VIIRS Nighttime Lights (VNL) data produced by "
            "the Earth Observation Group, Payne Institute for Public Policy, Colorado School "
            "of Mines. Source: EOG, Colorado School of Mines."
        ),
        "modifications": [
            "Spatial reduction to a configurable analysis grid",
            "Spatial source selection and exponential influence radii",
            "Approximate 555-nm photopic luminance/illuminance conversion",
            "Warm-white source chromaticity assumption",
        ],
        "source": {
            "provider": "Earth Observation Group, Payne Institute",
            "product": "VIIRS Nighttime Lights VNL",
            "product_year": args.year,
            "url": "https://eogdata.mines.edu/products/vnl/",
            "input_file": args.input_tif.name,
            "input_size_bytes": args.input_tif.stat().st_size,
            "input_sha256": source_digest,
            "crs": "EPSG:4326",
            "input_width": input_width,
            "input_height": input_height,
            "bounds_degrees": {
                "west": west, "south": south, "east": east, "north": north
            },
            "nodata": None if input_nodata is None else str(input_nodata),
            "band": args.band,
            "band_description": band_description,
            "dataset_tags": source_tags,
            "band_tags": band_tags,
        },
        "reduction": {
            "resampling": "average",
            "spacing_degrees": args.spacing_degrees,
            "minimum_radiance_nw_cm2_sr": args.threshold,
            "maximum_sources": args.max_sources,
            "selection_order": "radiance_descending_then_row_column_ascending",
            "photopic_assumption": "555 nm at 683 lm/W",
            "spectrum_rgb": [1.0, 0.82, 0.62],
        },
        "output": {
            "include_file": args.output_inc.name,
            "include_sha256": include_digest,
            "source_count": len(selected),
        },
    }
    with manifest_path.open("w", encoding="utf-8", newline="\n") as output:
        json.dump(manifest, output, indent=2, sort_keys=True)
        output.write("\n")

    print(f"Wrote {len(selected)} light sources to {args.output_inc}")
    print(f"Wrote provenance manifest to {manifest_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
