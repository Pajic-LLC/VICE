"""Verify approved, fixed-input native gameplay evidence for a presentation build."""
import argparse
import hashlib
import json
from math import isfinite
from pathlib import Path
import re

from PIL import Image, ImageChops


REQUIRED_REVIEWS = ("visible-assets","materials-and-light","tyler-and-npcs",
                    "commercial-interiors","vegetation","gameplay-rendering")


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def check_approval(review, build_sha256, baseline_path, required):
    if review.get("version") != 1:
        raise ValueError("A version 1 presentation review is required")
    if not review.get("reviewer") or not review.get("approval_reference"):
        raise ValueError("A named visual approval and its review reference are required")
    if review.get("build_sha256") != build_sha256:
        raise ValueError("Visual approval belongs to a different build")
    if review.get("baseline_sha256") != digest(baseline_path / "capture.json"):
        raise ValueError("Visual approval belongs to a different baseline")
    items = review.get("reviews", {})
    for name in required:
        item = items.get(name, {})
        if item.get("status") != "approved" or not item.get("evidence"):
            raise ValueError(f"Presentation review pending: {name}")


def image_stats(previous, current, bounds):
    size = previous.size
    if current.size != size:
        raise ValueError("Capture dimensions differ")
    scale = (size[0], size[1], size[0], size[1])
    box = tuple(round(value * axis) for value, axis in zip(bounds, scale, strict=True))
    if not (0 <= box[0] < box[2] <= size[0] and 0 <= box[1] < box[3] <= size[1]):
        raise ValueError(f"Invalid normalized image region: {bounds}")
    difference = ImageChops.difference(previous.crop(box).convert("RGB"), current.crop(box).convert("RGB"))
    histogram = difference.histogram()
    count = difference.width * difference.height * 3
    return {
        "mean_error": sum((i % 256) * n for i, n in enumerate(histogram)) / (255 * count),
        "fraction_over_24_levels": sum(n for i,n in enumerate(histogram) if i % 256 > 24) / count,
    }


def motion_delta(reference, candidate, regions):
    results = {name:0.0 for name in regions}
    for (before, after), (start, end) in zip(zip(reference,reference[1:]),
                                             zip(candidate,candidate[1:]),strict=True):
        motion = ImageChops.difference(before.convert("L"),after.convert("L"))
        change = ImageChops.difference(start.convert("L"),end.convert("L"))
        for name, bounds in regions.items():
            measured = image_stats(motion,change,bounds)["mean_error"]
            results[name] = max(results[name],measured)
    return results


def checked_frame(folder, filename, checksum, expected_size):
    path = folder/filename
    if digest(path) != checksum:
        raise ValueError(f"{filename}: image differs from its capture receipt")
    with Image.open(path) as image:
        if list(image.size) != expected_size:
            raise ValueError(f"{filename}: rendered image size differs")
        return image.convert("RGB")



