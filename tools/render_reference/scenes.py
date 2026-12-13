"""Generate the same immutable render inputs for the VICE cook and Cycles importer."""

from dataclasses import dataclass, field
from hashlib import sha256
from itertools import product
import json
from math import cos, pi, radians, sin
from pathlib import Path
import random
import shutil
from urllib.request import urlopen
from uuid import NAMESPACE_URL, uuid5

import numpy as np
from PIL import Image

from radiance import rgbe

ROOT = Path(__file__).resolve().parents[2]
TOOL = Path(__file__).resolve().parent
SCENES = (
    "materials", "cornell", "daylight", "foliage", "coverage", "water",
    "photogrammetry", "hdr", "temporal",
)
WHITE = (.72, .72, .72, 1)
DARK = (.12, .12, .12, 1)


def write(path, content):
    path.write_text(content, encoding="utf-8")


def uid(name):
    return str(uuid5(NAMESPACE_URL, f"vice.render.reference.v1/{name}"))


def values(sequence):
    return " ".join(f"{value:.12g}" for value in sequence)


def rotation(pitch):
    return sin(radians(pitch) / 2), 0, 0, cos(radians(pitch) / 2), 1, 1, 1


def unit(vector):
    return vector / np.linalg.norm(vector)


def fetch_scan(cache):
    for name, source in json.loads((TOOL / "scan.json").read_text()).items():
        path = cache / name
        if not path.exists():
            with urlopen(source["url"], timeout=60) as response:
                data = response.read()
            if sha256(data).hexdigest() != source["sha256"]:
                raise ValueError(f"Scan checksum mismatch: {name}")
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        if sha256(path.read_bytes()).hexdigest() != source["sha256"]:
            raise ValueError(f"Scan checksum mismatch: {path}")


def environment(path, kind):
    width, height = 128, 64
    longitude = ((np.arange(width) + .5) / width - .5) * 2 * pi
    latitude = (np.arange(height) + .5) / height * pi
    y = np.cos(latitude)[:, None, None]
    rgb = np.zeros((height, width, 3))
    if kind != "black":
        rgb[:] = np.where(y > 0, (.26, .31, .42), (.068, .058, .045))
        rgb += np.maximum(0, y) * (.08, .14, .30)
    if kind in ("studio", "hdr", "water"):
        panel = ((longitude > .26) & (longitude < .95))[None, :] & (y[..., 0] > .47)
        rgb[panel] += (18, 9, 3) if kind == "hdr" else (4, 3.5, 3)
        second = ((longitude < -1.3) & (longitude > -2.1))[None, :] & (y[..., 0] > .25)
        rgb[second] += (1, 2, 5)
    # Radiance planar RLE, with one literal packet per channel per scanline.
    encoded = rgbe(rgb)
    with path.open("wb") as output:
        output.write(f"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {height} +X {width}\n".encode())
        for row in encoded:
            output.write(bytes((2, 2, 0, width)))
            for channel in row.T:
                output.write(bytes((width,)) + channel.tobytes())


