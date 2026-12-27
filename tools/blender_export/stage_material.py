"""Turn explicit VICE Blender texture mappings into cookable VICE materials."""

import argparse
import json
import math
from pathlib import Path
from uuid import UUID, uuid5

from PIL import Image

from package_audit import verify_file
from texture_channels import to_vice_tangent_normal
from vehicle_optics_bridge import emit_staged_vehicle_glass, normal_vehicle_optics


def bounded(value, label, upper=1):
    if isinstance(value, bool) or not isinstance(value, (float, int)) or not math.isfinite(value):
        raise ValueError(f"{label} must be a finite number")
    if not 0 <= value <= upper:
        raise ValueError(f"{label} must be between 0 and {upper}")
    return value


def color(values, label, size):
    if len(values) != size:
        raise ValueError(f"{label} requires {size} components")
    return [bounded(value, label) for value in values]


def stage(bundle, assets, name, mapping, *, optics=None):
    """Stage one material. Mapping channels explicitly identify the texture and UV chart."""
    doc = json.loads((bundle / "scene.vice.json").read_text(encoding="utf-8"))
    if (doc["schema"], doc["version"]) != ("vice.blender.scene", 1):
        raise ValueError("Expected a VICE Blender scene version 1 package")
    if optics and name in optics:
        return emit_staged_vehicle_glass(assets, mapping, optics[name])
    material = doc["materials"][name]
    namespace = UUID(mapping["id"])
    channels = mapping["channels"]
    supported = {"base_color", "alpha", "normal", "occlusion", "roughness", "metallic", "emissive",
                 "optical_thickness"}
    if unsupported := channels.keys() - supported:
        raise ValueError(f"{name}: unsupported VICE texture mapping {sorted(unsupported)}")
    mode = mapping.get("surface", "opaque")
    hair = mode == "masked_hair_cards"
    colored_pane = mode == "colored_architectural_glass"
    masked = mode in {"masked_foliage", "masked_hair_cards"}
    if mode not in {"opaque", "skin", "blend", "architectural_glass", "colored_architectural_glass",
                    "window_room",
                    "thin_foliage", "opaque_thin_foliage", "masked_foliage", "masked_hair_cards", "water"}:
        raise ValueError(f"{name}: unsupported runtime surface {mode}")
    if (mode == "skin" or hair) and ("metallic" in channels or bounded(mapping.get("metallic", 0), "metallic") != 0):
        raise ValueError(f"{name}: {mode} is dielectric and cannot have a metallic contribution")
    if colored_pane and ("metallic" in channels or bounded(mapping.get("metallic", 0), "metallic") != 0):
        raise ValueError(f"{name}: colored architectural glass is a dielectric and cannot have a metallic contribution")
    if hair and "alpha" not in channels:
        raise ValueError(f"{name}: masked hair cards require an explicit linear alpha channel")
    if mode in {"opaque", "skin"} and "alpha" in channels:
        raise ValueError(f"{name}: an alpha channel requires a blended, foliage, hair or water surface")
    room_fields = {"room_depth_ratio", "room_seed"}
    room = mode == "window_room"
    if room_fields.intersection(mapping) != (room_fields if room else set()):
        raise ValueError(f"{name}: room_depth_ratio and room_seed are required only for window_room")
    if room:
        depth = bounded(mapping["room_depth_ratio"], "room_depth_ratio", 4.0)
        seed = mapping["room_seed"]
        if depth < 0.25 or type(seed) is not int or not 0 <= seed <= 65535:
            raise ValueError(f"{name}: window room requires depth ratio .25–4 and an integer seed 0–65535")
        if "metallic" in mapping or "metallic" in channels:
            raise ValueError(f"{name}: dielectric window rooms cannot author metallic")
    indexed_leaf = mode == "opaque_thin_foliage"
    foliage = mode in {"thin_foliage", "opaque_thin_foliage", "masked_foliage"}
    if indexed_leaf and ("alpha" in channels or "optical_thickness" not in channels or
                         bounded(mapping.get("metallic", 0), "metallic") != 0):
        raise ValueError(f"{name}: opaque_thin_foliage requires explicit linear optical thickness, no alpha or metallic")
    if ("optical_thickness" in channels and not foliage
            or "metallic" in channels and foliage):
        raise ValueError(f"{name}: VICE packs either foliage optical thickness or metallic in ORM blue")
    uv = mapping["uv"]

    def read(channel, default, expected_space, *, scalar=False):
        if channel not in channels:
            return None if scalar else Image.new("RGBA", (1, 1), default)
        binding = channels[channel]
        if "bake" in binding:
            entry = material["baked"][binding["bake"]]
            if entry["uv"] != uv:
                raise ValueError(f"{name}: {channel} bake uses {entry['uv']} instead of {uv}")
            space = entry["color_space"]
        else:
            image = doc["images"][binding["image"]]
            if len(image["files"]) != 1 or image["source"] not in {"FILE", "GENERATED"}:
                raise ValueError(f"{name}: {channel} requires one still image or bake")
            entry = image["files"][0]
            space = {"sRGB": "srgb", "Non-Color": "linear", "Linear Rec.709": "linear"}.get(image["color_space"])
            if binding.get("component") == "A":
                space = "linear"
        if space != expected_space:
            raise ValueError(f"{name}: {channel} is {space!r}, expected {expected_space!r}. Convert or rebake it.")
        if scalar and binding.get("component", "R") not in {"R", "G", "B", "A"}:
            raise ValueError(f"{name}: {channel} needs an RGBA component")
        with Image.open(verify_file(bundle, entry)) as source:
            if source.mode in {"F", "I"} or source.mode.startswith("I;16"):
                raise ValueError(f"{name}: {channel} requires an explicitly prepared 8-bit runtime map")
            rgba = source.convert("RGBA")
        return rgba.getchannel(binding.get("component", "R")) if scalar else rgba

    def matching_size(images, label):
        sizes = {image.size for image in images if image is not None}
        if len(sizes) > 1:
            raise ValueError(f"{name}: {label} channel sizes differ. Resample on the authored UV chart first.")
        return next(iter(sizes), (1, 1))

    base = read("base_color", "white", "srgb")
    alpha = read("alpha", None, "linear", scalar=True)
    if alpha is not None:
        size = matching_size([base if "base_color" in channels else None, alpha], "color and alpha")
        if "base_color" not in channels:
            base = Image.new("RGBA", size, "white")
        base.putalpha(alpha)
    elif colored_pane:
        # RGB is transmittance; only an explicitly bound alpha channel can supply an extinction map.
        base.putalpha(255)
    if (mode in {"opaque", "skin"} or indexed_leaf) and base.getchannel("A").getextrema()[0] != 255:
        raise ValueError(f"{name}: base color contains alpha. Choose a blended surface or supply opaque RGB.")
    packing = ("occlusion", "roughness", "optical_thickness" if foliage else "metallic")
    packed = [read(channel, None, "linear", scalar=True) for channel in packing]
    size = matching_size(packed, "ORM")
    orm = Image.merge("RGB", tuple(image if image is not None else Image.new("L", size, 255)
                                  for image in packed))
    normal = read("normal", (128, 128, 255, 255), "linear")
    convention = mapping.get("normal_y", "blender")
    if convention not in {"blender", "vice"}:
        raise ValueError(f"{name}: normal_y must be blender or vice")
    if "normal" in channels and convention == "blender":
        normal = to_vice_tangent_normal(normal)
    emissive = read("emissive", "white", "srgb")
    if room and "emissive" in channels and (emissive.width < 8 or emissive.width != 2 * emissive.height):
        raise ValueError(f"{name}: room panorama must be a 2:1 equirectangular sRGB map")
    defaults = [0.98, 0.99, 1, 0.03] if room else [1, 1, 1, 1]
    # Slab alpha is single-pass absorption, not paint opacity. Preserve explicit
    # factors and any authored color or alpha texture.
    if mode == "architectural_glass" and not {"base_color", "alpha"}.intersection(channels):
        defaults = [1, 1, 1, 0]
    if colored_pane:
        defaults = [1, 1, 1, int("alpha" in channels)]
    base_factor = color(mapping.get("base_factor", defaults), "base_factor", 4)
    if (mode == "skin" or indexed_leaf) and base_factor[3] != 1:
        raise ValueError(f"{name}: {mode} is an opaque surface; base factor alpha must be 1")
    emission = color(mapping.get("emissive_factor", [0.85, 0.75, 0.64] if room else [0, 0, 0]), "emissive_factor", 3)
    smooth_pane = (mode == "architectural_glass" or colored_pane) and "roughness" not in channels
    roughness = bounded(mapping.get("roughness", 0.1 if room or smooth_pane else 1), "roughness")
    metallic = bounded(mapping.get("metallic", float("metallic" in channels)), "metallic")
    normal_scale = bounded(mapping.get("normal_scale", float("normal" in channels)), "normal_scale", 16)
    emissive_intensity = bounded(mapping.get("emissive_intensity", 0.4 if room else float("emissive" in channels)),
                                 "emissive_intensity", 64)
    addressing = mapping.get("address", "repeat")
    if addressing not in {"repeat", "clamp", "mirror"}:
        raise ValueError(f"{name}: unsupported texture addressing {addressing}")
    cutoff = mapping.get("alpha_cutoff")
    if cutoff is not None and (not masked or cutoff != 0.5):
        raise ValueError(f"{name}: masked materials support a 0.5 coverage cutoff")
    minimum, maximum = base.getchannel("A").getextrema()
    if masked and (base_factor[3] != 1 or minimum == 255):
        raise ValueError(f"{name}: {mode} requires an alpha mask and a base alpha factor of 1")
    if hair and not minimum < 128 <= maximum:
        raise ValueError(f"{name}: masked hair needs both covered and clear texels at cutoff 0.5")
    if doc["warnings"]:
        for warning in doc["warnings"]:
            if warning["owner"] == name:
                print(f"VICE material warning | {name} | {warning['feature']} | {warning['action']}")
    if foliage or mode == "water":
        print(f"VICE material warning | {name} | {mode} maps to VICE's surface approximation. "
              "Verify authored transmission and shadowing with the offline reference.")
    shader_root = Path(__file__).resolve().parents[2] / "assets/shaders"
    # v3: opaque per-draw PBR; v4: batched opaque; v5: forward blended.
    version = {"opaque": 4, "skin": 3, "opaque_thin_foliage": 6}.get(mode, 5)
    shader, vertex, fragment = {
        "opaque": ("vice_gpu_pbr_surface.hlsl", "vice_gpu_pbr_vs", "vice_gpu_pbr_fs"),
        "skin": ("vice_surface_v3.hlsl", "vice_surface_vs", "vice_skin_fs"),
        "blend": ("vice_surface_v3.hlsl", "vice_surface_vs", "vice_surface_fs"),
        "architectural_glass": ("vice_surface_v3.hlsl", "vice_surface_vs", "vice_architectural_glass_fs"),
        "colored_architectural_glass": ("vice_surface_v3.hlsl", "vice_surface_vs", "vice_colored_architectural_glass_fs"),
        "window_room": ("vice_surface_v3.hlsl", "vice_surface_vs", "vice_window_room_fs"),
        "thin_foliage": ("vice_surface_v3.hlsl", "vice_surface_vs", "vice_thin_foliage_fs"),
        "opaque_thin_foliage": ("vice_gpu_pbr_surface.hlsl", "vice_gpu_pbr_vs", "vice_gpu_pbr_fs"),
        "masked_foliage": ("vice_surface_v3.hlsl", "vice_surface_vs", "vice_masked_foliage_fs"),
        "masked_hair_cards": ("vice_surface_v3.hlsl", "vice_surface_vs", "vice_masked_hair_card_fs"),
        "water": ("vice_surface_v3.hlsl", "vice_surface_vs", "vice_water_surface_fs"),
    }[mode]
    for folder in ("textures", "materials", "shaders"):
        (assets / folder).mkdir(parents=True, exist_ok=True)
    ids = {}
    for role, image, space in (("base_color", base, "srgb"), ("normal", normal, "linear"),
                               ("orm", orm, "linear"), ("emissive", emissive, "srgb")):
        identifier = uuid5(namespace, role)
        ids[role] = identifier
        relative = f"textures/{identifier}.png"
        image.save(assets / relative)
        coverage = "alpha_coverage 0.5\n" if masked and role == "base_color" else ""
        (assets / "textures" / f"{identifier}.vtex").write_text(
            f'vice-texture-source 1\nid {identifier}\nimage "{relative}"\ncolor_space {space}\n{coverage}',
            encoding="utf-8")
    (assets / "shaders" / shader).write_bytes((shader_root / shader).read_bytes())
    path = assets / "materials" / f"{namespace}.vmat"
    fields = [f"vice-render-material {version}", f"id {namespace}", f'shader "shaders/{shader}"',
              f"vertex {vertex}", f"fragment {fragment}", "base_color " + " ".join(map(str, base_factor)),
              f"metallic {metallic}", f"roughness {roughness}", f"normal_scale {normal_scale}",
              "emissive_color " + " ".join(map(str, emission)), f"emissive_intensity {emissive_intensity}",
              f"sampler linear linear linear {addressing} {addressing} {addressing} 6",
              *(f"{role}_texture {identifier}" for role, identifier in ids.items())]
    if room:
        fields.extend((f"window_room_depth_ratio {depth}", f"window_room_seed {seed}"))
    path.write_text("\n".join(fields) + "\n", encoding="utf-8")
    return path


def validate_material_ids(mapping):
    names = {}
    for material, entry in mapping.items():
        identifier = UUID(entry["id"])
        if identifier in names:
            raise ValueError(f"Material ID {identifier} is shared by {names[identifier]!r} and {material!r}")
        names[identifier] = material


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path)
    parser.add_argument("assets", type=Path)
    parser.add_argument("mapping", type=Path, help="JSON object keyed by authored Blender material name")
    args = parser.parse_args()
    mapping = json.loads(args.mapping.read_text(encoding="utf-8"))
    validate_material_ids(mapping)
    scene = json.loads((args.bundle / "scene.vice.json").read_text(encoding="utf-8"))
    if (scene["schema"], scene["version"]) != ("vice.blender.scene", 1):
        raise ValueError("Expected a VICE Blender scene version 1 package")
    optics = normal_vehicle_optics(args.bundle, scene, mapping)
    for material, binding in mapping.items():
        print(stage(args.bundle, args.assets, material, binding, optics=optics))


if __name__ == "__main__":
    main()
