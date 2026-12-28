"""Native production renderer parity gate for the optional unconsumed reflection guide."""
import argparse
import json
import os
from pathlib import Path
import subprocess

from scenes import Fixture, sun


def execute(args, env):
    run = subprocess.run([str(a) for a in args], capture_output=True, env=env)
    if run.returncode:
        raise RuntimeError(run.stderr.decode(errors="replace")[-3000:])
    return run.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--tools", type=Path, required=True)
    args = parser.parse_args()
    out, tools = args.out.resolve(), args.tools.resolve()
    out.mkdir(parents=True, exist_ok=False)
    scene = Fixture(out / "scene", "Guide consumer audit", (0, 0, 5), 0, "studio", 45)
    scene.lights = [sun(-55, 1.8, (1.0, .96, .9))]
    matte = scene.material("matte", (.4, .14, .06, 1), rough=.8)
    glossy = scene.material("glossy", (.18, .34, .62, 1), rough=.12, metallic=.6)
    scene.sphere("matte", matte, (-.72, 0, 0), .68)
    scene.sphere("glossy", glossy, (.72, 0, 0), .68)
    scene.finish()
    env = {k: v for k, v in os.environ.items() if not k.startswith("VICE_")}
    env.update(VICE_GAMEPLAY_QUALITY_TIER="medium", VICE_RENDER_SCALE="1",
               VICE_UPSCALER="none", VICE_REFERENCE_BUFFERS="1")
    manifest = json.loads(execute([tools / "vice_cli/vice", "project", "build",
                          scene.root / "reference.viceproj"], env))["data"]
    def capture(name, skip):
        dst = out / name
        dst.mkdir()
        options = {**env}
        if skip:
            options["VICE_REFERENCE_DISABLE"] = "unused-guide"
        execute([tools / "render_reference/vice_render_reference", manifest["runtime_manifest"],
                 manifest["runtime_content_root"], dst, 128, 96, 3, 8, .04, 1, 0], options)
        return dst
    control = capture("reference", False)
    candidate = capture("unused-omitted", True)
    if not (control / "surface-guide.rgba16f").is_file():
        raise RuntimeError("This device did not produce the control guide; cannot qualify this gate.")
    if (candidate / "surface-guide.rgba16f").exists():
        raise RuntimeError("Unused guide stayed published")
    names = [f"{i}-{suffix}" for i in range(8) for suffix in
             ("raw.rgba16f", "resolved.rgba16f", "display.ppm")] + ["motion.rgba16f"]
    for name in names:
        if (control / name).read_bytes() != (candidate / name).read_bytes():
            raise RuntimeError(f"Native output differs: {name}")
    if (control / "0-raw.rgba16f").read_bytes() == (control / "7-raw.rgba16f").read_bytes():
        raise RuntimeError("Camera motion has no visible effect")
    print(f"PASS: {len(names)} byte-identical native raw HDR, resolved TAA, motion and output buffers; guide removed")


if __name__ == "__main__":
    main()
