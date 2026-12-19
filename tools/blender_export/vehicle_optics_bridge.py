"""Normal static-material staging for explicitly authored vehicle optics."""
from io import BytesIO
from pathlib import Path
import re
import struct
from uuid import UUID, uuid5

from PIL import Image

from gltf_thin_glass import Raster
from package_audit import read_glb_json, verify_file
from vehicle_optics import Declaration, Lamp, PartKey, authored_optics, index, require

TAG = re.compile(r"[A-Za-z0-9_-]{1,64}\Z")
MAX_IMAGE_BYTES = 16 * 1024 * 1024
MAX_IMAGE_PIXELS = 16 * 1024 * 1024
WRAPS = {10497:"repeat", 33071:"clamp", 33648:"mirror"}


def embedded_texture_decoder(path, gltf):
    with path.open("rb") as f:
        f.seek(12)
        json_size, = struct.unpack("<I", f.read(4))
        f.seek(20 + json_size)
        bin_size, kind = struct.unpack("<I4s", f.read(8))
        payload = f.tell()
    buffers = gltf.get("buffers", ())
    require(kind == b"BIN\0" and payload + bin_size == path.stat().st_size and
            len(buffers) == 1 and "uri" not in buffers[0] and
            type(buffers[0].get("byteLength")) is int and 0 <= bin_size - buffers[0]["byteLength"] <= 3,
            "optical texture intake requires exact embedded GLB storage")
    cache = {}

    def decode(idx):
        if idx in cache:
            return cache[idx]
        tex = index(gltf.get("textures", ()), idx, "embedded texture")
        require(not tex.get("extensions"), "unsupported optical texture extension")
        sampler = {} if "sampler" not in tex else index(gltf.get("samplers", ()), tex["sampler"], "sampler")
        require(sampler.get("magFilter", 9729) == 9729 and sampler.get("minFilter", 9987) == 9987 and
                sampler.get("wrapS", 10497) in WRAPS and sampler.get("wrapT", 10497) in WRAPS,
                "optical texture sampler needs the existing linear trilinear path")
        image = index(gltf.get("images", ()), tex.get("source"), "embedded image")
        require("uri" not in image and image.get("mimeType") in ("image/png", "image/jpeg") and
                not image.get("extensions"), "unsupported external or alternate optical image representation")
        view = index(gltf.get("bufferViews", ()), image.get("bufferView"), "image byte view")
        begin, size = view.get("byteOffset", 0), view.get("byteLength")
        require(view.get("buffer") == 0 and type(begin) is int and type(size) is int and
                begin >= 0 and 0 < size <= MAX_IMAGE_BYTES and begin + size <= buffers[0]["byteLength"],
                "invalid embedded optical image range")
        with path.open("rb") as f:
            f.seek(payload + begin)
            packed = f.read(size)
        require(len(packed) == size, "truncated embedded optical image")
        with Image.open(BytesIO(packed), formats={"image/png":["PNG"],"image/jpeg":["JPEG"]}[image["mimeType"]]) as im:
            require(im.mode in ("L", "LA", "P", "RGB", "RGBA") and
                    im.width * im.height <= MAX_IMAGE_PIXELS and not getattr(im, "is_animated", False),
                    "optical textures must be bounded still 8-bit color or scalar images")
            data = im.convert("RGBA").tobytes()
            size = im.size
        cache[idx] = Raster(*size, data, (WRAPS[sampler.get("wrapS", 10497)], WRAPS[sampler.get("wrapT", 10497)]))
        return cache[idx]
    return decode


