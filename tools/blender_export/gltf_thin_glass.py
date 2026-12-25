"""Typed, opt-in thin dielectric intake for an already validated glTF document.

The caller supplies decoded level-zero RGBA8 and normal VICE texture staging.
Alpha is coverage, never a synonym for transmission. Embedded channels keep
their color spaces; the existing RGB material path need not change.

Scope: ordinary thin OPAQUE/BLEND glass, one UV set/sampler, no volume or
additional optical lobes; unsupported combinations are refused, not flattened.
Double-sided materials use one face-aware dielectric on the same pane.
A caller may explicitly opt a known single sheet into the same treatment
when its authoring semantics require it; do not opt in closed layered meshes.

glTF 2.0 §5.22 and KHR_materials_transmission define the input semantics.
"""
from dataclasses import dataclass
import math

_FRAGMENT = "vice_imported_thin_glass_fs"

def unit(value):
    if type(value) not in (int, float) or not math.isfinite(value) or not 0 <= value <= 1:
        raise ValueError("Expected a finite unit-interval material factor")
    return value

def opt_texture(table, name):
    obj = table.get(name)
    if obj is None:
        return None
    if (not isinstance(obj, dict) or set(obj) - {"index", "texCoord"} or
            type(obj.get("index")) is not int or obj["index"] < 0 or
            type(obj.get("texCoord", 0)) is not int or obj.get("texCoord", 0) not in (0, 1)):
        raise ValueError("Unsupported glTF texture index/chart/transform")
    return obj["index"], obj.get("texCoord", 0)

@dataclass(frozen=True)
class Raster:
    width: int
    height: int
    rgba8: bytes
    address: tuple  # U,V already validated against source sampler at decode
    def validate(self):
        if not (type(self.width) is int and type(self.height) is int and 1 <= self.width <= 8192 and
                1 <= self.height <= 8192 and len(self.rgba8) == self.width*self.height*4 and
                len(self.address) == 2 and all(a in {"repeat","mirror","clamp"} for a in self.address)):
            raise ValueError("Invalid decoded RGBA8 source raster")
        return self

@dataclass(frozen=True)
class ThinGlassPlan:
    alpha_mode: str
    base_factor: tuple
    roughness_factor: float
    double_sided: bool
    chart: int
    base: Raster
    optical: Raster

    def source_descriptor(self, material_id, base_texture, optical_texture, flat_normal, blank_emissive,
                          *, authored_two_sided_sheet=False):
        if type(authored_two_sided_sheet) is not bool:
            raise ValueError("Two-sided sheet authoring opt-in must be boolean")
        ru,rv=self.base.address
        return (f'vice-render-material 5\nid {material_id}\nshader "shaders/vice_surface_v3.hlsl"\n'
                f'vertex vice_surface_vs\nfragment {_FRAGMENT}\n'
                + 'base_color ' + ' '.join(map(str,self.base_factor)) + '\n'
                + 'metallic 0\n' + ('thin_glass_two_sided 1\n' if
                                      self.double_sided or authored_two_sided_sheet else '')
                + f'roughness {self.roughness_factor}\n'
                + f'base_color_texture {base_texture}\nnormal_texture {flat_normal}\n'
                + f'orm_texture {optical_texture}\nemissive_texture {blank_emissive}\n'
                + f'normal_scale 0\nemissive_color 0 0 0\nemissive_intensity 0\n'
                + f'sampler linear linear linear {ru} {rv} repeat 4\n')

def plan_thin_glass(material, decode_rgba8):
    """Return an explicit plan, or None when authored transmission is zero.

    decode_rgba8(texture_index) accepts the real embedded texture. It may not
    substitute white or mark an sRGB scalar red channel as color. The Vulkan/
    Metal runtime inputs differ by texture binding: base sRGB, optical linear.
    """
    ext=material.get("extensions", {})
    t=ext.get("KHR_materials_transmission", {})
    factor=unit(t.get("transmissionFactor", 0))
    if factor == 0:
        return None                  # normal material intake still owns coverage
    pbr=material.get("pbrMetallicRoughness", {})
    mode=material.get("alphaMode","OPAQUE")
    if mode not in ("OPAQUE", "BLEND"):
        raise ValueError("Combined MASK plus optical transmission is not supported by this intake")
    if (set(ext)-{"KHR_materials_transmission"} or unit(pbr.get("metallicFactor",1)) != 0 or
        "normalTexture" in material or "occlusionTexture" in material or "emissiveTexture" in material or
        material.get("emissiveFactor",[0,0,0]) != [0,0,0]):
        raise ValueError("Additional optical lobes/material roles need explicit support")
    bf=tuple(unit(x) for x in pbr.get("baseColorFactor",[1,1,1,1]))
    if len(bf)!=4 or type(material.get("doubleSided",False)) is not bool:
        raise ValueError("Expected RGBA factors and an explicit two-sided boolean when present")
    bindings=(opt_texture(pbr,"baseColorTexture"),opt_texture(t,"transmissionTexture"),
              opt_texture(pbr,"metallicRoughnessTexture"))
    present=[q for q in bindings if q is not None]
    chart=present[0][1] if present else 0
    if any(q[1]!=chart for q in present):raise ValueError("Texture UV charts do not match")
    images=[decode_rgba8(q[0]).validate() if q is not None else None for q in bindings]
    real=[im for im in images if im is not None]
    first=real[0] if real else Raster(1,1,bytes([255]*4),("repeat","repeat"))
    size=(first.width,first.height,first.address)
    if any((im.width,im.height,im.address)!=size for im in real):
        raise ValueError("Thin-pane texture sizes/samplers do not match; do not resample silently")
    pixels=first.width*first.height
    base,transport,mr=images
    if base is None:
        base=Raster(first.width,first.height,bytes([255,255,255,255])*pixels,first.address)
    b=255 if mode=="BLEND" else 0
    packed=bytearray(pixels*4)
    for i in range(0,len(packed),4):
        packed[i:i+4]=bytes((round(factor*(transport.rgba8[i] if transport else 255)),
                             mr.rgba8[i+1] if mr else 255,b,255))
    return ThinGlassPlan(mode,bf,unit(pbr.get("roughnessFactor",1)),material.get("doubleSided",False),
                         chart,base,Raster(first.width,first.height,bytes(packed),first.address))