@dataclass
class Fixture:
    root: Path
    name: str
    camera: tuple
    pitch: float
    sky: str
    fov: float = 44
    far: float = 150
    near: float = .04
    exposure: float = 1
    geometry: str = "dense"
    lights: list = field(default_factory=list)
    regions: dict = field(default_factory=dict)
    materials: dict = field(default_factory=dict)
    objects: list = field(default_factory=list)

    def __post_init__(self):
        self.assets = self.root / "assets"
        for folder in ("materials", "meshes", "textures", "shaders", "environment", "worlds"):
            (self.assets / folder).mkdir(parents=True, exist_ok=True)
        self.texture("white", Image.new("RGB", (1, 1), "white"))
        self.texture("flat", Image.new("RGB", (1, 1), (128, 128, 255)))

    def texture(self, name, image, color_space="linear", coverage=False):
        image.save(self.assets / "textures" / f"{name}.png")
        lines = (
            f'vice-texture-source 1\nid {uid("tex/" + name)}\nimage "textures/{name}.png"\n'
            f"color_space {color_space}\n"
        )
        if coverage:
            lines += "alpha_coverage 0.5\n"
        write(self.assets / "textures" / f"{name}.vtex", lines)
        return name

    def material(self, name, color, rough=.55, metallic=0, *, kind="opaque", diffuse="white",
                 normal="flat", orm="white", emission=0, normal_scale=0):
        self.materials[name] = dict(color=color, rough=rough, metallic=metallic, kind=kind,
                                    diffuse=diffuse, normal=normal, orm=orm, emission=emission,
                                    normal_scale=normal_scale)
        shader, vertex, fragment = {
            "opaque": ("vice_gpu_pbr_surface", "vice_gpu_pbr_vs", "vice_gpu_pbr_fs"),
            "leaf": ("vice_surface_v3", "vice_surface_vs", "vice_masked_foliage_fs"),
            "glass": ("vice_surface_v3", "vice_surface_vs", "vice_architectural_glass_fs"),
            "water": ("vice_surface_v3", "vice_surface_vs", "vice_water_surface_fs"),
        }[kind]
        version = 4 if kind == "opaque" else 5
        write(self.assets / "materials" / f"{name}.vmat",
              f'vice-render-material {version}\nid {uid("mat/" + name)}\n'
              f'shader "shaders/{shader}.hlsl"\nvertex {vertex}\nfragment {fragment}\n'
              f"base_color {values(color)}\nmetallic {metallic}\nroughness {rough}\n"
              f'base_color_texture {uid("tex/" + diffuse)}\nnormal_texture {uid("tex/" + normal)}\n'
              f'orm_texture {uid("tex/" + orm)}\nemissive_texture {uid("tex/white")}\n'
              f"normal_scale {normal_scale}\nemissive_color {values(color[:3])}\nemissive_intensity {emission}\n"
              "sampler linear linear linear repeat repeat repeat 8\n")
        return name

    def mesh(self, name, material, vertices, triangles, depth=None, *, position=(0, 0, 0)):
        path = self.assets / "meshes" / f"{name}.vmesh"
        with path.open("w", encoding="utf-8") as output:
            output.write(f'vice-mesh-source 2\nname {name}\nid {uid("mesh/" + name)}\nvirtual_geometry {self.geometry}\n')
            np.savetxt(output, vertices, fmt="vertex " + " ".join(["%.9g"] * 11))
            np.savetxt(output, triangles, fmt="triangle %d %d %d")
        self.instance(name, name, material, position, depth)

    def instance(self, name, mesh, material, position, depth=None):
        instance = dict(mesh=mesh, material=material, depth=depth)
        if name != mesh:
            instance["name"] = name
        if any(position):
            instance["position"] = tuple(position)
        self.objects.append(instance)

    def quad(self, name, material, points, *, tint=(1, 1, 1), uv_scale=1, depth=None):
        p = np.asarray(points)
        normal = unit(np.cross(p[1] - p[0], p[2] - p[0]))
        uv = [(0, uv_scale), (uv_scale, uv_scale), (uv_scale, 0), (0, 0)]
        self.mesh(name, material, [(*point, *tint, *normal, *uv[i]) for i, point in enumerate(p)],
                  [(0, 1, 2), (0, 2, 3)], depth)

    def floor(self, material, *, y=0, x0=-12, x1=12, z0=-18, z1=5, name="floor"):
        self.quad(name, material, [(x0, y, z1), (x1, y, z1), (x1, y, z0), (x0, y, z0)])

    def boxes(self, name, material, bounds, *, uv_meters=None):
        vertices, triangles = [], []
        corners = list(product((0, 1), repeat=3))
        for lo, hi in bounds:
            xyz = np.asarray(lo) + np.asarray(corners) * (np.asarray(hi) - lo)
            for face in ((0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1),
                         (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)):
                points = xyz[list(face)]
                normal = unit(np.cross(points[1] - points[0], points[2] - points[0]))
                start = len(vertices)
                width, height = (np.linalg.norm(points[i] - points[0]) / uv_meters
                                 for i in (1, 3)) if uv_meters else (1, 1)
                vertices.extend((*p, 1, 1, 1, *normal, *uv) for p, uv in
                                zip(points, ((0, height), (width, height), (width, 0), (0, 0))))
                triangles.extend(((start, start + 1, start + 2), (start, start + 2, start + 3)))
        self.mesh(name, material, vertices, triangles)

    def sphere(self, name, material, center, radius):
        # Closed outward-facing sphere with split UV seam and authored smooth normals.
        vertices, triangles = [], []
        slices, rings = 48, 24
        for j in range(rings + 1):
            v = j / rings
            for i in range(slices + 1):
                u = i / slices
                n = (sin(pi*v)*cos(2*pi*u), cos(pi*v), sin(pi*v)*sin(2*pi*u))
                vertices.append((*(np.asarray(center) + radius * np.asarray(n)), 1, 1, 1, *n, u, v))
        for j in range(rings):
            for i in range(slices):
                a = j * (slices + 1) + i
                b = a + slices + 1
                if j > 0:
                    triangles.append((a, a + 1, b))
                if j < rings - 1:
                    triangles.append((a + 1, b + 1, b))
        self.mesh(name, material, vertices, triangles)

    def finish(self):
        for shader in ("vice_gpu_pbr_surface.hlsl", "vice_surface_v3.hlsl"):
            shutil.copyfile(ROOT / "assets/shaders" / shader, self.assets / "shaders" / shader)
        environment(self.assets / "environment/sky.hdr", self.sky)
        write(self.assets / "environment/sky.venv",
              f'vice-environment 1\nid {uid("environment")}\nimage "environment/sky.hdr"\n'
              "color_space linear\nscope global\nintensity 1\nbackground_intensity 1\nrotation_degrees 0\n"
              "irradiance_size 32 16\nspecular_size 128 64\nspecular_mips 8\nbrdf_lut_size 64\nsamples 256\n")
        camera = f"{values(self.camera)} 1 transform {values(rotation(self.pitch))}"
        rows = ["vice-world-source 1", "region 1 10 0 0 0 0 0 0 full none"]
        rows.extend(f'resource {uid("mat/" + name)}' for name in self.materials)
        rows.extend(f'resource {uid("mesh/" + mesh)}' for mesh in
                    dict.fromkeys(obj["mesh"] for obj in self.objects))
        rows.append(f'entity {uid("camera")} spatial {camera} camera perspective {self.fov} {self.near} {self.far} primary')
        for obj in self.objects:
            mesh, material = obj["mesh"], obj["material"]
            rows.append(f'entity {uid("object/" + obj.get("name", mesh))} '
                        f'spatial {values(obj.get("position", (0, 0, 0)))} 1 '
                        f'resource render_mesh {uid("mesh/" + mesh)} '
                        f'resource render_material {uid("mat/" + material)}')
        for i, light in enumerate(self.lights):
            rows.append(f'entity {uid("light/" + str(i))} spatial 0 0 0 1 transform '
                        f'{values(rotation(light["pitch"]))} light directional '
                        f'{values(light["color"])} {light["intensity"]} enabled')
        write(self.assets / "worlds/scene.vworld", "\n".join(rows) + "\n")
        write(self.root / "reference.viceproj", f'vice-project 1\nid {uid(self.name)}\n'
              f'name "{self.name}"\ngame_target "render-reference"\nassets "assets"\n'
              'startup_world "worlds/scene.vworld"\n')
        write(self.root / "scene.json", json.dumps(
            dict(version=1, name=self.name, camera=self.camera, pitch=self.pitch, fov=self.fov,
                 near=self.near, far=self.far, exposure=self.exposure, lights=self.lights,
                 materials=self.materials, objects=self.objects, regions=self.regions), indent=2) + "\n")


