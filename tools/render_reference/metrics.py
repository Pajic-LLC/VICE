"""Measure reproducible scene-linear and temporal-rendering differences."""

import csv
import json

import numpy as np
import OpenEXR
from PIL import Image

LUMINANCE = np.array([.2126, .7152, .0722], dtype="f")


def hdr(path, width, height, channel="RGB"):
    if path.suffix == ".exr":
        with OpenEXR.File(str(path)) as exr:
            pixels = exr.channels()[channel].pixels[..., :3]
    else:
        with path.open("rb") as source:
            actual_width, actual_height, _ = map(int, source.readline().split())
            if (actual_width, actual_height) != (width, height):
                raise ValueError(f"{path}: capture dimensions differ")
            pixels = np.frombuffer(source.read(), "<f2").reshape(height, width, 4)[..., :3]
    if pixels.shape != (height, width, 3) or not np.isfinite(pixels).all():
        raise ValueError(f"{path}: invalid scene-linear RGB frame")
    return pixels.astype("f")


def crop(image, bounds):
    height, width = image.shape[:2]
    x1, y1, x2, y2 = (round(a*b) for a, b in zip(bounds, (width,height,width,height)))
    if not (0 <= x1 < x2 <= width and 0 <= y1 < y2 <= height):
        raise ValueError(f"Invalid crop bounds {bounds} for {width}x{height}")
    return image[y1:y2, x1:x2]


def display(linear, exposure):
    rgb = np.maximum(0, linear * exposure)
    graded = rgb * np.array([1.0 + 0.035 * 0.18, 1.0, 1.0 - 0.035 * 0.18])
    graded = (graded - 0.18) * 1.06 + 0.18
    luma = graded @ LUMINANCE
    graded = luma[..., None] + (graded - luma[..., None]) * 0.94
    graded = np.maximum(graded, 0)
    mapped = np.clip(graded*(2.51*graded+.03) / (graded*(2.43*graded+.59)+.14), 0, 1)
    mapped_luma = mapped @ LUMINANCE
    highlight = np.clip((mapped_luma - 0.65) / 0.35, 0, 1)
    desaturate = highlight * highlight * (3 - 2 * highlight) * 0.42
    mapped = np.clip(mapped_luma[..., None] + (mapped - mapped_luma[..., None]) * (1 - desaturate[..., None]), 0, 1)
    return np.where(mapped <= .0031308, 12.92*mapped, 1.055*mapped**(1/2.4)-.055)


def color_error(reference, candidate):
    absolute = np.abs(candidate - reference)
    ref_lum, candidate_lum = reference @ LUMINANCE, candidate @ LUMINANCE
    detail = np.abs(np.diff(candidate_lum, axis=-1) - np.diff(ref_lum, axis=-1))
    stats = {
        "mae": float(absolute.mean()),
        "rmse": float(np.sqrt(np.mean(absolute**2))),
        "p95_pixel_error": float(np.quantile(absolute.max(axis=-1), .95)),
        "luminance_bias": float((candidate_lum-ref_lum).mean()),
        "reference_mean_rgb": reference.reshape(-1, 3).mean(axis=0).tolist(),
        "native_mean_rgb": candidate.reshape(-1, 3).mean(axis=0).tolist(),
    }
    if detail.size:
        stats["horizontal_gradient_error"] = float(detail.mean())
    return stats


def temporal(reference, candidate):
    delta = np.diff(candidate @ LUMINANCE, axis=0)
    expected = np.diff(reference @ LUMINANCE, axis=0)
    return {
        "mean_absolute_delta": float(np.abs(delta).mean()),
        "p95_delta_error": float(np.quantile(np.abs(delta-expected), .95)),
        "mean_delta_error": float(np.abs(delta-expected).mean()),
    }


