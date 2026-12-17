"""Generate a native-only side-by-side room-box and geometry glazing fixture."""

import argparse
import json
from pathlib import Path
import sys

from scenes import Fixture, ROOT, sun, uid

sys.path.insert(0, str(ROOT / "tools/blender_export"))
from stage_material import stage


def create(output, sky):
    f = Fixture(output, f"window-room-{sky}", (0.0, 1.4, 6.3), 0,
                "day" if sky == "day" else "black", fov=50,
                lights=[sun(-48)] if sky == "day" else [])
    facade = f.material("facade", (.29, .33, .37, 1), .7)
    wall = f.material("room-wall", (.64, .52, .37, 1), .8, emission=.35)
    frame = f.material("frame", (.12, .14, .17, 1), .38, .55)
    f.floor(f.material("ground", (.2, .23, .26, 1), .7))
    glass = f.material("real-glass", (.98, .99, 1, .03), .1, kind="glass")
    shader_mode = "window_room"
    names = ("warm-room", "second-room")
    # Same explicit Blender material-map pipeline used by external projects.
    bundle = output / "authoring"
    bundle.mkdir(parents=True, exist_ok=True)
    (bundle / "scene.vice.json").write_text(json.dumps({
        "schema": "vice.blender.scene", "version": 1,
        "materials": {name: {} for name in names}, "warnings": [],
    }), encoding="utf-8")
    for name, seed in zip(names, (8, 171)):
        stage(bundle, f.assets, name, {
            "id": uid("mat/" + name), "uv": "UVMap", "channels": {},
            "surface": shader_mode, "room_depth_ratio": 1.2, "room_seed": seed,
            "base_factor": [.98, .99, 1, .03], "roughness": .1,
            "emissive_factor": [.85, .75, .64], "emissive_intensity": .4,
        })
        f.materials[name] = {"kind": shader_mode, "room_seed": seed}

    for i, (x, pane) in enumerate(zip((-2.55, -.77, 1.01), (names[0], names[1], glass))):
        right, bottom, top, z = x + 1.54, .72, 2.27, .06
        f.quad(f"pane-{i}", pane, [(x, bottom, z), (right, bottom, z), (right, top, z), (x, top, z)])
        f.boxes(f"frame-{i}", frame, [
            ((x-.06, bottom-.06, -.01), (x, top+.06, .11)),
            ((right, bottom-.06, -.01), (right+.06, top+.06, .11)),
            ((x, bottom-.06, -.01), (right, bottom, .11)),
            ((x, top, -.01), (right, top+.06, .11)),
        ])
    f.boxes("facade", facade, [
        ((-2.75, .1, -.2), (2.75, .66, .02)),
        ((-2.75, 2.33, -.2), (2.75, 2.83, .02)),
        ((-1.01, .66, -.2), (-.77, 2.33, .02)),
        ((.77, .66, -.2), (1.01, 2.33, .02)),
    ])
    # The right-hand opening has real visible geometry. The other two rooms
    # deliberately have no geometry behind them.
    f.boxes("geometry-room", wall, [
        ((1.01, .72, -1.81), (2.55, 2.27, -1.79)),
        ((1.01, .70, -1.79), (2.55, .72, .04)),
        ((1.01, 2.27, -1.79), (2.55, 2.29, .04)),
        ((.99, .72, -1.79), (1.01, 2.27, .04)),
        ((2.55, .72, -1.79), (2.57, 2.27, .04)),
    ])
    f.regions = {
        "room_box_left": [.14, .39, .35, .60],
        "room_box_center": [.40, .39, .60, .60],
        "geometry_control": [.66, .39, .85, .60],
    }
    f.finish()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    for sky in ("day", "night"):
        create(args.output / sky, sky)