def sun(pitch=-50, intensity=2.5, color=(1, .96, .89)):
    return dict(pitch=pitch, intensity=intensity, color=color)


def normal_texture(f):
    y, x = np.mgrid[:128, :128] * (2*pi/128)
    nx = .35 * np.cos(11*x + 5*y)
    ny = .35 * np.cos(7*y - 2*x)
    nz = np.sqrt(1 - nx*nx - ny*ny)
    return f.texture("microstructure", Image.fromarray(
        np.rint((np.stack((nx, ny, nz), -1)*.5+.5)*255).astype("u1")))


def leaf_texture(f, stripes=False):
    y, x = (np.mgrid[:128, :128] + .5) / 64 - 1
    if stripes:
        coverage = np.mod((x+1) * 11, 1) < .43
    else:
        width = .83 * np.maximum(0, 1-y*y) ** .95 * (1 + .06*np.cos(50*y))
        coverage = (np.abs(x) < width) & (np.abs(y) < .99)
    intensity = np.where(np.abs(x) < .035, 1, .65 + .08*np.cos(140*y + 24*np.abs(x)))
    rgb = np.rint(255 * np.stack((.56*intensity, intensity, .48*intensity, coverage), -1)).astype("u1")
    return f.texture("stripes" if stripes else "leaves", Image.fromarray(rgb), coverage=True)


