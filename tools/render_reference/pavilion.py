"""Original covered garden lounge, with pinned CC0 foliage and furniture."""

from hashlib import sha256
import json
from math import cos, radians, sin
import sys
from urllib.request import urlopen

import numpy as np
from PIL import Image

from scenes import Fixture, ROOT, TOOL, sun, write


PROBE_CENTER = (.55, 1.53, -1.25)
PROBE_EXTENT = (5.20, 2.20, 4.95)


def bind_probe(root, hdr):
    from shutil import copyfile
    from scenes import uid, values
    assets = root / "assets"
    identifier = uid("pavilion/ambient-probe")
    copyfile(hdr, assets / "environment/lounge.hdr")
    write(assets / "environment/lounge.venv",
          f'vice-environment 1\nid {identifier}\nimage "environment/lounge.hdr"\n'
          "color_space linear\nscope local\nintensity 1\nrotation_degrees 0\n"
          "irradiance_size 32 16\nspecular_size 512 256\nspecular_mips 10\nbrdf_lut_size 64\nsamples 256\n")
    world = assets / "worlds/scene.vworld"
    with world.open("a") as stream:
        stream.write(f'resource {identifier}\n')
        stream.write(f'entity {uid("pavilion/probe-entity")} spatial {values(PROBE_CENTER)} 1 '
                     f'reflection_probe {values(PROBE_EXTENT)} 1.4 0 enabled '
                     f'resource reflection_environment {identifier}\n')


def fetch(cache):
    lock = json.loads((TOOL / "pavilion-assets.json").read_text())
    for name, source in lock.items():
        path = cache / name
        if not path.exists():
            with urlopen(source["url"], timeout=60) as response:
                data = response.read()
            if sha256(data).hexdigest() != source["sha256"]:
                raise ValueError(f"Pavilion asset checksum mismatch: {name}")
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        elif sha256(path.read_bytes()).hexdigest() != source["sha256"]:
            raise ValueError(f"Pavilion asset checksum mismatch: {name}")


def stone(fixture, cache, name, source, roughness, normal):
    folder = cache / source / "textures"
    def read(channel):
        return Image.open(next(folder.glob(f"*_{channel}_2k.jpg")))
    color = fixture.texture(name + "_color", read("diff").convert("RGB"), "srgb")
    normals = fixture.texture(name + "_normal", read("nor_gl").convert("RGB"))
    rough = read("rough" if list(folder.glob("*_rough_2k.jpg")) else "arm")
    rough = rough.convert("RGB").getchannel("G")
    white = Image.new("L", rough.size, 255)
    packed = fixture.texture(name + "_surface", Image.merge("RGB", (white, rough, white)))
    return fixture.material(name, (1,1,1,1), roughness, diffuse=color, normal=normals,
                            orm=packed, normal_scale=normal)