def normal_vehicle_optics(bundle, scene, mapping):
    """Validate the opt-in once before the ordinary staging loop writes files."""
    vehicle = scene.get("scene", {}).get("vice", {}).get("vehicle")
    optics = vehicle.get("optics") if isinstance(vehicle, dict) else None
    if optics is None:
        return {}
    require(vehicle.get("format") == "vice.vehicle-authoring.tagged.v1" and
            isinstance(optics, dict) and optics.get("format") == "vice.vehicle-optics.v1" and
            set(optics) <= {"format", "cabin", "front", "rear"} and isinstance(scene.get("glb"), dict),
            "invalid authored vehicle optics declaration")
    path = verify_file(bundle, scene["glb"])
    raw = read_glb_json(path)
    digest = scene["glb"]["sha256"]  # verify_file checked actual file bytes above.
    require(vehicle.get("source_sha256", digest) == digest, "stale authored vehicle source hash")
    tags = {}
    nodes = raw.get("nodes", ())
    for i, row in enumerate(nodes):
        node_tag = row.get("extras", {}).get("vice_vehicle_node") if isinstance(row.get("extras"), dict) else None
        if node_tag is not None:
            require(type(node_tag) is str and TAG.fullmatch(node_tag) and node_tag not in tags,
                    "vehicle node tags must be unique stable authored IDs")
            tags[node_tag] = i

    def subtree(roots):
        pending = list(roots)
        visited = set()
        require(len(nodes) <= 4096 and len(pending) <= len(nodes), "vehicle optical graph limit")
        while pending:
            index_ = pending.pop()
            node = index(nodes, index_, "optical graph node")
            require(index_ not in visited, "vehicle optical graph is cyclic or multi-owned")
            visited.add(index_)
            children = node.get("children", ())
            require(len(pending) + len(children) <= len(nodes), "vehicle optical graph limit")
            pending.extend(children)
        return visited

    selected_scene = vehicle.get("scene", raw.get("scene", 0))
    gltf_scene = index(raw.get("scenes", ()), selected_scene, "declared vehicle scene")
    chassis_tag = vehicle.get("chassis_node")
    require(type(chassis_tag) is str and chassis_tag in tags and
            tags[chassis_tag] in subtree(gltf_scene.get("nodes", ())), "authored chassis is not in the selected scene")
    chassis_members = subtree((tags[chassis_tag],))
    raw = {**raw, "scene": selected_scene}

    def ref(record):
        require(isinstance(record, dict) and set(record) == {"node", "primitive"} and
                type(record["node"]) is str and record["node"] in tags,
                "optical or lamp role needs an explicit, stable vehicle node tag and primitive")
        idx = tags[record["node"]]
        require(idx in chassis_members, "optical or lamp role is not owned by the declared chassis")
        node = nodes[idx]
        mesh_idx = node.get("mesh")
        mesh = index(raw.get("meshes", ()), mesh_idx, "bound optics mesh")
        q = index(mesh.get("primitives", ()), record["primitive"], "bound optics primitive")
        material = q.get("material")
        index(raw.get("materials", ()), material, "bound optics material")
        return PartKey(mesh_idx, record["primitive"], material)

    def lamp(x):
        if x is None:
            return None
        require(isinstance(x, dict) and "assembly" in x and set(x) <= {"assembly", "cover", "emitters"} and
                isinstance(x.get("emitters", []), list), "invalid authored lamp assembly roles")
        return Lamp(ref(x["assembly"]), ref(x["cover"]) if x.get("cover") is not None else None,
                    tuple(ref(q) for q in x.get("emitters", [])))

    cabin = optics.get("cabin", [])
    require(isinstance(cabin, list) and len(cabin) <= 64, "invalid authored cabin pane list")
    declared = Declaration(digest, tuple(ref(q) for q in cabin), lamp(optics.get("front")), lamp(optics.get("rear")))
    selection = authored_optics(raw, digest, declared, embedded_texture_decoder(path, raw))
    by_name = {}
    materials = raw.get("materials", ())
    for entry in selection:
        if entry.thin is None:
            continue  # Existing stock housing and emissive channels are untouched.
        gltf_mat = materials[entry.part.material]
        name = gltf_mat.get("name")
        require(type(name) is str and name in mapping and sum(m.get("name") == name for m in materials) == 1,
                "optical material needs one unambiguous existing VICE material ID mapping")
        binding = mapping[name]
        require(binding.get("texcoord", 0) == entry.thin.chart and
                binding.get("surface", "imported_thin_glass") == "imported_thin_glass" and
                not binding.get("channels") and not set(binding) - {"id", "surface", "uv", "texcoord", "channels"},
                "vehicle thin glass uses authored glTF factors/textures; don't override stock/manual material mappings")
        UUID(binding["id"])
        by_name[name] = entry
    for name, entry in by_name.items():
        # A material is an asset-level setting: never alter an unlisted
        # primitive (including scenery) just because it shares the source name.
        src = entry.part.material
        covered = {(s.part.mesh, s.part.primitive) for s in selection if s.thin is not None and s.part.material == src}
        users = {(mi, pi) for mi, m in enumerate(raw.get("meshes", ())) for pi, q in enumerate(m["primitives"])
                 if q.get("material") == src}
        require(covered == users, "glass material also serves an unlisted primitive; no automatic reassignment")
        for mi, pi in users:
            ext = materials[src].get("extensions", {}).get("KHR_materials_transmission", {})
            pbr = materials[src].get("pbrMetallicRoughness", {})
            if ext.get("transmissionTexture") or pbr.get("baseColorTexture") or pbr.get("metallicRoughnessTexture"):
                require(f"TEXCOORD_{entry.thin.chart}" in raw["meshes"][mi]["primitives"][pi]["attributes"],
                        "authored optical texture chart missing on a covered primitive")
    return by_name


def emit_staged_vehicle_glass(assets, mapping, selected):
    namespace = UUID(mapping["id"])
    ids = {role: uuid5(namespace, role) for role in ("base_color", "normal", "orm", "emissive")}
    thin = selected.thin
    shader_name = "vice_surface_v3.hlsl"
    shader_root = Path(__file__).resolve().parents[2] / "assets/shaders"
    shader_bytes = (shader_root / shader_name).read_bytes()
    for folder in ("textures", "materials", "shaders"):
        (assets / folder).mkdir(parents=True, exist_ok=True)
    rasters = (("base_color", Image.frombytes("RGBA", (thin.base.width, thin.base.height), thin.base.rgba8), "srgb"),
               ("normal", Image.new("RGBA", (1, 1), (128, 128, 255, 255)), "linear"),
               ("orm", Image.frombytes("RGBA", (thin.optical.width, thin.optical.height), thin.optical.rgba8), "linear"),
               ("emissive", Image.new("RGBA", (1, 1), (0, 0, 0, 255)), "srgb"))
    for role, im, space in rasters:
        uid = ids[role]
        relative = f"textures/{uid}.png"
        im.save(assets / relative)
        (assets / "textures" / f"{uid}.vtex").write_text(
            f'vice-texture-source 1\nid {uid}\nimage "{relative}"\ncolor_space {space}\n', encoding="utf-8")
    (assets / "shaders" / shader_name).write_bytes(shader_bytes)
    out = assets / "materials" / f"{namespace}.vmat"
    out.write_text(selected.v5_descriptor(namespace, ids["base_color"], ids["orm"], ids["normal"], ids["emissive"]),
                   encoding="utf-8")
    return out