def coverage_scene(f):
    white = f.material("ground", WHITE)
    wire = f.material("wire", (.035, .043, .06, 1), .26)
    mask = f.material("mask", (.11, .18, .08, 1), kind="leaf", diffuse=leaf_texture(f, True))
    f.floor(white)
    f.boxes("bars", wire, [((i*.036-1.65, .15, 0), (i*.036-1.645, 1.85, .007))
                          for i in range(46)])
    f.quad("alpha", mask, [(.15,.15,0), (1.65,.15,0), (1.65,1.85,0), (.15,1.85,0)], uv_scale=3)
    f.regions = {"wires": [.30,.30,.48,.68], "alpha": [.52,.30,.70,.68]}


def add_scan(f, cache):
    import sys
    sys.path.insert(0, str(ROOT / "tools/blender_export"))
    from stage_meshes import accessor

    fetch_scan(cache)
    path = cache / "namaqualand_boulder_03_1k.gltf"
    doc = json.loads(path.read_text())
    buffer, = doc["buffers"]
    def read(index):
        return accessor(cache / buffer["uri"], doc, index, 0, buffer["byteLength"])
    primitive, = doc["meshes"][0]["primitives"]
    channels = primitive["attributes"]
    positions = read(channels["POSITION"]).copy()
    positions[:, 1] -= positions[:, 1].min()
    positions[:, [0, 2]] -= (positions[:, [0, 2]].min(0) + positions[:, [0, 2]].max(0)) / 2
    positions *= 2 / np.ptp(positions[:, 0])
    def texture(key, color_space):
        filename = next((cache / "textures").glob(f"*_{key}_1k.jpg"))
        return f.texture(key, Image.open(filename), color_space)
    packed = np.array(Image.open(next((cache / "textures").glob("*_arm_1k.jpg"))))
    packed[..., 0] = 255  # Both renderers calculate occlusion from geometry.
    orm = f.texture("scan_orm", Image.fromarray(packed))
    material = f.material("scan", (1, 1, 1, 1), 1, 0, diffuse=texture("diff", "srgb"),
                          normal=texture("nor_gl", "linear"), orm=orm, normal_scale=1)
    f.mesh("scan", material, np.column_stack((positions, np.ones_like(positions),
        read(channels["NORMAL"]), read(channels["TEXCOORD_0"]))),
        read(primitive["indices"]).reshape(-1, 3))


