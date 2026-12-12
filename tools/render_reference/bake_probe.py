"""Bake local, world-space scene radiance in Cycles for VICE reflection volumes."""

import argparse
from math import pi
from pathlib import Path
import sys
from runpy import run_path

import bpy
from mathutils import Vector
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from radiance import rgbe

cycles_reference = run_path(str(Path(__file__).with_name("cycles.py")))
axis = cycles_reference["axis"]
build = cycles_reference["build"]


def write_hdr(path, rgb):
    height, width, _ = rgb.shape
    encoded = rgbe(np.maximum(rgb, 0))
    with path.open("wb") as stream:
        stream.write(f"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {height} +X {width}\n".encode())
        for row in encoded:
            stream.write(bytes((2, 2, width >> 8, width & 255)))
            for channel in row.T:
                for start in range(0, width, 128):
                    packet = channel[start:start + 128]
                    stream.write(bytes((len(packet),)))
                    stream.write(packet.tobytes())


def cube_capture(scene, position, directory, size):
    camera = scene.camera
    camera.location = axis(position)
    camera.data.sensor_fit = "HORIZONTAL"
    camera.data.lens = camera.data.sensor_width / 2
    scene.render.resolution_x = size
    scene.render.resolution_y = size
    for face, forward in enumerate(np.concatenate((np.eye(3), -np.eye(3)))):
        orientation = Vector(axis(forward)).to_track_quat("-Z", "Y")
        camera.rotation_quaternion = orientation
        output = directory / f"{face}.exr"
        scene.render.filepath = str(output)
        bpy.ops.render.render(write_still=True)
        image = bpy.data.images.load(str(output))
        pixels = np.empty(size * size * 4, dtype=np.float32)
        image.pixels.foreach_get(pixels)
        bpy.data.images.remove(image)
        right = orientation @ Vector((1,0,0))
        up = orientation @ Vector((0,1,0))
        yield forward, np.array((right.x, right.z, -right.y)), np.array((up.x, up.z, -up.y)), pixels.reshape(size, size, 4)


def bake(scene, position, directory, output, size):
    width, height = size * 4, size * 2
    longitude = ((np.arange(width) + .5) / width - .5) * 2 * pi
    latitude = (np.arange(height) + .5) / height * pi
    directions = np.empty((height, width, 3))
    directions[..., 0] = np.sin(latitude)[:, None] * np.cos(longitude)
    directions[..., 1] = np.cos(latitude)[:, None]
    directions[..., 2] = np.sin(latitude)[:, None] * np.sin(longitude)
    face_axis = np.abs(directions).argmax(axis=-1)
    panorama = np.zeros((height, width, 3), dtype=np.float32)
    for forward, right, up, pixels in cube_capture(scene, position, directory, size):
        component = int(np.abs(forward).argmax())
        visible = (face_axis == component) & (directions[..., component] * forward[component] > 0)
        direction = directions[visible]
        distance = direction @ forward
        coordinates = np.stack((direction @ right, direction @ up), axis=1) / distance[:, None]
        xy = np.clip((coordinates * .5 + .5) * size - .5, 0, size - 1)
        base = np.floor(xy).astype(int)
        end = np.minimum(base + 1, size - 1)
        tx, ty = (xy - base).T[:, :, None]
        x0, y0 = base.T
        x1, y1 = end.T
        bottom = pixels[y0, x0, :3] * (1-tx) + pixels[y0, x1, :3] * tx
        top = pixels[y1, x0, :3] * (1-tx) + pixels[y1, x1, :3] * tx
        panorama[visible] = bottom * (1-ty) + top * ty
    if not np.isfinite(panorama).all():
        raise ValueError("Probe contains invalid scene-linear radiance")
    write_hdr(output, panorama)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture", type=Path)
    parser.add_argument("scratch", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--position", type=float, nargs=3, required=True)
    parser.add_argument("--face-size", type=int, default=160)
    parser.add_argument("--samples", type=int, default=96)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    args.scratch.mkdir()
    scene, _ = build(args.fixture)
    scene.render.engine = "CYCLES"
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "OPEN_EXR"
    scene.render.image_settings.color_depth = "32"
    scene.render.image_settings.color_mode = "RGBA"
    scene.cycles.samples = args.samples
    scene.cycles.seed = 73
    scene.cycles.use_adaptive_sampling = False
    scene.cycles.use_denoising = False
    scene.cycles.max_bounces = 12
    bake(scene, args.position, args.scratch, args.output, args.face_size)


if __name__ == "__main__":
    main()