def compare(spec, baseline_path, candidate_path):
    if spec.get("version") != 1 or not spec.get("views"):
        raise ValueError("A version 1 gameplay gate with named views is required")
    if spec.get("motion_frames",0) < 2 or "motion_error" not in spec["limits"]:
        raise ValueError("Presentation requires a motion window and a temporal error limit")
    baseline = read(baseline_path / "capture.json")
    candidate = read(candidate_path / "capture.json")
    for capture in (baseline, candidate):
        if capture.get("version") != 1 or capture.get("profile") != "standard":
            raise ValueError("Only native standard-profile gameplay is presentation evidence")
        if set(capture.get("frames", {})) != set(spec["views"]):
            raise ValueError("Capture is missing required presentation views")
    for field in ("renderer_contract", "size", "backend", "routes", "exposure"):
        if field not in baseline or baseline[field] != candidate.get(field):
            raise ValueError(f"Capture protocol differs: {field}")
    for field in ("size", "backend", "exposure"):
        if candidate[field] != spec[field]:
            raise ValueError(f"Unexpected presentation setting: {field}")

    result = {}
    failures = []
    if "max_p95_render_ms" in spec:
        budget = spec["max_p95_render_ms"]
        if not isinstance(budget, (int, float)) or isinstance(budget, bool) or not isfinite(budget) or budget <= 0:
            raise ValueError("Invalid 95th-percentile render time budget")
        for route in sorted({view["route"] for view in spec["views"].values()}):
            elapsed = candidate.get("timings", {}).get(route, {}).get("p95_render_ms")
            if elapsed is None or not isfinite(elapsed) or elapsed <= 0:
                failures.append(f"{route}: missing valid P95 render time")
            elif elapsed > budget:
                failures.append(f"{route}: P95 render time {elapsed:.2f} ms exceeds {budget:.2f} ms")
    for name, view in spec["views"].items():
        if not re.fullmatch(r"[a-z0-9-]+", name):
            raise ValueError(f"Invalid view name: {name}")
        a, b = (capture["frames"][name] for capture in (baseline,candidate))
        if a["tick"] != view["tick"] or b["tick"] != view["tick"]:
            raise ValueError(f"{name}: simulation ticks do not match")
        for frame in (a, b):
            if frame.get("route") != view["route"] or not frame.get("gi_active"):
                raise ValueError(f"{name}: route or active diffuse GI differs")
            if view.get("ray_shadow") and not frame.get("ray_shadow"):
                raise ValueError(f"{name}: expected ray-traced directional shadows")
        if not a.get("sky") or a["sky"] != b.get("sky"):
            raise ValueError(f"{name}: sky profile differs")
        qa, qb = a["camera_quaternion"], b["camera_quaternion"]
        dot = abs(sum(x*y for x,y in zip(qa,qb,strict=True)))
        if not isfinite(dot) or abs(dot-1) > .0005:
            raise ValueError(f"{name}: camera orientation differs")
        distance = max(abs(x-y) for x,y in zip(a["camera_xyz"],b["camera_xyz"],strict=True))
        if not isfinite(distance) or distance > .06:
            raise ValueError(f"{name}: camera position differs by {distance:.3f} metres")
        regions = {"frame": [0,0,1,1], **view.get("regions", {})}
        sequences = []
        for folder, frame in ((baseline_path,a),(candidate_path,b)):
            sequence = []
            motion = frame.get("motion_sha256",[])
            if len(motion) != spec["motion_frames"]-1:
                raise ValueError(f"{name}: native motion samples are missing")
            for index, checksum in enumerate(motion):
                sequence.append(checked_frame(folder,f"{name}-motion-{index}.png",checksum,spec["size"]))
            sequence.append(checked_frame(folder,f"{name}.png",frame["image_sha256"],spec["size"]))
            sequences.append(sequence)
        drift = motion_delta(*sequences,regions)
        result[name] = {}
        for region, bounds in regions.items():
            measured = image_stats(sequences[0][-1],sequences[1][-1],bounds)
            measured["motion_error"] = drift[region]
            result[name][region] = measured
            for metric, limit in spec["limits"].items():
                if not 0 < limit < 1:
                    raise ValueError(f"Invalid metric limit: {metric}")
                if measured[metric] > limit:
                    failures.append(f"{name}/{region}: {metric} {measured[metric]:.4f} > {limit:.4f}")
    return {"ok": not failures, "failures": failures, "views": result}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("spec","baseline","candidate","review","report"):
        parser.add_argument(f"--{name}",type=Path,required=True)
    args = parser.parse_args()
    spec = read(args.spec)
    candidate = read(args.candidate / "capture.json")
    report = compare(spec,args.baseline,args.candidate)
    args.report.write_text(json.dumps(report,indent=2) + "\n",encoding="utf-8")
    required = dict.fromkeys((*REQUIRED_REVIEWS,*spec.get("required_reviews",())))
    check_approval(read(args.review),candidate["build_sha256"],args.baseline,required)
    if not report["ok"]:
        raise SystemExit("\n".join(report["failures"]))


if __name__ == "__main__":
    main()