def create(root, name, cache, *, geometric_leaves=False):
    if name == "pavilion":
        from pavilion import create as create_pavilion
        return create_pavilion(root, cache / "pavilion", geometric=geometric_leaves)
    if name in ("materials", "hdr"):
        f = Fixture(root, name, (0, 1.38, 5.7), -5, "studio" if name == "materials" else "hdr",
                    exposure=1 if name == "materials" else .45, lights=[sun(-43, 1.2)])
        f.floor(f.material("ground", DARK))
        if name == "materials":
            for i, (metal, rough, strength) in enumerate(((0,.15,0), (1,.15,0), (1,.52,0), (0,.43,1))):
                mat = f.material(f"ball{i}", (.6,.36,.16,1), rough, metal,
                                 normal=normal_texture(f) if strength else "flat", normal_scale=strength)
                f.sphere(f"sphere{i}", mat, ((i-1.5)*1.16,.53,0), .52)
                x = .5 + (i-1.5)*.15
                f.regions[f"sphere{i}"] = [x-.035,.53,x+.035,.66]
        else:
            for i, intensity in enumerate((.0, .18, 1, 4, 16)):
                mat = f.material(f"step{i}", (.5,.5,.5,1), emission=intensity)
                x = (i-2)*.69
                f.quad(f"patch{i}", mat, [(x-.29,.42,0),(x+.29,.42,0),(x+.29,1.42,0),(x-.29,1.42,0)])
                u = .5 + (i-2)*.084
                f.regions[f"step{i}"] = [u-.025,.48,u+.025,.61]
    elif name == "cornell":
        f = Fixture(root, name, (0,1,4.95), 0, "black", fov=32)
        white = f.material("white", WHITE, .82)
        left = f.material("red", (.67,.046,.025,1))
        right = f.material("green", (.065,.47,.095,1))
        emitter = f.material("emitter", (1,1,1,1), emission=13)
        f.floor(white, x0=-1, x1=1, z0=-1, z1=1)
        f.quad("ceiling", white, [(-1,2,-1),(1,2,-1),(1,2,1),(-1,2,1)])
        f.quad("back", white, [(-1,0,-1),(1,0,-1),(1,2,-1),(-1,2,-1)])
        f.quad("left", left, [(-1,0,1),(-1,0,-1),(-1,2,-1),(-1,2,1)])
        f.quad("right", right, [(1,0,-1),(1,0,1),(1,2,1),(1,2,-1)])
        f.quad("light", emitter, [(-.32,1.995,-.25),(.32,1.995,-.25),(.32,1.995,.25),(-.32,1.995,.25)])
        f.boxes("blocks", white, [((-.67,0,.04),(-.1,.64,.63)), ((.16,0,-.62),(.67,1.17,-.03))])
        f.regions = {"bounce": [.47,.38,.53,.54], "red_bleed": [.33,.65,.44,.75],
                     "green_bleed": [.55,.67,.65,.75]}
    elif name == "daylight":
        f = Fixture(root, name, (0, 2.15, 6.5), -11, "day", lights=[sun(-52)])
        stone = f.material("stone", (.54,.44,.31,1))
        f.floor(f.material("ground", WHITE))
        f.boxes("portico", stone, [((-1.67,0,0),(-1.32,2.2,.45)), ((1.32,0,0),(1.67,2.2,.45)),
                                 ((-1.7,2.15,-1.1),(1.7,2.40,.55)), ((-.15,0,-3),(.15,2.6,-2.65)),
                                 ((-.55,0,-16),(.55,3,-15)), ((-.8,0,-42),(.8,6,-40))])
        f.regions = {"contact": [.37,.59,.62,.74], "sunlit": [.45,.79,.55,.89], "sky": [.03,.03,.16,.14]}
    elif name == "architectural":
        f = Fixture(root,name,(0,1.64,8),5,"day",lights=[sun(-53,2.8,(1,.98,.96))])
        concrete = f.material("concrete",(.54,.53,.50,1),.70)
        steel = f.material("satin-steel",(.56,.57,.57,1),.32,.74)
        glass = f.material("clear-glass",(.89,.92,.90,.022),.12,kind="glass")
        f.floor(f.material("stone",(.46,.44,.40,1),.59))
        f.boxes("ceiling",concrete,[((-2.75,3.0,-11),(2.75,3.35,2.3)),
                                    ((-2.75,0,-11),(-2.45,3.0,2.3))])
        f.boxes("columns",concrete,[((2.1,0,z),(2.43,3.2,z+.36)) for z in (.5,-2.8,-6.1,-9.4)])
        f.boxes("frames",steel,[((x-.022,.2,1.78),(x+.022,2.90,1.85)) for x in (.10,.60,1.10,1.60)])
        f.boxes("pane",glass,[((.10,.21,1.80),(1.60,2.89,1.812))])
        f.regions={"ceiling":[.36,.16,.52,.24],"column":[.66,.42,.69,.58],
                   "paving":[.43,.72,.52,.81]}
    elif name == "foliage":
        f = Fixture(root, name, (0, 1.4, 5.6), -5, "day", lights=[sun(-151, 4)])
        f.floor(f.material("ground", WHITE))
        leaf = f.material("leaf", (.27,.48,.082,1), .54, kind="leaf", diffuse=leaf_texture(f))
        rng = random.Random(831)
        vertices, faces = [], []
        for _ in range(240):
            x, y, z = rng.uniform(-1.9,1.9), rng.uniform(.25,2.05), rng.uniform(-1.6,.5)
            angle = rng.uniform(-1.1,1.1)
            right = np.array((cos(angle), .1, sin(angle))) * rng.uniform(.06,.19)
            up = np.array((rng.uniform(-.16,.16), .23, rng.uniform(-.1,.1)))
            normal = unit(np.cross(right, up))
            start = len(vertices)
            for side, end, uv in ((-1,-1,(0,1)), (1,-1,(1,1)), (1,1,(1,0)), (-1,1,(0,0))):
                p = np.array((x,y,z)) + side*right + end*up
                vertices.append((*p, 1,1,1, *normal, *uv))
            faces.extend(((start,start+1,start+2), (start,start+2,start+3)))
        f.mesh("canopy", leaf, vertices, faces)
        f.regions = {"canopy": [.32,.34,.68,.62], "ground": [.36,.66,.65,.80]}
    elif name in ("coverage", "temporal"):
        f = Fixture(root, name, (0, 1.55, 5.4), -7, "day", lights=[sun(-55)])
        coverage_scene(f)
    elif name == "water":
        f = Fixture(root, name, (0, 2.85, 5.5), -24, "water", lights=[sun(-48, 1.4)])
        bed = f.material("bed", (.61,.57,.42,1))
        marker = f.material("marker", (.79,.13,.045,1))
        dark = f.material("dark", (.047,.064,.08,1))
        water = f.material("water", (.015,.045,.029,.32), .06, kind="water")
        f.floor(dark, y=-1.27)
        for i, depth in enumerate((.2, .55, 1.2)):
            a = (i-1)*1.18
            f.floor(bed, x0=a-.55, x1=a+.55, z0=-1.35, z1=1.3, y=-depth, name=f"bed{i}")
            f.boxes(f"markers{i}", marker, [((a-.39,-depth,-.48),(a+.32,-depth+.025,-.31)),
                                            ((a-.12,-depth,.03),(a+.05,-depth+.025,.65))])
            f.quad(f"water{i}", water, [(a-.55,0,1.3),(a+.55,0,1.3),(a+.55,0,-1.35),(a-.55,0,-1.35)],
                   tint=(depth/4,1,1), depth=depth)
            u = .5 + (i-1)*.128
            f.regions[f"depth{i}"] = [u-.045,.49,u+.045,.63]
        f.boxes("reflection_target", marker, [((-.35,0,-1.8),(.35,1.45,-1.65))])
    elif name == "photogrammetry":
        f = Fixture(root, name, (0, 1.15, 3.75), -10, "studio", fov=38, lights=[sun(-34, 1.5)])
        f.floor(f.material("ground", DARK))
        add_scan(f, cache)
        f.regions = {"rock": [.38,.37,.62,.68]}
    else:
        raise ValueError(name)
    f.finish()
    return f
