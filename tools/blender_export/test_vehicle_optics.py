from copy import deepcopy
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from vehicle_optics import Declaration, Lamp, PartKey, UnresolvedOpticalRole, authored_optics
from gltf_thin_glass import Raster

def verify_authored_optics(cabin_out, rear_out):
    sha='b1'*32
    clear={'doubleSided':True,'alphaMode':'BLEND','pbrMetallicRoughness':{
        'metallicFactor':0,'baseColorTexture':{'index':0},'baseColorFactor':[1,.9,.8,1]},
        'extensions':{'KHR_materials_transmission':{'transmissionFactor':1.,'transmissionTexture':{'index':1}}}}
    rear=deepcopy(clear)
    rear['pbrMetallicRoughness']['baseColorFactor']=[.95,.22,.15,1]
    rear['extensions']['KHR_materials_transmission']['transmissionFactor']=.9405712474552304
    opaque={'doubleSided':True,'alphaMode':'OPAQUE','emissiveFactor':[.1,.1,.1],'emissiveTexture':{'index':17}}
    emit={'alphaMode':'OPAQUE','emissiveFactor':[1,0,0]}
    actual=[clear,opaque,rear,emit]
    refids=(0,0,1,1,2,3)
    d={'asset':{'version':'2.0'},'scene':0,'scenes':[{'nodes':[0]},{'nodes':[7]}],
       'nodes':[{'children':[1,2,3,4,5,6]},*({'mesh':i} for i in range(6)),{'mesh':0}],
       'meshes':[{'primitives':[{'material':m}]} for m in refids], 'materials':actual}
    c0=PartKey(0,0,0);c1=PartKey(1,0,0);front=PartKey(2,0,1);back=PartKey(3,0,1);shell=PartKey(4,0,2);led=PartKey(5,0,3)
    decl=Declaration(sha,(c0,c1),Lamp(front),Lamp(back,shell))
    pixels=[Raster(1,1,bytes([208,200,180,150]),('repeat','repeat')),Raster(1,1,bytes([211,5,10,255]),('repeat','repeat'))]
    r=authored_optics(d,sha,decl,pixels.__getitem__)
    assert [c.role for c in r]==['cabin_cover','cabin_cover','front_opaque_assembly','rear_opaque_assembly','rear_cover']
    assert r[0].thin is r[1].thin and r[4].thin is not r[0].thin
    assert r[2].preserves_stock_material and r[3].preserves_stock_material and r[2].thin is None and r[3].thin is None
    assert not any(x.can_bind_emitter for x in r)
    assert r[4].thin.base_factor==(0.95,.22,.15,1.) and r[4].thin.optical.rgba8[0]==round(211*.9405712474552304)
    assert r[0].thin.base.rgba8==pixels[0].rgba8 and r[4].thin.base.rgba8==pixels[0].rgba8
    explicit=authored_optics(d,sha,Declaration(sha,(c0,),Lamp(front),Lamp(back,shell,(led,))),pixels.__getitem__)
    assert explicit[-1].can_bind_emitter and explicit[-1].preserves_stock_material and explicit[-1].thin is None
    def reject(dd, pp=decl, h=sha):
        try:authored_optics(dd,h,pp,pixels.__getitem__)
        except UnresolvedOpticalRole:return
        raise AssertionError('unproved optical role was admitted')
    reject(d,decl,'b2'*32)
    reject(d,Declaration(sha,(c0,c0),Lamp(front),Lamp(back,shell)))
    reject(d,Declaration(sha,(PartKey(0,0,2),),Lamp(front),Lamp(back,shell)))
    reject(d,Declaration(sha,(c0,),Lamp(front,front),Lamp(back,shell)))
    reject(d,Declaration(sha,(c0,),Lamp(front,back),Lamp(back,shell)))
    reject(d,Declaration(sha,(c0,),Lamp(front),Lamp(back,shell,(shell,))))
    reject(d,Declaration(sha,(c0,),Lamp(front),Lamp(back,shell,(front,))))
    v=deepcopy(d);v['nodes'][0]['children'].append(7);reject(v)
    v=deepcopy(d);v['nodes'][1]['children']=[0];reject(v)
    v=deepcopy(d);v['nodes'][0]['children'].remove(5);reject(v)
    v=deepcopy(d);v['materials'][2]['doubleSided']=False;reject(v)
    v=deepcopy(d);v['materials'][2]['alphaMode']='MASK';reject(v)
    v=deepcopy(d);v['materials'][2]['emissiveFactor']=[1,0,0];reject(v)
    v=deepcopy(d);v['materials'][2]['extensions']['KHR_materials_transmission']['transmissionFactor']=0;reject(v)
    v=deepcopy(d);v['materials'][2]['extensions']['KHR_materials_volume']={};reject(v)
    v=deepcopy(d);v['materials'][3]={};reject(v,Declaration(sha,(c0,),Lamp(front),Lamp(back,shell,(led,))))
    ids=[f'aaaa0000-0000-4000-8000-{i:012d}' for i in range(1,6)]
    for role,path in ((r[0],cabin_out),(r[4],rear_out)):
        text=role.v5_descriptor(*ids)
        assert 'thin_glass_two_sided 1\n' in text and 'metallic 0\n' in text
        path.write_text(text)
    print('generic glTF importer: shared cabin optic and independent rear cover, 16 unresolved cases fail closed; no automatic signals')

class AuthoredOpticsChecks(unittest.TestCase):
    def test_closed_role_selection(self):
        with TemporaryDirectory(prefix="vehicle-optics-self-test-") as d:
            verify_authored_optics(Path(d) / "cabin.vmat", Path(d) / "rear.vmat")

if __name__ == "__main__":
    if len(sys.argv) == 3:
        verify_authored_optics(Path(sys.argv[1]), Path(sys.argv[2]))
    else:
        unittest.main()
