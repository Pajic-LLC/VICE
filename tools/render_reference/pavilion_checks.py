"""Inspect a completed pavilion run and build matched render ablations."""

import argparse
import csv
import json
import os
from pathlib import Path
import shutil
import struct

import numpy as np
from PIL import Image

from metrics import LUMINANCE, color_error, crop, hdr, telemetry, temporal
from run import capture, cook
from scenes import uid

STREAMING_CONTROL = (
    "terracotta_baguettes",
    "mid_century_lounge_chair_0_0",
    "potted_plant_04_plant_0_0",
)


def mesh_inventory(scene, content):
    staged = {p.stem: p for p in content.rglob("*.vmeshc")}
    results = {}
    for source in sorted((scene / "assets/meshes").glob("*.vmesh")):
        source_vertices, source_triangles = [], []
        with source.open() as stream:
            for line in stream:
                if line.startswith("vertex "):
                    source_vertices.append(line.split()[1:])
                elif line.startswith("triangle "):
                    source_triangles.extend(line.split()[1:])
        vertex_data = np.array(source_vertices, dtype="<f4")
        indices = np.array(source_triangles, dtype="<u4")
        blob = staged.pop(source.stem).read_bytes()
        magic, version, cooked_vertices, cooked_indices = struct.unpack_from("<8sIII", blob)
        # The dense fixture uses the canonical v5 vertex/index streams. A
        # streamed asset has a different layout and is measured separately.
        if (magic, version, cooked_vertices, cooked_indices) != (b"VICEMESH", 5, len(vertex_data), len(indices)):
            raise ValueError(f"{source.name}: staged dense geometry changed the canonical stream layout")
        vertex_start = 60
        cooked_data = np.frombuffer(blob, "<f4", cooked_vertices * 11, vertex_start).reshape(-1, 11)
        cooked_order = np.frombuffer(blob, "<u4", cooked_indices, vertex_start + cooked_vertices * 44)
        error = np.abs(vertex_data - cooked_data).max(axis=0)
        if (not np.array_equal(indices, cooked_order) or np.any(error[:6] != 0)
                or np.any(error[9:] != 0) or np.any(error[6:9] > 5e-7)):
            raise ValueError(f"{source.name}: staged geometry changed topology or shading attributes")
        results[source.stem] = {
            "vertices": cooked_vertices, "triangles": cooked_indices // 3, "mesh_format_version": version,
            "max_normal_component_delta": float(error[6:9].max()),
        }
    if staged:
        raise ValueError(f"Unexpected meshes in the staged pavilion: {', '.join(staged)}")
    return {"meshes": results, "triangles": sum(entry["triangles"] for entry in results.values())}


def variant(scene, destination, *, local_probe, streamed):
    destination.mkdir()
    shutil.copytree(scene / "assets", destination / "assets")
    shutil.copyfile(scene / "reference.viceproj", destination / "reference.viceproj")
    if not local_probe:
        assets = destination / "assets"
        (assets / "environment/lounge.venv").unlink()
        (assets / "environment/lounge.hdr").unlink()
        world = assets / "worlds/scene.vworld"
        wanted = (str(uid("pavilion/probe-entity")), str(uid("pavilion/ambient-probe")))
        world.write_text("\n".join(row for row in world.read_text().splitlines()
                                   if all(identifier not in row for identifier in wanted)) + "\n")
    if streamed:
        for name in STREAMING_CONTROL:
            mesh = destination / f"assets/meshes/{name}.vmesh"
            mesh.write_text(mesh.read_text().replace("virtual_geometry dense", "virtual_geometry streamed"))


def held_noise(directory, region):
    values = np.stack([crop(np.asarray(Image.open(p))[:, :, :3], region) @ LUMINANCE
                       for p in sorted(directory.glob("*-display.ppm"))])
    return float(values.std(axis=0).mean())


def measure_pose(directory, result, size, bounds, reference_path):
    image = hdr(directory / "0-resolved.rgba16f", *size)
    independent = hdr(reference_path, *size)
    result["scene_linear"] = {name: color_error(crop(independent, roi), crop(image, roi))
                              for name, roi in bounds.items()}


