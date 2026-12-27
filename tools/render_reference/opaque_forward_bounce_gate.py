"""Qualify opt-in ordinary forward diffuse-bounce without game content (Metal/DX12).

Run --phase cook first; the staged projects can then be captured in a separate
GPU window. The stock and candidate materials use the same binary and ordinary
GGX/Lambert parameters. Record the actual linear HDR pixels, not screenshots.
"""
import argparse
import csv
import os
import json
import statistics
from pathlib import Path
import subprocess

import numpy as np

from skin_receiver_gi_gate import author, native, WIDTH, HEIGHT


def cook(tools, work, scenario, enabled):
    directory = work / (scenario + ("-receiver" if enabled else "-stock"))
    shader = Path(__file__).resolve().parents[2] / "assets/shaders/vice_surface_v3.hlsl"
    project = author(directory, shader, ordinary=True, hood=scenario == "dark",
                     sky=scenario == "sky", direct=scenario == "sun",
                     bounce=scenario == "red")
    if scenario == "red":
        floor = directory / "assets/materials/floor.vmat"
        text = floor.read_text().splitlines()
        floor.write_text("\n".join("emissive_color 1 0.01 0.01"
                                   if line.startswith("emissive_color ") else line for line in text) + "\n")
    material = directory / "assets/materials/receiver.vmat"
    if enabled:
        original = material.read_text()
        assert original.count("fragment vice_surface_fs") == 1
        material.write_text(original.replace("fragment vice_surface_fs", "fragment vice_opaque_bounce_fs"))
    result = subprocess.run([tools / "vice_cli/vice", "project", "build", project],
                            capture_output=True, text=True, check=True)
    (directory / "cook.json").write_text(result.stdout)


def frame(tools, work, scenario, enabled, view, gi=True, repeat=""):
    directory = work / (scenario + ("-receiver" if enabled else "-stock"))
    staged = json.loads((directory / "cook.json").read_text())["data"]
    out = directory / (("on" if gi else "off") + f"-v{view}" + repeat)
    pixels = native(tools / "render_reference/vice_render_reference", staged, out, view, gi)
    return pixels[:, :, :3].astype(np.float32)


