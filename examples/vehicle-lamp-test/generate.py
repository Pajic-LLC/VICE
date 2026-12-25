#!/usr/bin/env python3
"""Make a neutral, source-only VICE lamp bench in a NEW directory (stdlib only)."""
import argparse
from pathlib import Path
import shutil

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
MOUNT = "ccf4f149-ba8b-4ea9-83fc-bd75fe219781"
SIGNAL = "1db2ef12-eebf-42c9-b6b5-235e671b6cfb"
NAMESPACE = "ca000000-0000-4000-8000-"


def uid(number):
    return NAMESPACE + f"{number:012x}"


def make_mesh(path, identity, name, boxes):
    # Reuse the engine's neutral box topology and authored normals/UVs, not any game mesh.
    source = (ROOT / "examples/vehicle-playground/assets/meshes/box.vmesh").read_text().splitlines()
    vertices = [tuple(map(float, line.split()[1:])) for line in source if line.startswith("vertex ")]
    triangles = [tuple(map(int, line.split()[1:])) for line in source if line.startswith("triangle ")]
    lines = ["vice-mesh-source 2", f"name {name}", f"id {uid(identity)}"]
    faces = []
    for i, (center, size, color) in enumerate(boxes):
        for vertex in vertices:
            row = [center[a] + size[a] * vertex[a] for a in range(3)] + list(color) + list(vertex[6:])
            lines.append("vertex " + " ".join(f"{n:.8g}" for n in row))
        faces += ["triangle " + " ".join(str(j + i*len(vertices)) for j in tri) for tri in triangles]
    path.write_text("\n".join(lines + faces) + "\n", encoding="utf-8")


