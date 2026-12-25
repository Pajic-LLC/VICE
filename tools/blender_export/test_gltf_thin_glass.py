"""CPU-only semantics for the generic thin optical intake."""
from gltf_thin_glass import Raster, plan_thin_glass
from math import isclose

base=Raster(2,1,bytes([96,128,150,0, 180,194,220,192]),("repeat","repeat"))
trans=Raster(2,1,bytes([255,0,2,0, 64,255,253,255]),("repeat","repeat"))
control={0:base,1:trans}
material={"alphaMode":"BLEND","doubleSided":True,
    "pbrMetallicRoughness":{"metallicFactor":0,"baseColorTexture":{"index":0},"baseColorFactor":[1,1,1,.5]},
    "extensions":{"KHR_materials_transmission":{"transmissionFactor":.8,"transmissionTexture":{"index":1}}}}
m=plan_thin_glass(material,control.__getitem__)
assert m.base.rgba8==base.rgba8 and m.optical.rgba8==bytes([204,255,255,255,51,255,255,255])
assert m.double_sided and m.chart==0 and m.base_factor[3]==.5
assert m.source_descriptor('m','b','o','n','e').splitlines()[4]=='fragment vice_imported_thin_glass_fs'
two_desc=m.source_descriptor('m','b','o','n','e')
one=plan_thin_glass({**material,"doubleSided":False},control.__getitem__)
one_desc=one.source_descriptor('m','b','o','n','e')
assert two_desc==one_desc.replace('metallic 0\n','metallic 0\nthin_glass_two_sided 1\n')
assert one.source_descriptor('m','b','o','n','e',authored_two_sided_sheet=True)==two_desc
assert one.base==m.base and one.optical==m.optical
try: one.source_descriptor('m','b','o','n','e',authored_two_sided_sheet=1)
except ValueError: pass
else: raise AssertionError("Untyped sheet authoring was accepted")
opaque=plan_thin_glass({**material,"alphaMode":"OPAQUE"},control.__getitem__)
assert opaque.base==m.base and opaque.optical.rgba8[2::4]==b"\x00\x00"
assert plan_thin_glass({"alphaMode":"MASK"},control.__getitem__) is None
for bad in ({**material,"alphaMode":"MASK"}, {**material,"normalTexture":{"index":7}},
            {**material,"pbrMetallicRoughness":{"metallicFactor":1}},
            {**material,"pbrMetallicRoughness":{"metallicFactor":0,"baseColorTexture":{"index":0,"texCoord":1}}},
            {**material,"extensions":{**material["extensions"],"KHR_materials_volume":{"thicknessFactor":1}}}):
    try:plan_thin_glass(bad,control.__getitem__)
    except ValueError:pass
    else:raise AssertionError("Unsupported inputs must be refused")
# The opted-in blend composes through coverage independently of optical transmission.
def transmitted(one_pass,coverage):return 1+(one_pass-1)*coverage
assert transmitted(.1,0)==1 and isclose(transmitted(.1,1),.1)
assert isclose(transmitted(.8,.5),.9) and isclose(transmitted(.25,.5),.625)
print("thin_glass_cpu: 12 source/material/coverage controls passed")
