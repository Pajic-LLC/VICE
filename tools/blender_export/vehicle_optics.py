"""Authored glTF vehicle optics; no filename, camera, or tint heuristics.

The caller supplies a validated glTF document and the digest of its actual
complete source bytes. The authored role declaration is verified against that
identity with normal downstream asset-ownership checks. It is authorization
to classify only listed parts, not to invent geometry or light behavior.
"""
from dataclasses import dataclass
import re
from typing import Callable
from gltf_thin_glass import Raster, ThinGlassPlan, plan_thin_glass

class UnresolvedOpticalRole(ValueError):
    """Absent or incompatible evidence. The approved stock draw stays intact."""

def require(condition, why):
    if not condition:
        raise UnresolvedOpticalRole(why)

@dataclass(frozen=True)
class PartKey:
    mesh: int
    primitive: int
    material: int

@dataclass(frozen=True)
class Lamp:
    # The assembly remains exactly as imported if emitters are not separately
    # authored. The transparent cover is never a handle for power or intensity.
    opaque_assembly: PartKey
    cover: PartKey | None = None
    emitters: tuple[PartKey, ...] = ()

@dataclass(frozen=True)
class Declaration:
    source_sha256: str
    cabin: tuple[PartKey, ...]
    front: Lamp | None = None
    rear: Lamp | None = None

@dataclass(frozen=True)
class AssetSelection:
    role: str
    node: int
    part: PartKey
    thin: ThinGlassPlan | None
    # The caller keeps the complete opaque/emissive glTF material intact.
    preserves_stock_material: bool
    can_bind_emitter: bool

    def v5_descriptor(self, material, base, optical, normal, emission):
        require(self.thin is not None, 'selection is not an approved optical cover')
        return self.thin.source_descriptor(material, base, optical, normal, emission)

def index(values, idx, name):
    require(type(idx) is int and 0 <= idx < len(values), 'bad ' + name + ' index')
    return values[idx]

def reachable_node_map(doc):
    # A file can have unused objects and aliases in other scenes. Resolve only
    # the declared/default glTF scene, and refuse instancing an authored part.
    nodes = doc.get('nodes', ())
    default_scene = index(doc.get('scenes', ()), doc.get('scene', 0), 'active scene')
    active = {}
    seen = set()
    pending = list(default_scene.get('nodes', ()))
    require(len(nodes) <= 4096 and len(pending) <= len(nodes), 'node limit')
    while pending:
        n = pending.pop()
        row = index(nodes, n, 'active node')
        require(n not in seen, 'vehicle node graph is cyclic or multi-owned')
        seen.add(n)
        if 'mesh' in row:
            mesh = row['mesh']
            index(doc.get('meshes', ()), mesh, 'active mesh')
            active.setdefault(mesh, []).append(n)
        kids = row.get('children', ())
        require(len(pending) + len(kids) <= len(nodes), 'vehicle node fan-out limit')
        pending.extend(kids)
    return active

def authored_optics(doc, actual_source_sha256: str, declared: Declaration,
                    decode_rgba8: Callable[[int], Raster]):
    require(isinstance(declared, Declaration) and type(actual_source_sha256) is str and
            re.fullmatch(r'[0-9a-f]{64}', actual_source_sha256) and
            declared.source_sha256 == actual_source_sha256, 'vehicle source identity differs')
    require(doc.get('asset', {}).get('version') == '2.0', 'only validated glTF 2.0')
    need_parts = reachable_node_map(doc)
    unique = set()
    results = []
    material_plans = {}
    preserved_materials = set()
    def select(role, ref, *, cover=False, can_bind_emitter=False):
        require(isinstance(ref, PartKey), 'not a declared primitive reference')
        m = index(doc['meshes'], ref.mesh, 'typed mesh')
        nodes = need_parts.get(ref.mesh, ())
        require(len(nodes) == 1, 'declared mesh is absent or instanced in the active scene')
        p = index(m.get('primitives', ()), ref.primitive, 'typed primitive')
        pid = (ref.mesh, ref.primitive)
        require(pid not in unique, 'one primitive cannot serve two optical or lamp roles')
        unique.add(pid)
        require(type(p.get('material')) is int and type(ref.material) is int and
                p['material'] == ref.material, 'declared material binding does not match glTF')
        mat = index(doc.get('materials', ()), ref.material, 'typed material')
        ext = mat.get('extensions', {})
        t = ext.get('KHR_materials_transmission', {}).get('transmissionFactor', 0.0)
        thin = None
        if cover:
            # Single-sided planar volume replacement is never guessed. A vehicle
            # opt-in requires authored doubleSided and the standard glTF lobe.
            require(mat.get('doubleSided') is True and
                    mat.get('alphaMode', 'OPAQUE') in ('OPAQUE', 'BLEND'), 'cover not an authored two-sided glTF sheet')
            require(ref.material not in preserved_materials, 'optical material is also bound to an opaque lamp role')
            if ref.material not in material_plans:
                try:
                    thin = plan_thin_glass(mat, decode_rgba8)
                except (ValueError, TypeError, KeyError, IndexError) as e:
                    raise UnresolvedOpticalRole('unsupported optical inputs; preserve stock, do not flatten') from e
                require(thin is not None and thin.double_sided, 'positive authored transmission is required')
                material_plans[ref.material] = thin
            thin = material_plans[ref.material]
        else:
            require(mat.get('alphaMode', 'OPAQUE') == 'OPAQUE' and type(t) in (int, float) and t == 0.0,
                    'assembly or emitter is not a separately authored opaque primitive')
            require(ref.material not in material_plans, 'opaque lamp material is also used for a cover')
            preserved_materials.add(ref.material)
            if can_bind_emitter:
                # This is necessary, not sufficient, for a driver-side light
                # bind. Source geometry/mount/axis must also be independently authored.
                has_emission = mat.get('emissiveTexture') is not None or any(
                    type(v) in (int, float) and v > 0 for v in mat.get('emissiveFactor', (0, 0, 0)))
                require(has_emission, 'declared isolated emitter has no authored emission')
        results.append(AssetSelection(role, nodes[0], ref, thin, not cover, can_bind_emitter))
    require(type(declared.cabin) is tuple and len(declared.cabin) <= 64, 'bad cabin pane declaration')
    for ref in declared.cabin:
        select('cabin_cover', ref, cover=True)
    for kind, lamp in (('front', declared.front), ('rear', declared.rear)):
        if lamp is None:
            continue
        require(isinstance(lamp, Lamp) and type(lamp.emitters) is tuple and len(lamp.emitters) <= 16,
                'bad lamp role declaration')
        select(kind + '_opaque_assembly', lamp.opaque_assembly)
        if lamp.cover is not None:
            select(kind + '_cover', lamp.cover, cover=True)
        for ref in lamp.emitters:
            # The opaque atlas housing is never auto-promoted to a separable
            # emitter merely because it contains emission texture samples.
            housing = lamp.opaque_assembly
            require(ref.material != housing.material, 'emitter shares opaque assembly material; no independent signal proven')
            select(kind + '_isolated_emitter', ref, can_bind_emitter=True)
    # All-or-nothing return: callers cannot stage any partial visual plan on an exception.
    return tuple(results)