def generate(target):
    target.mkdir(parents=False, exist_ok=False)
    assets = target / "assets"
    for sub in ("materials", "meshes", "textures", "worlds", "shaders"):
        (assets / sub).mkdir(parents=True)
    (target / "game").mkdir()
    shutil.copyfile(HERE / "game.cpp", target / "game/game.cpp")
    shader = "vice_gpu_pbr_surface.hlsl"
    shutil.copyfile(ROOT / "assets/shaders" / shader, assets / "shaders" / shader)
    (target / "lamps.viceproj").write_text(
        f'vice-project 1\nid {uid(1)}\nname "Lamp Bench"\ngame_name "Lamp Bench"\n'
        'game_target "lamp-bench"\nassets "assets"\nstartup_world "worlds/lamps.vworld"\n', encoding="utf-8")
    # Fixed geometry colors are vertex data; only the separate inner bars switch materials.
    white = (1, 1, 1)
    body = [((0, 0, 0), (1.75, .48, 3.7), (.18, .29, .38)),
            ((0, .38, -.14), (1.44, .44, 1.80), (.08, .14, .16))]
    for x in (-.63, .63):
        for z in (-1.86, 1.86):
            body.append(((x, .04, z), (.36, .18, .10), (.2, .21, .22)))   # outer silver frame
            body.append(((x, .04, z*1.012), (.31, .135, .095), (.025, .032, .043)))  # inset dark housing
    body.append(((0, .04, -1.875), (.18, .15, .12), (.025, .032, .043)))
    make_mesh(assets / "meshes/body.vmesh", 0x40, "test_fixture_body", body)
    make_mesh(assets / "meshes/bar.vmesh", 0x41, "isolated_emitter", [
        ((0, -.028, 0), (.27, .021, .02), white), ((.026, .025, 0), (.19, .021, .02), white)])
    make_mesh(assets / "meshes/box.vmesh", 0x42, "test_receivers", [((0,0,0), (1,1,1), white)])
    # Linear ORM uses R=occlusion, G=roughness, B=metallic. The single-pixel sources are original.
    for n, (rgb, space) in enumerate([((255,255,255),"srgb"), ((128,128,255),"linear"),
                                       ((255,255,255),"linear")], 0x60):
        key = uid(n)
        (assets / f"textures/{key}.ppm").write_bytes(b"P6\n1 1\n255\n" + bytes(rgb))
        (assets / f"textures/{key}.vtex").write_text(
            f'vice-texture-source 1\nid {key}\nimage "textures/{key}.ppm"\ncolor_space {space}\n', encoding="utf-8")
    def pbr(n, base, emission, power, metal, rough):
        (assets / f"materials/{uid(n)}.vmat").write_text(
            f'vice-render-material 4\nid {uid(n)}\nshader "shaders/{shader}"\n'
            f'vertex vice_gpu_pbr_vs\nfragment vice_gpu_pbr_fs\nbase_color {base} 1\nmetallic {metal}\n'
            f'roughness {rough}\nnormal_scale 0\nemissive_color {emission}\nemissive_intensity {power}\n'
            f'sampler linear linear linear clamp clamp clamp 1\nbase_color_texture {uid(0x60)}\n'
            f'normal_texture {uid(0x61)}\norm_texture {uid(0x62)}\nemissive_texture {uid(0x60)}\n', encoding="utf-8")
    pbr(0x50,"1 1 1","0 0 0",0,.23,.51)                  # chassis, including nonemissive housing rims
    pbr(0x51,".13 .13 .14","0 0 0",0,.13,.34)            # unpowered LED glass
    pbr(0x52,".13 .13 .14","1 .88 .68",3.8,.13,.34)     # dipped headlamp
    pbr(0x53,".20 .025 .018",".95 .014 .006",.72,.1,.38)  # dim running red
    pbr(0x54,".20 .025 .018","1 .015 .006",3.8,.1,.38)    # brake red
    pbr(0x55,".13 .13 .14","1 .96 .91",2.3,.1,.38)       # reverse white
    pbr(0x56,".29 .31 .34","0 0 0",0,0,.78)               # grey receiver surfaces
    lines = ["vice-world-source 1"] + [f"resource {uid(n)}" for n in [*range(0x40,0x43),*range(0x50,0x57)]]
    lines += [f'component {MOUNT} 1 "Vehicle lamp mount" fields 8 1 id "carrier" 2 integer "role" 3 real "x" 4 real "y" 5 real "z" 6 id "lit_material" 7 id "brake_material" 8 real "tail_fraction"',
              f'component {SIGNAL} 1 "Vehicle lamp state" fields 3 1 bool "headlamps" 2 bool "reverse_gear" 3 bool "service_brake"',
              f'material {uid(0x70)} "Road" 1000 1 0 none', f'material {uid(0x71)} "Body" 400 .2 0 none',
              "region 1 1 0 0 0 0 0 0 full none"]
    def entity(n, position, scale, suffix, rotation="0 0 0 1"):
        lines.append(f"entity {uid(n)} spatial {position} 1 transform {rotation} {scale} {suffix}")
    def draw(mesh, material):
        return f"resource render_mesh {uid(mesh)} resource render_material {uid(material)}"
    entity(2,"0 .8 0","1 1 1",f"rigid_box dynamic .875 .24 1.85 0 0 0 0 0 0 .2 0 continuous solid material {uid(0x71)} "
           + f"vehicle 2.45 1.45 0 .32 .50 30000 3500 5500 12000 4000 .5 1 0 0 0 0 state {SIGNAL} 1 3 1 bool 0 2 bool 0 3 bool 0 " + draw(0x40,0x50))
    entity(3,"2.6 3 -6.7","1 1 1","camera perspective 60 .05 140 primary", "0 .986 .1668 0")
    entity(4,"0 7 0","1 1 1","light directional .79 .85 1 .18 enabled",".38 .2 .05 .90172")
    def receiver(n, pos, size):
        entity(n,pos,size,f"rigid_box static .5 .5 .5 0 0 0 0 0 0 1 0 discrete solid material {uid(0x70)} " + draw(0x42,0x56))
    receiver(5,"0 -.25 0","40 .5 70")
    receiver(6,"0 1.2 12","16 2.4 .4")
    receiver(7,"0 1.2 -10","16 2.4 .4")
    def emitter(n, x, z, role, light, lit, brake, scale="1 1 1"):
        # The optical axis stays in the chassis coordinate system (+Z front).
        mount = (f"state {MOUNT} 1 8 1 id {uid(2)} 2 integer {role} 3 real {x} 4 real .04 5 real {z} "
                 f"6 id {uid(lit)} 7 id {uid(brake)} 8 real .17")
        entity(n,f"{x} .84 {z}",scale, f"light {light} enabled " + draw(0x41,0x51) + " " + mount)
    for i,x in enumerate((-.63,.63)):
        emitter(8+i,x,1.94,1,"spot 1 .92 .77 12 27 17 0 -.095 1 .05",0x52,0x52)
        emitter(10+i,x,-1.94,2,"spot 1 .032 .013 3 5 50 0 -.12 -1 .04",0x53,0x54)
    emitter(12,0,-1.96,3,"spot 1 .95 .86 4 8 38 0 -.11 -1 .04",0x55,0x55, ".48 .9 1")
    (assets / "worlds/lamps.vworld").write_text("\n".join(lines)+"\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="A new directory; an existing path is never overwritten")
    args = parser.parse_args()
    generate(args.output)
    print(args.output / "lamps.viceproj")