def check(tools, work):
    def both(scenario, view, gi=True):
        return [frame(tools, work, scenario, enabled, view, gi) for enabled in (False, True)]

    albedos = both("red", 1)
    np.testing.assert_array_equal(*albedos)
    mask = np.abs(albedos[0][:, :, 0] - .18) < .005
    assert mask.sum() >= WIDTH * HEIGHT * .08, "Did not see the material in the fixed camera"
    old, received = both("red", 7)
    assert not old[mask].any(), "Raw stock diffuse GI is not the documented negative control"
    rgb = np.quantile(received[mask], .75, axis=0)
    assert rgb[0] > .035 and rgb[0] > 8 * max(rgb[1], rgb[2]), f"No selective red bounce: {rgb}"
    # Ground-facing portion of curved body should receive more than its crown.
    low = float(np.median(received[HEIGHT//2+16:HEIGHT//2+23, WIDTH//2-8:WIDTH//2+8, 0]))
    high = float(np.median(received[HEIGHT//2-23:HEIGHT//2-16, WIDTH//2-8:WIDTH//2+8, 0]))
    assert low > max(.015, 1.2 * high), (low, high)
    _, indirect = both("red", 12)
    np.testing.assert_array_equal(indirect[mask], received[mask])
    colors = both("red", 0)
    assert np.quantile(colors[1][mask, 0] - colors[0][mask, 0], .75) > .035
    # No changes to normals, roughness/metal/AO, direct diffuse, direct
    # specular, or specular IBL. Including a direct/sky source prevents
    # a zero-versus-zero comparison from hiding a skin-wrap regression.
    for scenario, views in (("sun", (2, 3, 4, 5)), ("sky", (10,))):
        for view in views:
            a, b = both(scenario, view)
            np.testing.assert_array_equal(a[mask], b[mask])
            assert np.max(a[mask]) > .0001, (scenario, view)
    for scenario in ("red", "sky"):
        for view in (0, 7, 12):
            a, b = both(scenario, view, False)
            np.testing.assert_array_equal(a, b, err_msg=f"GI-off changed {scenario}/{view}")
    for view in (0, 7):
        a, b = both("dark", view)
        assert np.max(a[mask]) < .00001 and np.max(b[mask]) < .00001, "Created energy in darkness"
    report = dict(schema=1, width=WIDTH, height=HEIGHT, masked_pixels=int(mask.sum()),
                  warm_frames=48, bounce_p75_rgb=rgb.tolist(), lower_red=low, upper_red=high)
    (work / "measurements.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report))


def verify_rejections(tools, work):
    """Only the explicit stock-vertex, opaque V3 pair may bind the two images."""
    shader = Path(__file__).resolve().parents[2] / "assets/shaders/vice_surface_v3.hlsl"
    cli = tools / "vice_cli/vice"
    for kind in ("unpaired", "wrong-vertex", "blended", "stock-with-bindings"):
        directory = work / ("reject-" + kind)
        project = author(directory, shader, ordinary=True)
        material = directory / "assets/materials/receiver.vmat"
        text = material.read_text().replace("fragment vice_surface_fs", "fragment vice_opaque_bounce_fs")
        source = directory / "assets/shaders/vice_surface_v3.hlsl"
        if kind == "unpaired":
            code = source.read_text()
            check = "if (skin_receiver_guide.Load(pixel).w >= -.5) return shaded;"
            assert code.count(check) == 1
            source.write_text(code.replace(check, ""))
        if kind == "blended":
            text = text.replace("vice-render-material 3", "vice-render-material 5")
        if kind == "wrong-vertex":
            source.write_text(source.read_text().replace("vice_surface_vs(", "custom_receiver_vs("))
            text = text.replace("vertex vice_surface_vs", "vertex custom_receiver_vs")
        if kind == "stock-with-bindings":
            code = source.read_text().replace("vice_surface_fs(", "unused_stock_surface_fs(")
            source.write_text(code.replace("vice_opaque_bounce_fs(", "vice_surface_fs("))
            text = text.replace("fragment vice_opaque_bounce_fs", "fragment vice_surface_fs")
        material.write_text(text)
        proc = subprocess.run([cli, "project", "build", project], capture_output=True, text=True)
        response = json.loads(proc.stdout)
        assert not response["ok"] and "paired t30/t31 receiver inputs" in proc.stdout, (kind, response)


def profile(tools, work):
    """Bounded reference-scene timing. Not a game FPS claim."""
    env = {**os.environ, "VICE_GAMEPLAY_RENDER_PROFILE": "balanced", "VICE_REFERENCE_DISABLE": "taa"}
    runs = []
    for iteration, variant in enumerate(("stock", "receiver", "receiver", "stock")):
        case = work / ("red-" + variant)
        stage = json.loads((case / "cook.json").read_text())["data"]
        out = work / f"timing-{iteration}-{variant}"
        out.mkdir()
        result = subprocess.run([tools / "render_reference/vice_render_reference",
                                 stage["runtime_manifest"], stage["runtime_content_root"], out,
                                 str(WIDTH), str(HEIGHT), "48", "21", "0", "1", "0", "--timing-only"],
                                env=env, capture_output=True, text=True, check=True)
        (out / "capture.log").write_text(result.stdout + result.stderr)
        with (out / "frames.csv").open() as f:
            rows = list(csv.DictReader(f))
        assert len(rows) == 21 and all(r["presentation_profile"] == "balanced" and r["gi_active"] == "1" for r in rows)
        run = {"variant": variant}
        for k in ("gpu_ms", "render_ms", "encode_ms", "metal_allocated_bytes"):
            run[k] = statistics.median(float(r[k]) for r in rows)
        runs.append(run)
    (work / "timing.json").write_text(json.dumps(runs, indent=2) + "\n")
    print(json.dumps(runs))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--tools", type=Path, required=True)
    p.add_argument("--work", type=Path, required=True)
    p.add_argument("--phase", choices=("cook", "capture", "timing"), required=True)
    a = p.parse_args()
    if a.phase == "cook":
        a.work.mkdir(parents=True, exist_ok=False)
        for case in ("red", "dark", "sky", "sun"):
            for receiver in (False, True):
                cook(a.tools, a.work, case, receiver)
        verify_rejections(a.tools, a.work)
    elif a.phase == "timing":
        profile(a.tools, a.work)
    else:
        check(a.tools, a.work)


if __name__ == "__main__":
    main()
