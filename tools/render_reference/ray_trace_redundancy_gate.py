"""A/B exact native AO/GI shader changes on one immutable neutral cooked world.

Use a host and CLI built from the previous canonical engine revision; candidate
AO/GI shader sources default to the current checkout. Both variants share the
same host, resources, camera and sampling settings. This tool never modifies
either source tree or a game. It requires a fresh --work directory.
"""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess

import numpy as np
from scenes import Fixture, ROOT


SHADERS = {
    "ao": ("ambient_occlusion", "vice_ray_ambient_occlusion_cs"),
    "gi": ("diffuse_gi", "vice_ray_diffuse_gi_interleaved_cs"),
}
FILES = ("shader.vice.json", "shader.dxil", "shader.metallib")


def fingerprint(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def package_name(name):
    h = 14695981039346656037
    for c in name.encode():
        h = ((h ^ c) * 1099511628211) & ((1 << 64) - 1)
    return f"{h:016x}"


def fixture(root):
    f = Fixture(root, "vice-neutral-ray-work", (0., 4.8, 0.), -90, "day", 46.)
    base = f.material("matte", (.36, .36, .36, 1), .8)
    ob = f.material("occluder", (.18, .42, .28, 1), .85)
    f.floor(base, y=0, x0=-3, x1=3, z0=-2, z1=2)
    for i, x in enumerate((-1.9, -1.1, -.25, .7, 1.5)):
        for j, z in enumerate((-.85, .05, .95)):
            bottom = .45 if (i+j) % 4 == 0 else 0.
            f.boxes(f"post_{i}_{j}", ob, [((x-.15, bottom, z-.09),
                                           (x+.15, bottom+.3+(i % 3)*.05, z+.09))])
    # Receiver depth discontinuities, slopes, sky, grounded and floating contacts.
    f.quad("ramp", base, [(-2.1, .1, 1.4), (-1.2, .4, 1.4),
                          (-1.2, .4, 1.8), (-2.1, .1, 1.8)])
    f.finish()


def read_image(path, w, h):
    with path.open("rb") as stream:
        if tuple(map(int, stream.readline().split())) != (w, h, 0):
            raise ValueError("Wrong neutral HDR readback extent")
        image = np.fromfile(stream, "<f2").astype(np.float32).reshape(h, w, 4)
    if not np.isfinite(image).all():
        raise ValueError("Non-finite neutral HDR pixels")
    return image


def compare_images(a, b, view):
    if a.shape != b.shape or a.ndim != 3 or a.shape[2] != 4:
        raise ValueError("A/B image dimensions differ")
    if not (np.isfinite(a).all() and np.isfinite(b).all()):
        raise ValueError("Non-finite neutral HDR pixels")
    d = abs(a[:, :, :3] - b[:, :, :3])
    maximum, count = float(d.max()), int(np.count_nonzero(d))
    if view == 9:
        if float(a[:, :, :3].max()) < .1 or float(a[:, :, :3].min()) > .99:
            raise ValueError("Vacuous ambient-occlusion image")
        # Reordering the AO position arithmetic can differ by one half-float
        # rounding step. Do not allow a widespread change hidden by averages.
        if maximum > .00048828125 or count > d.size * .0001:
            raise ValueError("AO differs beyond isolated half-float rounding")
    elif maximum != 0.0 or float(a[:, :, :3].max()) < .01:
        raise ValueError("GI/beauty must be nonvacuous and RGB pixel-identical")
    return dict(changed_rgb_components=count, max_abs=maximum,
                mean_abs=float(d.mean()), p99=float(np.quantile(d, .99)))


def prove_identity(rows, profile, count):
    if len(rows) != count:
        raise ValueError("Capture count changed")
    for i, row in enumerate(rows):
        expected = dict(frame=str(i), presentation_profile=profile, shadow_ray="0", gi_active="1")
        if any(row.get(k) != v for k, v in expected.items()):
            raise ValueError("Expected active native GI and cascaded profile, not fallback")
        if int(row["ray_instances"]) < 17:
            raise ValueError("Neutral ray-scene geometry missing")
        pos = np.array([float(row[f"camera_{a}"]) for a in "xyz"])
        rot = np.array([float(row[f"camera_q{a}"]) for a in "xyzw"])
        q = np.array([-np.sqrt(.5), 0., 0., np.sqrt(.5)])
        if not (np.linalg.norm(pos - [0., 4.8, 0.]) < .001 and
                min(np.linalg.norm(rot-q), np.linalg.norm(rot+q)) < .001):
            raise ValueError("Native camera differs from authored fixture")
    # Explicitly pair the workload identity, not ray execution wall time.
    fields = ("world_ticks", "ray_instances", "resident_instances", "cluster_candidates",
              "legacy_color_draws", "camera_x", "camera_y", "camera_z",
              "camera_qx", "camera_qy", "camera_qz", "camera_qw")
    return [tuple(row[field] for field in fields) for row in rows]


def replace_shader(runtime, cooked, name):
    folder = package_name("vice_runtime_ray_" + name)
    paths = list((runtime / "content").glob(f"*/runtime-shaders/{folder}/shader.vice.json"))
    if len(paths) != 1:
        raise ValueError("Missing unique packaged baseline shader")
    old = paths[0].parent
    before = json.loads(paths[0].read_text())
    after = json.loads((cooked / FILES[0]).read_text())
    if before["entry_point"] != after["entry_point"] or before["stage"] != after["stage"]:
        raise ValueError("Candidate changed shader entry point or stage")
    if fingerprint(old / FILES[1]) == fingerprint(cooked / FILES[1]):
        raise ValueError("Baseline and candidate shader are identical")
    for name in FILES:
        shutil.copyfile(cooked / name, old / name)


def same_content(original, other, expected_count):
    files = {x.relative_to(original) for x in original.rglob("*") if x.is_file()}
    if files != {x.relative_to(other) for x in other.rglob("*") if x.is_file()}:
        raise ValueError("A/B content file sets differ")
    changed = [x for x in files if fingerprint(original / x) != fingerprint(other / x)]
    if len(changed) != expected_count or not all("runtime-shaders" in x.parts for x in changed):
        raise ValueError("Unexpected non-shader content delta")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vice", type=Path, required=True)
    parser.add_argument("--capture", type=Path, required=True)
    parser.add_argument("--shader-cooker", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--shader-root", type=Path, default=ROOT / "assets/shaders")
    parser.add_argument("--timing", action="store_true", help="Also run bracketed neutral 720p timing")
    args = parser.parse_args()
    root = args.work.resolve()
    root.mkdir(parents=True, exist_ok=False)
    env = {k: v for k, v in os.environ.items()
           if not k.startswith(("VICE_REFERENCE_", "VICE_GAMEPLAY_", "VICE_METAL_PASS_PROFILE"))}
    fixture(root / "world")
    cook = subprocess.run([str(args.vice.resolve()), "project", "build",
                           str(root / "world/reference.viceproj")],
                          env=env, capture_output=True, text=True, check=True)
    (root / "cook.log").write_text(cook.stdout + cook.stderr)
    runtime = Path(json.loads(cook.stdout)["data"]["runtime_manifest"]).parent.resolve()
    if not runtime.is_relative_to(root):
        raise ValueError("Expected isolated cooked runtime")
    cooked = {}
    for key, (name, entry) in SHADERS.items():
        output = root / name
        source = args.shader_root / f"vice_ray_{name}.hlsl"
        log = subprocess.run([str(args.shader_cooker.resolve()), "--input", str(source.resolve()),
                              "--output", str(output), "--entry", entry, "--stage", "compute",
                              "--target", "metal", "--shader-model", "6.6"],
                             env=env, check=True, text=True, capture_output=True)
        (root / (name + ".log")).write_text(log.stdout + log.stderr)
        cooked[key] = output
    modes = ("base", "ao", "gi", "both")
    for mode in modes:
        destination = root / ("runtime-" + mode)
        shutil.copytree(runtime, destination)
        keys = ("ao", "gi") if mode == "both" else (mode,) if mode != "base" else ()
        for key in keys:
            replace_shader(destination, cooked[key], SHADERS[key][0])
        if mode != "base":
            same_content(root / "runtime-base", destination, len(keys)*len(FILES))

    def native(mode, out, profile, w, h, warm, count, view, timing=False):
        out.mkdir()
        rt = root / ("runtime-" + mode)
        settings = {**env, "VICE_REFERENCE_DISABLE": "reflections,ray-shadows",
                    "VICE_GAMEPLAY_RENDER_PROFILE": profile}
        if timing:
            settings["VICE_METAL_PASS_PROFILE"] = "1"
        cmd = [str(args.capture.resolve()), str(rt / "vice.runtime.viceproj"), str(rt / "content"),
               str(out), str(w), str(h), str(warm), str(count), "0", "1", str(view)]
        if timing:
            cmd += ["--timing-only"]
        with out.with_suffix(".log").open("w") as log:
            subprocess.run(cmd, env=settings, stdout=log, stderr=subprocess.STDOUT,
                           timeout=60, check=True)
        with (out / "frames.csv").open(newline="") as file:
            rows = list(csv.DictReader(file))
        return rows, prove_identity(rows, profile, count)

    results = []
    for profile in ("balanced", "standard", "quarter"):
        w, h = (481, 301) if profile == "quarter" else (480, 300)
        for view in (9, 7, 0):
            a = root / f"{profile}-view{view}-base"
            b = root / f"{profile}-view{view}-both"
            _, ai = native("base", a, profile, w, h, 32, 1, view)
            _, bi = native("both", b, profile, w, h, 32, 1, view)
            if ai != bi:
                raise ValueError("A/B workload identity differs")
            score = compare_images(read_image(a / "0-raw.rgba16f", w, h),
                                   read_image(b / "0-raw.rgba16f", w, h), view)
            results.append(dict(profile=profile, view=view, **score))
    (root / "quality.json").write_text(json.dumps(results, indent=2, allow_nan=False) + "\n")
    print("PASS: nine actual AO/GI/beauty readbacks across balanced, standard and odd-sized quarter")
    if args.timing:
        timings = []
        identities = None
        for i, mode in enumerate(("base", "ao", "gi", "both", "both", "gi", "ao", "base")):
            output = root / f"timing-{i}-{mode}"
            rows, ident = native(mode, output, "balanced", 1280, 720, 20, 36, 0, True)
            if identities is not None and identities != ident:
                raise ValueError("Timing workload identity changed")
            identities = ident
            entries = [x.split("\t") for x in output.with_suffix(".log").read_text().splitlines()
                       if x.startswith("VICE_METAL_PASS\t")]
            def median(name):
                values = [float(x[3]) for x in entries if x[2] == name]
                if len(values) < 36 or not np.isfinite(values[-36:]).all():
                    raise ValueError(f"Missing native measured pass: {name}")
                return float(np.median(values[-36:]))
            timings.append(dict(mode=mode, ao_ms=median("VICE Runtime ray ambient-occlusion visibility"),
                                gi_ms=median("VICE Runtime raw diffuse GI"),
                                gpu_ms=float(np.median([float(x["gpu_ms"]) for x in rows]))))
        (root / "timing.json").write_text(json.dumps(timings, indent=2, allow_nan=False) + "\n")
        print("Timing measurements are neutral evidence, not a game-FPS claim.")


if __name__ == "__main__":
    main()