def asset(fixture, cache, name, placements, *, geometric=False):
    sys.path.insert(0, str(ROOT / "tools/blender_export"))
    from stage_meshes import accessor

    folder = cache / name
    doc = json.loads((folder / f"{name}.gltf").read_text())
    buffer, = doc["buffers"]

    def read(index):
        return accessor(folder / buffer["uri"], doc, index, 0, buffer["byteLength"])

    def image(binding):
        texture = doc["textures"][binding["index"]]
        return Image.open(folder / doc["images"][texture["source"]]["uri"])

    materials = []
    masks = {}
    for index, item in enumerate(doc["materials"]):
        key = f"{name}_{index}"
        pbr = item["pbrMetallicRoughness"]
        colored = image(pbr["baseColorTexture"])
        masked = item.get("alphaMode") == "MASK"
        colored = colored.convert("RGBA" if masked else "RGB")
        if masked:
            with Image.open(folder / "textures/leaves_alpha.png") as alpha:
                if alpha.size != colored.size:
                    raise ValueError(f"{name}: alpha and base color dimensions differ")
                # Poly Haven publishes this leaf opacity separately from RGB.
                values = np.asarray(alpha)
                if values.dtype == np.uint16:
                    opacity = Image.fromarray(np.rint(values / 257).astype("u1"))
                else:
                    opacity = alpha.convert("L")
                colored.putalpha(opacity)
        if masked and geometric:
            masks[index] = np.asarray(colored.getchannel("A"), dtype="f") / 255
            colored = colored.convert("RGB")
        base = fixture.texture(key + "_color", colored, "srgb", coverage=masked and not geometric)
        normal = fixture.texture(key + "_normal", image(item["normalTexture"]).convert("RGB"))
        arm = image(pbr["metallicRoughnessTexture"]).convert("RGB")
        _, rough, metallic = arm.split()
        packed = fixture.texture(key + "_packed",
            Image.merge("RGB", (Image.new("L", arm.size, 255), rough, metallic)))
        materials.append(fixture.material(
            key, (1,1,1,1), pbr.get("roughnessFactor", 1), pbr.get("metallicFactor", 1),
            kind="leaf" if masked and not geometric else "opaque", diffuse=base, normal=normal,
            normal_scale=item["normalTexture"].get("scale", 1), orm=packed))

    audit = {}
    for node in doc["nodes"]:
        if not node.keys() <= {"mesh", "name", "scale", "translation"}:
            raise ValueError(f"{name}: unexpected source node transform")
        for index, part in enumerate(doc["meshes"][node["mesh"]]["primitives"]):
            channels = part["attributes"]
            positions = read(channels["POSITION"]) * np.array(node.get("scale", [1,1,1]))
            positions += np.array(node.get("translation", [0,0,0]))
            normals = read(channels["NORMAL"]) / np.array(node.get("scale", [1,1,1]))
            normals /= np.linalg.norm(normals, axis=1)[:, None]
            uv = read(channels["TEXCOORD_0"])
            triangles = read(part["indices"]).reshape(-1, 3)
            source_count = len(triangles)
            if part["material"] in masks:
                from leaf_geometry import bake_silhouette
                data = np.column_stack((positions, normals, uv))
                data, triangles = bake_silhouette(data, triangles, masks[part["material"]])
                positions, normals, uv = data[:, :3], data[:, 3:6], data[:, 6:]
                normals /= np.linalg.norm(normals, axis=1)[:, None]
            audit[f'{node["name"]}/{index}'] = {"source_triangles": source_count,
                                              "triangles": len(triangles),
                                              "placed_triangles": len(triangles) * len(placements)}
            for i, (point, yaw, scale) in enumerate(placements):
                angle = radians(yaw)
                rotation = np.array(((cos(angle), 0, sin(angle)), (0,1,0), (-sin(angle),0,cos(angle))))
                vertices = np.column_stack((positions @ rotation.T * scale + point,
                                           np.ones_like(positions), normals @ rotation.T, uv))
                fixture.mesh(f'{node["name"]}_{index}_{i}', materials[part["material"]], vertices, triangles)
    return audit


def slab(fixture, name, material, lo, hi, uv_meters):
    fixture.boxes(name, material, [(lo, hi)], uv_meters=uv_meters)


