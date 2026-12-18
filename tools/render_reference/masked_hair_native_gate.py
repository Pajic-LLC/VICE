"""Neutral Metal masked-hair authoring, coverage, motion, and cascade regression."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from uuid import UUID

import numpy as np
from PIL import Image

from scenes import Fixture, create, sun, uid, values

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "blender_export"))
from stage_material import stage
from stage_meshes import stage as stage_meshes

WIDTH, HEIGHT = 192, 192
VARIANTS = ("static", "camera-motion", "card-motion")


def bundle_for_mask(bundle, mask, name):
    bundle.mkdir(parents=True, exist_ok=True)
    image = bundle / "mask.png"
    shutil.copyfile(mask, image)
    doc_path = bundle / "scene.vice.json"
    if doc_path.is_file():
        doc = json.loads(doc_path.read_text())
    else:
        doc = {"schema": "vice.blender.scene", "version": 1, "materials": {name: {}}, "warnings": []}
    doc["images"] = {**doc.get("images", {}), "authored-mask": {
        "source": "FILE", "color_space": "sRGB", "files": [{
            "path": image.name, "bytes": image.stat().st_size,
            "sha256": hashlib.sha256(image.read_bytes()).hexdigest(),
        }],
    }}
    doc_path.write_text(json.dumps(doc))


def mapping(mode, name, **changes):
    return {"id": uid("mat/" + name), "surface": mode, "uv": "Strands",
            "roughness": .55, "base_factor": [.18, .18, .18, 1],
            "channels": {"alpha": {"image": "authored-mask", "component": "A"}},
            **changes}


def make(case, path, mode):
    if case == "coverage":
        create(path, "coverage", path / "unused")
        f_assets = path / "assets"
        mask = f_assets / "textures" / "stripes.png"
        (f_assets / "materials" / "mask.vmat").unlink()
    else:
        f = Fixture(path, "Neutral shadow receiver", (0, 4.8, 0), -90, "black",
                    50, 30, lights=[sun(-53, 1.5, (1, 1, 1))])
        ground = f.material("ground", (.58, .58, .58, 1))
        f.floor(ground, x0=-2, x1=2, z0=-2, z1=2)
        f.materials["mask"] = {}
        f.quad("alpha", "mask", [(-.62, .78, .55), (.62, .78, .55),
                                 (.62, .78, -.30), (-.62, .78, -.30)])
        f.finish()
        f_assets = f.assets
        mask = path / "banded.png"
        texels = np.full((128, 128, 4), 220, dtype="u1")
        texels[:, :, 3] = np.where(np.arange(128) % 28 < 13, 255, 0)
        Image.fromarray(texels).save(mask)
    bundle = path / "author"
    bundle_for_mask(bundle, mask, "mask")
    stage(bundle, f_assets, "mask", mapping(mode, "mask"))
    return path / "reference.viceproj"


def run(args, log, env=None):
    process = subprocess.run(list(map(str, args)), capture_output=True, env=env)
    log.write_bytes(process.stdout + b"\n" + process.stderr)
    if process.returncode:
        raise RuntimeError(f"{log}: {log.read_text(errors='replace')[-1500:]}")
    return process.stdout


def cook(vice, project):
    return json.loads(run([vice, "project", "build", project], project.parent / "cook.log"))["data"]


def capture(renderer, cooked, out, *, mode="static", view=0):
    env = {**os.environ, "VICE_GAMEPLAY_RENDER_PROFILE": "standard",
           "VICE_REFERENCE_DISABLE": "ao,gi,reflections"}
    env.pop("VICE_REFERENCE_MASK_PROBE_OBJECT", None)
    if mode == "card-motion":
        env["VICE_REFERENCE_MASK_PROBE_OBJECT"] = str(uid("object/alpha"))
    step = .013 if mode == "camera-motion" else 0
    count = 8 if view == 0 else 1
    out.mkdir()
    run([renderer, cooked["runtime_manifest"], cooked["runtime_content_root"], out,
         WIDTH, HEIGHT, 5, count, step, 1, view], out / "render.log", env)
    return read_frames(out, count, "raw")


def read_frames(out, count, kind):
    rows = []
    for i in range(count):
        with (out / f"{i}-{kind}.rgba16f").open("rb") as frame:
            assert tuple(map(int, frame.readline().split()[:2])) == (WIDTH, HEIGHT)
            rows.append(np.frombuffer(frame.read(), "<f2").reshape(HEIGHT, WIDTH, 4).astype(float))
    return np.stack(rows)


def visibility_gate(args):
    paths = {kind: make("shadow", args.out / kind, surface)
             for kind, surface in (("hair", "masked_hair_cards"), ("leaf", "masked_foliage"))}
    projects = {key: cook(args.vice, value) for key, value in paths.items()}
    hair = capture(args.after, projects["hair"], args.out / "hair-shadow", view=6)[0]
    leaf = capture(args.after, projects["leaf"], args.out / "leaf-shadow", view=6)[0]
    without_routing = capture(args.before, projects["hair"], args.out / "without-masked-route", view=6)[0]
    # Ground pixels only. The hair card publishes non-zero coverage separately.
    ground = (hair[:, :, 3] == 0) & (leaf[:, :, 3] == 0) & (without_routing[:, :, 3] == 0)
    np.testing.assert_array_equal(hair[:, :, 0][ground], leaf[:, :, 0][ground])
    gained = ground & (without_routing[:, :, 0] - hair[:, :, 0] > .2)
    assert np.count_nonzero(gained) >= 15, "Hair cards are not routed into the cascaded mask"
    ys, xs = np.nonzero(gained)
    crop = hair[ys.min():ys.max()+1, xs.min():xs.max()+1]
    lit = (crop[:, :, 0] > .8) & (crop[:, :, 3] == 0)
    assert np.count_nonzero(lit) >= 15, "Hair silhouette became a solid card shadow"
    print("PASS directional mask:", int(gained.sum()), "shadowed ground pixels and", int(lit.sum()),
          "visible gaps inside its footprint; ground matches existing foliage cascades", flush=True)


def coverage_gate(args):
    f = args.out / "coverage"
    projects = {kind: make("coverage", f / kind, surface)
                for kind, surface in (("old", "masked_foliage"), ("leaf", "masked_foliage"),
                                      ("hair", "masked_hair_cards"))}
    shutil.copyfile(args.baseline / "assets/shaders/vice_surface_v3.hlsl",
                    f / "old" / "assets/shaders/vice_surface_v3.hlsl")
    cooked = {key: cook(args.vice, path) for key, path in projects.items()}
    for mode in VARIANTS:
        old = capture(args.before, cooked["old"], f / f"{mode}-baseline", mode=mode)
        leaf = capture(args.after, cooked["leaf"], f / f"{mode}-leaf", mode=mode)
        hair = capture(args.after, cooked["hair"], f / f"{mode}-hair", mode=mode)
        np.testing.assert_array_equal(leaf, old)
        np.testing.assert_array_equal(hair[:, :, :, 3], leaf[:, :, :, 3])
        assert np.all(np.isfinite(hair)) and np.count_nonzero(hair[:, :, :, 3] > .25) > 25
        wires = (slice(None), slice(60, 113), slice(48, 84))
        np.testing.assert_array_equal(hair[wires], leaf[wires])
        resolved = {name: read_frames(f / f"{mode}-{name}", len(old), "resolved")
                    for name in ("baseline", "leaf", "hair")}
        np.testing.assert_array_equal(resolved["leaf"], resolved["baseline"])
        np.testing.assert_array_equal(resolved["hair"][wires], resolved["leaf"][wires])
        if mode == "card-motion":
            assert np.count_nonzero(abs(hair[3,:,:,3]-hair[2,:,:,3]) > .25) > 25
        print(f"PASS {mode} mask coverage; stock foliage, opaque-wire pixels, and moving alpha match", flush=True)


def optics_gate(args):
    if args.strands is None:
        return
    angles = []
    axes = ("u_horizontal", "u_vertical", "collapsed")
    for axis in (key for key in axes if (args.strands / key).is_dir()):
        path = args.out / ("aligned-" + axis)
        f = Fixture(path, "Authored strand UV", (0,0,3.4), 0, "black",
                    lights=[sun(28, 1.5, (1,1,1))])
        f.materials["Ribbon"] = {}
        f.finish()
        author = path / "author"
        shutil.copytree(args.strands / axis, author)
        mask = path / "border.png"
        texels = np.zeros((64,64,4), dtype="u1")
        texels[5:59,5:59,3] = 255
        Image.fromarray(texels).save(mask)
        bundle_for_mask(author, mask, "Ribbon")
        authored = mapping("masked_hair_cards", "Ribbon")
        try:
            staged = stage_meshes(author, f.assets, {"Ribbon": authored}, UUID(uid("hair/namespace")), "dense")
        except ValueError as error:
            if axis != "collapsed" or "nondegenerate +U strand chart" not in str(error):
                raise
            print("PASS collapsed Blender strand chart rejected", flush=True)
            continue
        if axis == "collapsed":
            raise AssertionError("A collapsed Blender strand chart was accepted")
        mesh = staged["meshes"][0]["primitives"][0]["chunks"][0]["id"]
        stage(author, f.assets, "Ribbon", authored)
        file = f.assets / "worlds/scene.vworld"
        lines = file.read_text().splitlines()
        lines.insert(3, f"resource {mesh}")
        lines.append(f"entity {uid('hair/swatch')} spatial 0 0 0 1 resource render_mesh {mesh} resource render_material {uid('mat/Ribbon')}")
        file.write_text("\n".join(lines) + "\n")
        spec = capture(args.after, cook(args.vice, path / "reference.viceproj"), path / "spec", view=5)
        angles.append(spec[0, 94:99,94:99,:3].mean())
    assert max(angles) > min(angles) * 1.35 > 0
    print("PASS Blender strand UV through static staging, cooking and Metal specular:", angles, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("vice", "before", "after", "baseline", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    fixtures = parser.add_mutually_exclusive_group()
    fixtures.add_argument("--strands", type=Path, help="Optional prepared neutral Blender ribbon packages")
    fixtures.add_argument("--blender", type=Path, help="Generate neutral tangent fixtures using headless Blender")
    parser.add_argument("--only", choices=("visibility", "coverage", "optics"))
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    if args.blender is not None and args.only in (None, "optics"):
        args.strands = args.out / "optics-author"
        run([args.blender, "--background", "--factory-startup", "--python-exit-code", "1", "--python",
             Path(__file__).with_name("masked_hair_blender_fixture.py"), "--", args.strands],
            args.out / "blender.log")
    for case, run_gate in (("visibility", visibility_gate), ("coverage", coverage_gate), ("optics", optics_gate)):
        if args.only is None or args.only == case:
            run_gate(args)


if __name__ == "__main__":
    main()