def motion_error(oversampled, old, new, size, bounds):
    width, height = size
    reference, candidates = [], {"previous": [], "view_space": []}
    for index in range(24):
        name = f"{index}-resolved.rgba16f"
        source = hdr(oversampled / name, width * 2, height * 2)
        reference.append(source.reshape(height, 2, width, 2, 3).mean(axis=(1,3)))
        candidates["previous"].append(hdr(old / name, width, height))
        candidates["view_space"].append(hdr(new / name, width, height))

    def region(frames, roi):
        return np.stack([crop(image, roi) for image in frames])

    return {name: {label: temporal(region(reference, roi), region(frames, roi))
                   for label, roi in bounds.items()}
            for name, frames in candidates.items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scene", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--vice", required=True, type=Path)
    parser.add_argument("--capture", required=True, type=Path)
    parser.add_argument("--previous-taa", type=Path)
    parser.add_argument("--size", nargs=2, type=int, default=(1280, 720))
    parser.add_argument("--warmup", type=int, default=36)
    parser.add_argument("--streamed", action="store_true",
                        help="stage the screen, one chair and a geometric plant through virtual geometry")
    parser.add_argument("--motion-reference", action="store_true",
                        help="compare 720p motion to a 2x native raster capture with color TAA disabled")
    args = parser.parse_args()
    if args.motion_reference and not args.previous_taa:
        parser.error("--motion-reference requires a pre-change native capture binary")
    scene = args.scene.resolve()
    args.output.mkdir()
    settings = json.loads((scene / "scene.json").read_text())
    bounds = {"frame": (0,0,1,1), **settings["regions"]}
    reference = scene / "cycles/0.exr"
    cooked = json.loads((scene / "cook.log").read_text())["data"]
    result = {"resolution": args.size, "dense_geometry": mesh_inventory(scene, Path(cooked["runtime_content_root"])),
              "variants": {}}
    for label, probe, streamed in [("sky_only", False, False)] + ([("streamed", True, True)] if args.streamed else []):
        folder = args.output / label
        variant(scene, folder, local_probe=probe, streamed=streamed)
        manifest, content = cook(args.vice, folder / "reference.viceproj", folder / "cook.log")
        capture(args.capture, manifest, content, folder / "held", args.size, args.warmup,
                12, 0, settings["exposure"])
        capture(args.capture, manifest, content, folder / "timing", args.size, args.warmup,
                30, 0, settings["exposure"], timing_only=True)
        item = {"held_noise_levels": {name: held_noise(folder / "held", roi)
                                     for name, roi in bounds.items()},
                "timings": telemetry(folder / "timing", 30)}
        with (folder / "timing/frames.csv").open() as stream:
            item["residency"] = {key: int(value) for key, value in list(csv.DictReader(stream))[-1].items()
                                 if key in {"cluster_candidates", "hiz_used", "geometry_bytes",
                                            "texture_bytes", "resident_objects", "virtual_instances"} and value}
        measure_pose(folder / "held", item, args.size, bounds, reference)
        if streamed:
            item["streamed_sources"] = list(STREAMING_CONTROL)
        result["variants"][label] = item
    full = {"held_noise_levels": {name: held_noise(scene / "held", roi) for name, roi in bounds.items()}}
    measure_pose(scene / "held", full, args.size, bounds, reference)
    result["variants"]["local_probe"] = full
    if args.previous_taa:
        capture(args.previous_taa, cooked["runtime_manifest"], cooked["runtime_content_root"],
                args.output / "previous-taa", args.size, args.warmup, 24, .0335, settings["exposure"])
        if args.motion_reference:
            oversampled = args.output / "oversampled"
            capture(args.capture, cooked["runtime_manifest"], cooked["runtime_content_root"],
                    oversampled, [value * 2 for value in args.size], args.warmup, 24, .0335,
                    settings["exposure"], env={**os.environ, "VICE_REFERENCE_DISABLE": "taa"})
            result["motion_reference"] = motion_error(oversampled, args.output / "previous-taa",
                                                       scene / "walk", args.size, bounds)
    (args.output / "audit.json").write_text(json.dumps(result, indent=2) + "\n")


if __name__ == "__main__":
    main()
