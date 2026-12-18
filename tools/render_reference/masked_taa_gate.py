"""Native Metal alpha-edge, disocclusion and opaque-wire regression."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

import numpy as np

from scenes import create, uid

WIDTH, HEIGHT = 192, 108
LUMA = np.array([.2126, .7152, .0722])
REGIONS = {"wires": (slice(43, 63), slice(64, 89)), "mask": (slice(43, 63), slice(104, 128))}
CASES = {"moving": (8, 12, ".013", False), "steady": (24, 0, "0", False),
         "disoccluding": (10, 12, "0", True)}


def metrics(frames, reference):
    return {
        "L1": round(float(np.mean(abs(frames - reference))), 6),
        "delta_L1": round(float(np.mean(abs(np.diff(frames, axis=0)
                                             - np.diff(reference, axis=0)))), 6),
    }


def sample(args, build, label, scale, taa, count, warm, step, object_moving):
    width, height = WIDTH * scale, HEIGHT * scale
    images = []
    env = {**os.environ, "VICE_GAMEPLAY_RENDER_PROFILE": "standard",
           "VICE_REFERENCE_DISABLE": "gi,ray-shadows" + ("" if taa else ",taa")}
    env.pop("VICE_REFERENCE_MASK_PROBE_OBJECT", None)
    if object_moving:
        env["VICE_REFERENCE_MASK_PROBE_OBJECT"] = str(uid("object/alpha"))
    cap = args.after if label == "candidate" else args.before
    with tempfile.TemporaryDirectory(dir=args.output, prefix=f"{label}-") as temp:
        out = Path(temp)
        subprocess.run([cap, build["runtime_manifest"], build["runtime_content_root"],
                        out, str(width), str(height), str(warm), str(count), str(step), "1", "0"],
                       env=env, stdout=subprocess.DEVNULL, check=True)
        for i in range(count):
            with (out / f"{i}-resolved.rgba16f").open("rb") as inp:
                if tuple(map(int, inp.readline().split()[:2])) != (width, height):
                    raise ValueError("Unexpected native readback dimensions")
                frame = np.fromfile(inp, "<f2").reshape(height, width, 4).astype("f")
            images.append(frame.reshape(HEIGHT, scale, WIDTH, scale, 4).mean(axis=(1, 3)))
    images = np.stack(images)
    return images[:, :, :, :3] @ LUMA, images[:, :, :, 3]


def run(args):
    args.output.mkdir(parents=True, exist_ok=False)
    fixture = args.output / "coverage"
    create(fixture, "coverage", args.output / "unused-cache")
    build = json.loads(subprocess.check_output(
        [args.vice, "project", "build", fixture / "reference.viceproj"], text=True))["data"]
    results = {}
    for key, controls in CASES.items():
        reference, coverage = sample(args, build, "reference", 4, False, *controls)
        cleared = {}
        if key == "disoccluding":
            cleared = {i: (coverage[i - 1] > .45) & (coverage[i] < .10) for i in (3, 5)}
            assert all(pixels.sum() > 10 for pixels in cleared.values()), "Fixture did not reveal the back surface"
        results[key] = case = {}
        original_alpha = original_wires = None
        for mode in ("no_taa", "original", "candidate"):
            observed, alpha = sample(args, build, mode, 1, mode != "no_taa", *controls)
            y, x = REGIONS["wires"]
            if mode == "original":
                original_alpha, original_wires = alpha, observed[:, y, x]
            elif mode == "candidate":
                assert np.array_equal(alpha, original_alpha), "TAA changed coverage"
                assert np.array_equal(observed[:, y, x], original_wires), "TAA changed opaque-wire pixels"
            selected = {name: metrics(observed[:, y, x], reference[:, y, x])
                        for name, (y, x) in REGIONS.items()}
            if key == "steady":
                y, x = REGIONS["mask"]
                selected.update({f"mask_f{a}-{b}": metrics(observed[a:b, y, x], reference[a:b, y, x])
                                 for a, b in ((0, 4), (16, 24))})
            for i, pixels in cleared.items():
                residues = np.abs(observed[i:i+2, pixels] - reference[i:i+2, pixels])
                selected[f"cleared_at_{i}"] = {"pixels": int(pixels.sum()),
                                              "frame0": round(float(residues[0].mean()), 6),
                                              "frame1": round(float(residues[1].mean()), 6)}
            case[mode] = selected
            print(key, mode, selected, flush=True)

        original, candidate = case["original"], case["candidate"]
        for metric in ("L1", "delta_L1"):
            assert candidate["mask"][metric] < original["mask"][metric] * .95, f"{key}: {metric} not improved"
        if key == "steady":
            assert candidate["mask_f16-24"]["L1"] < candidate["mask_f0-4"]["L1"], "History failed to converge"
        for i in cleared:
            for frame in ("frame0", "frame1"):
                ck = f"cleared_at_{i}"
                assert candidate[ck][frame] <= original[ck][frame] + .0002, "Revealed pixels retain a trail"
    (args.output / "measurements.json").write_text(json.dumps(results, indent=2) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, epilog=
        "Both native capture executables must include the coverage-probe fixture hook.")
    parser.add_argument("--vice", type=Path, required=True)
    parser.add_argument("--before", type=Path, required=True)
    parser.add_argument("--after", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    run(parser.parse_args())