def telemetry(directory, frames):
    with (directory / "frames.csv").open(newline="") as stream:
        rows = list(csv.DictReader(stream))
    if [int(row["frame"]) for row in rows] != list(range(frames)):
        raise ValueError(f"{directory}: missing or unordered telemetry")
    time = np.array([float(row["render_ms"]) for row in rows])
    if not np.isfinite(time).all() or np.any(time <= 0):
        raise ValueError(f"{directory}: invalid measured render times")
    return {
        "median_render_ms": float(np.median(time)),
        "p95_render_ms": float(np.quantile(time, .95)),
        "peak_metal_allocated_bytes_post_frame": max(int(row["metal_allocated_bytes"]) for row in rows),
        "process_peak_rss_bytes": max(int(row["process_peak_rss_bytes"]) for row in rows),
        "ray_shadow_frames": sum(int(row["shadow_ray"]) for row in rows),
        "active_gi_frames": sum(int(row["gi_active"]) for row in rows),
        "gi_fallback_codes": sorted({int(row["gi_fallback"]) for row in rows}),
    }


def evaluate(root, width, height, frames):
    desc = json.loads((root / "scene.json").read_text())
    bounds = {"frame": [0, 0, 1, 1], **desc["regions"]}
    reference, raw, resolved = (np.stack([hdr(root / pattern.format(i), width, height)
                                          for i in range(frames)]) for pattern in (
        "cycles/{}.exr", "native/{}-raw.rgba16f", "native/{}-resolved.rgba16f"))
    measured_display = np.stack([np.asarray(Image.open(root / f"native/{i}-display.ppm"),
                                             dtype="f")/255 for i in range(frames)])
    expected_display = display(resolved, desc["exposure"])
    display_error = np.abs(measured_display - expected_display)
    images = root / "review"
    images.mkdir(exist_ok=True)
    for label, pixels in (("cycles", display(reference[-1], desc["exposure"])),
                          ("raw", display(raw[-1], desc["exposure"])),
                          ("native", measured_display[-1])):
        Image.fromarray(np.rint(pixels * 255).astype("u1")).save(images / f"{label}.png")
    report = {"regions": {}, "timings": telemetry(root / "native", frames),
              "tonemap_max_error_levels": float(display_error.max()*255)}
    moving = frames > 1
    if moving:
        hold = np.stack([hdr(root / f"hold/{i}-resolved.rgba16f", width, height)
                         for i in range(frames)])
        hold_raw = np.stack([hdr(root / f"hold/{i}-raw.rgba16f", width, height)
                             for i in range(frames)])
    for label, region in bounds.items():
        ref, current, taa = (np.stack([crop(image, region) for image in stack])
                             for stack in (reference, raw, resolved))
        item = {"raw": color_error(ref, current), "resolved": color_error(ref, taa)}
        if moving:
            item["moving_raw"] = temporal(ref, current)
            item["moving_resolved"] = temporal(ref, taa)
            stationary_ref = np.broadcast_to(ref[0], ref.shape)
            item["stationary_raw"] = temporal(stationary_ref,
                np.stack([crop(image, region) for image in hold_raw]))
            item["stationary_resolved"] = temporal(stationary_ref,
                np.stack([crop(image, region) for image in hold]))
        report["regions"][label] = item
    return report


def inspect_capture(path, width, height, bounds, *, visibility):
    digits = sorted(path.glob("*-raw.rgba16f"), key=lambda p: int(p.name.split("-")[0]))
    images = np.stack([hdr(item, width, height) for item in digits])
    regions = {}
    for label, region in bounds.items():
        rgb = np.stack([crop(image, region) for image in images])
        lum = rgb @ LUMINANCE
        regions[label] = {"mean_rgb": rgb.reshape(-1, 3).mean(axis=0).tolist(),
                          "p05_luminance": float(np.quantile(lum, .05)),
                          "p95_luminance": float(np.quantile(lum, .95))}
        if len(rgb) > 1:
            regions[label]["stationary_mean_delta"] = float(np.abs(np.diff(lum, axis=0)).mean())
        if visibility:
            regions[label]["fraction_shadowed"] = float(np.mean(lum < .5))
    return regions