def create(root, cache, geometric=False):
    fetch(cache)
    f = Fixture(root, "pavilion", (.12,1.64,6.15), -4, "day", fov=48,
                exposure=.83, lights=[sun(-51, 3.7, (1,.966,.921))])
    cement = stone(f, cache, "paving", "smooth_concrete_floor", .88, .26)
    plaster = stone(f, cache, "mineral_plaster", "white_plaster_02", 1, .19)
    bronze = f.material("bronze", (.21,.12,.064,1), .29, .83)
    bronze_dark = f.material("dark_anodized", (.056,.043,.032,1), .34, .65)
    clay = f.material("terracotta", (.36,.105,.045,1), .67)
    glazing = f.material("architectural_glass", (.94,.97,.94,.016), .065, kind="glass")
    paint = f.material("forest", (.049,.096,.074,1), .44)
    shade = f.material("shadow_gap", (.058,.044,.031,1), .76)
    f.boxes("platform", cement, [((-5.9,-.18,-12),(6.4,0,5.4))], uv_meters=2)
    f.boxes("front_treads", cement, [((-5.9,-.32,5.38),(6.4,-.17,5.68)),
                                      ((-5.9,-.44,5.65),(6.4,-.31,5.93))], uv_meters=2)
    # The clerestory exposes a real opening to the lighting integrator.
    # Jambs, walls and plant shadows are part of both render inputs.
    f.boxes("roof_slab", plaster, [
        ((-5.64,3.22,-11.2),(.68,3.60,1.76)),
        ((2.11,3.22,-11.2),(5.82,3.60,1.76)),
        ((.68,3.22,-11.2),(2.11,3.60,-8.14)),
        ((.68,3.22,-.07),(2.11,3.60,1.76)),
    ], uv_meters=2.5)
    f.boxes("clerestory_reveals", bronze_dark,
            [((x,3.22,-8.14),(x+.025,3.275,-.07)) for x in (.655,2.11)])
    f.boxes("courtyard_wall", plaster, [((4.1,-.41,-15.0),(10.4,2.32,-14.62)),
                                          ((6.52,-.41,-14.62),(6.8,2.01,-4.41))], uv_meters=2.4)
    f.boxes("terrace_bench", clay, [((3.12,0,-10.09),(5.8,.44,-9.70))], uv_meters=1)
    f.boxes("sidewalls", plaster, [((-5.64,0,-11.2),(-5.34,3.22,1.76)),
                                   ((-3.16,0,-7.48),(-3.02,3.22,-2.53)),
                                   ((-5.35,0,-10.78),(2.9,3.22,-10.59))], uv_meters=2.4)
    f.boxes("beams", shade, [((-5.62,3.08,z),(5.78,3.24,z+.035)) for z in (1.62,-3.8,-8.5)],
            uv_meters=1)
    f.boxes("painted_gallery", paint, [((-4.90,.02,-7.05),(-4.76,2.63,-3.16)),
                                       ((-.81,.03,-10.50),(2.74,2.8,-10.40))])
    f.boxes("roof_columns", plaster, [((4.53,0,z),(4.83,3.22,z+.43))
                                       for z in (1.03,-3.92,-8.72)], uv_meters=2)
    f.boxes("glazing_frame", bronze_dark, [((x-.027,.14,1.36),(x+.027,3.08,1.47))
                                            for x in (2.8,3.8,4.85,5.68)] +
                                           [((2.77,y,1.36),(5.71,y+.053,1.48))
                                            for y in (.14,3.025)])
    slab(f, "closed_glazing", glazing, (2.827,.192,1.409),(5.652,3.025,1.422), 1)
    f.boxes("terracotta_baguettes", clay, [((3.65+.108*i,.22,-4.20),(3.704+.108*i,3.06,-4.04))
                                           for i in range(19)], uv_meters=1)
    f.boxes("screen_rails", bronze, [((3.63,y,-4.23),(5.66,y+.055,-4.10)) for y in (.19,3.02)])
    f.boxes("polished_sill", bronze, [((2.78,.035,1.30),(5.71,.146,1.51)),
                                      ((-.22,.36,-9.22),(2.36,.40,-8.64))])
    f.boxes("accent_planter", plaster, [((2.15,0,-8.25),(5.88,.27,-7.1)),
                                        ((4.9,0,-12.2),(6.11,.28,-8.25))], uv_meters=1.3)
    f.boxes("paving_joints", shade, [((-5.30,.0005,z),(5.69,.0015,z+.003))
                                     for z in np.arange(-10.,5.1,1.22)])
    f.floor(cement,y=-.44,x0=-25,x1=25,z0=-45,z1=24,name="site")
    scans = {
        "potted_plant_01": [((-2.62,0,1.17),-25,1.19), ((4.10,.27,-7.71),85,1.25),
                            ((5.23,.27,-8.9),120,1.25), ((6.18,0,-10.3),-53,1.6)],
        "potted_plant_04": [((.87,.388,-1.10),15,1.1), ((3.33,.27,-7.9),30,1.6)],
        "mid_century_lounge_chair": [((-1.46,0,-.77),35,.86), ((2.19,0,-1.73),-123,.86),
                                    ((.27,0,-6.4),55,.86)],
        "modern_coffee_table_01": [((.89,0,-1.24),-68,1.0)],
    }
    audit = {name: asset(f, cache, name, places, geometric=geometric) for name, places in scans.items()}
    write(root / "source-triangles.json", json.dumps(audit, indent=2) + "\n")
    f.regions = {"soffit": [.31,.08,.50,.16], "sidewall": [.04,.26,.15,.48],
                 "glazing": [.77,.36,.93,.57], "paving": [.41,.81,.62,.94],
                 "furniture": [.31,.47,.65,.65]}
    f.finish()
    return f
