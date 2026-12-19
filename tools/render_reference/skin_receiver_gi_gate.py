"""Run the native V3 skin receiver gate without game assets.

Use a stock VICE build and the candidate build, each with Metal and native GI.
The stock shader path must come from the same original checkout as the stock tools.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess

import numpy as np
from PIL import Image

from scenes import Fixture, sun, uid

WIDTH, HEIGHT = 256, 144
CASES = {
    "bounce": dict(bounce=True, sky=False),
    "direct": dict(direct=True, sky=False),
    "sky": dict(sky=True),
    "probe": dict(sky=True, probe=True),
    "dark": dict(sky=False, hood=True),
    "ordinary": dict(sky=True, hood=True, ordinary=True),
    "tilted": dict(bounce=True, sky=False, normal_map=True),
}


def constant_sky(path, rgbe):
    path.write_bytes(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 4 +X 4\n" + bytes(rgbe) * 16)


def author(directory, shader, *, sky=False, bounce=False, direct=False, probe=False,
           hood=False, ordinary=False, normal_map=False):
    f = Fixture(directory, "Skin GI calibration", (0, 1, 5), 0, "black", 40)
    normal = f.texture("tangent", Image.new("RGB", (8, 8), (128, 89, 249))) if normal_map else "flat"
    skin = f.material("receiver", (.18, .18, .18, 1), rough=.53, normal=normal,
                      normal_scale=1 if normal_map else 0)
    f.sphere("neutral-shape", skin, (0, 1, 0), .8)
    floor = f.material("floor", (.72, .72, .72, 1) if bounce else (.32, .32, .32, 1),
                       rough=.8, emission=2 if bounce else 0)
    f.floor(floor, x0=-15, x1=15, z0=-15, z1=4)
    if hood:
        shade = f.material("cover", (.045, .045, .045, 1), rough=.82)
        f.boxes("ceiling", shade, [((-2.4, 2.1, -2.5), (2.4, 2.24, 2.25)),
                                  ((-2.4, 0, -2.5), (2.4, 2.1, -2.35)),
                                  ((-2.4, 0, -2.35), (-2.25, 2.1, 1.2))])
    if direct:
        f.lights = [sun(-75, 1, (1, 1, 1))]
    f.finish()
    (f.assets / "shaders/vice_surface_v3.hlsl").write_bytes(shader.read_bytes())
    receiver = f.assets / "materials/receiver.vmat"
    text = receiver.read_text().replace("vice-render-material 4", "vice-render-material 3")
    text = text.replace("vice_gpu_pbr_surface.hlsl", "vice_surface_v3.hlsl")
    text = text.replace("vice_gpu_pbr_vs", "vice_surface_vs")
    text = text.replace("vice_gpu_pbr_fs", "vice_surface_fs" if ordinary else "vice_skin_fs")
    receiver.write_text(text)
    constant_sky(f.assets / "environment/sky.hdr", (128, 128, 128, 128) if sky else (0, 0, 0, 0))
    if probe:
        local = f.assets / "environment/local.venv"
        constant_sky(f.assets / "environment/local.hdr", (160, 80, 48, 128))
        local.write_text((f.assets / "environment/sky.venv").read_text()
                         .replace(str(uid("environment")), str(uid("environment/local")))
                         .replace("scope global", "scope local")
                         .replace("background_intensity 1", "background_intensity 0")
                         .replace("/sky.hdr", "/local.hdr"))
        world = next((f.assets / "worlds").glob("*.vworld"))
        world.write_text(world.read_text() + f'resource {uid("environment/local")}\n'
            f'entity {uid("local probe")} spatial 0 1 0 1 reflection_probe 2.5 2.5 2.5 0.35 0 enabled'
            f' resource reflection_environment {uid("environment/local")}\n')
    return directory / "reference.viceproj"


def cook(cli, path, shader, config):
    project = author(path, shader, **config)
    run = subprocess.run([cli, "project", "build", project], check=True, capture_output=True, text=True)
    (path / "cook.json").write_text(run.stdout)
    return json.loads(run.stdout)["data"]


def native(capture, built, out, view, enabled=True):
    out.mkdir()
    effects = "taa,reflections,ao" + ("" if enabled else ",gi")
    env = {**os.environ, "VICE_GAMEPLAY_RENDER_PROFILE": "standard", "VICE_REFERENCE_DISABLE": effects}
    with out.with_suffix(".log").open("w") as log:
        subprocess.run([capture, built["runtime_manifest"], built["runtime_content_root"],
                        out, str(WIDTH), str(HEIGHT), "48", "1", "0", "1", str(view)],
                       env=env, check=True, stdout=log, stderr=subprocess.STDOUT)
    with (out / "0-raw.rgba16f").open("rb") as data:
        assert tuple(map(int, data.readline().split())) == (WIDTH, HEIGHT, 0)
        return np.fromfile(data, "<f2").reshape(HEIGHT, WIDTH, 4)


def verify_package_compatibility(capture, before, after, expected, output):
    # The new runtime can still boot a package with the older skin fragment,
    # or a newly cooked fragment when the optional built-in guide is unavailable.
    # Only remove the guide from a freshly generated throwaway fixture.
    staged = Path(after["runtime_manifest"]).parent
    without_guide = output / "stage-without-guide"
    shutil.copytree(staged, without_guide)
    packages = [p.parent for p in without_guide.glob("content/*/runtime-shaders/*/shader.vice.json")
                if "vice_skin_receiver_guide_fs" in p.read_text()]
    assert len(packages) == 1, "Candidate must stage one receiver guide"
    shutil.rmtree(packages[0])
    missing = {"runtime_manifest": without_guide / Path(after["runtime_manifest"]).name,
               "runtime_content_root": without_guide / "content"}
    for mode, built in (("stock-fragment", before), ("guide-absent", missing)):
        for view in (0, 7):
            frame = native(capture, built, output / f"{mode}-{view}", view)
            np.testing.assert_array_equal(frame, expected[view], f"Changed legacy fallback: {mode}/{view}")


def verify_paired_binding_rejected(cli, shader, output):
    project = author(output, shader, bounce=True)
    copied = output / "assets/shaders/vice_surface_v3.hlsl"
    source = copied.read_text()
    check = "if (skin_receiver_guide.Load(pixel).w >= -.5) return shaded;"
    assert source.count(check) == 1
    copied.write_text(source.replace(check, ""))
    result = subprocess.run([cli, "project", "build", project], capture_output=True, text=True)
    (output / "rejected.json").write_text(result.stdout)
    assert not json.loads(result.stdout)["ok"], "Cooker accepted the unpaired skin GI binding"
    assert "paired t30/t31 receiver inputs" in result.stdout, "Unexpected cooker failure"


def verify(cases, fallback):
    old, skin = cases["bounce"]
    mask = np.abs(skin[1][:, :, 0].astype("f") - .18) < .005
    assert not old[7][mask, :3].any(), "Reference must represent the missing V3 bounce path"
    assert np.quantile(skin[7][mask, 0], .75) > .035, "Skin failed to receive visible floor bounce"
    np.testing.assert_array_equal(skin[7][mask], skin[12][mask])
    lower = np.median(skin[7][HEIGHT//2+16:HEIGHT//2+23, WIDTH//2-8:WIDTH//2+8, 0])
    upper = np.median(skin[7][HEIGHT//2-23:HEIGHT//2-16, WIDTH//2-8:WIDTH//2+8, 0])
    assert lower > max(.015, 1.2*upper), "Bounce did not follow the curved receiver normals"

    for name in ("bounce", "dark", "sky", "probe", "direct", "tilted"):
        a, b = cases[name]
        for view in (1, 2, 3, 4, 5, 10):
            np.testing.assert_array_equal(a[view], b[view], f"Changed authored skin input in {name}/{view}")
    for name in ("bounce", "sky", "probe"):
        a, b = fallback[name]
        for view in (0, 7, 8, 10, 12):
            np.testing.assert_array_equal(a[view], b[view], f"Changed GI-disabled output in {name}/{view}")
    a, b = cases["probe"]
    for view in (0, 7, 8, 10, 12):
        np.testing.assert_array_equal(a[view], b[view], f"Changed authored local probe in {view}")
    a, b = cases["ordinary"]
    np.testing.assert_array_equal(a[0], b[0])
    _, b = cases["dark"]
    assert np.max(b[7][mask, :3]) < 1.0e-5, "Dark skin exceeds the FP16 lighting noise floor"
    _, tilt = cases["tilted"]
    n = np.abs(tilt[2][mask, :3].astype("f") - skin[2][mask, :3].astype("f"))
    shift = np.abs(tilt[7][mask, 0].astype("f") - skin[7][mask, 0].astype("f"))
    assert np.median(n.max(axis=1)) > .10 and np.mean(shift) > .002, "Guide did not react to the authored normal map"
    return {"bounce": float(lower), "upper": float(upper), "normal_mapped_response_difference": float(np.mean(shift))}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before-tools", type=Path, required=True)
    parser.add_argument("--before-shader", type=Path, required=True)
    parser.add_argument("--after-tools", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    src = Path(__file__).resolve().parents[2] / "assets/shaders/vice_surface_v3.hlsl"
    arrays, fallback, bounce_builds = {}, {}, []
    for case, config in CASES.items():
        arrays[case], fallback[case] = [], []
        for label, tools, shader in (("before", args.before_tools, args.before_shader),
                                     ("after", args.after_tools, src)):
            path = args.output / f"{case}-{label}"
            built = cook(tools / "vice_cli/vice", path, shader, config)
            if case == "bounce":
                bounce_builds.append(built)
            renderer = tools / "render_reference/vice_render_reference"
            views = (0,) if case == "ordinary" else (0, 1, 2, 3, 4, 5, 7, 8, 10, 12)
            arrays[case].append({view: native(renderer, built, path / f"active-{view}", view) for view in views})
            if case in ("bounce", "sky", "probe"):
                fallback[case].append({view: native(renderer, built, path / f"fallback-{view}", view, False)
                                      for view in (0, 7, 8, 10, 12)})
    report = verify(arrays, fallback)
    verify_package_compatibility(args.after_tools / "render_reference/vice_render_reference",
                                 *bounce_builds, arrays["bounce"][0], args.output)
    verify_paired_binding_rejected(args.after_tools / "vice_cli/vice", src, args.output / "unpaired-binding")
    (args.output / "receiver-measurements.json").write_text(json.dumps(report, indent=2) + "\n")
    print("PASS: native V3 skin receiver, " + json.dumps(report))


if __name__ == "__main__":
    main()
