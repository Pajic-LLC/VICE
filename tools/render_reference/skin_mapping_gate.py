"""Diagnostic no-map VICE material authoring to Metal. Run in a new scratch folder."""
import json, os, subprocess, sys
from pathlib import Path
import numpy as np
import argparse
args=argparse.ArgumentParser()
args.add_argument('--out', type=Path, required=True, help='New directory used for temporary reference outputs')
args.add_argument('--tools', type=Path, required=True, help='Build tools directory containing vice_cli and render_reference')
args=args.parse_args();S=args.out.resolve()
S.mkdir(parents=True,exist_ok=False)
E=Path(__file__).resolve().parents[2]
sys.path[:0]=[str(E/'tools/blender_export'),str(E/'tools/render_reference')]
from stage_material import stage
from scenes import Fixture,uid,sun
env={**os.environ,"VICE_REFERENCE_DISABLE":"taa"}
bin=args.tools.resolve()
def run(cmd,path):
    with path.open('wb') as w: ret=subprocess.run(list(map(str,cmd)),env=env,stdout=w,stderr=subprocess.STDOUT).returncode
    if ret: raise RuntimeError(str(path)+': '+path.read_text()[-1500:])
def generate(p,kind,intensity):
    p.mkdir(exist_ok=True)
    f=Fixture(p,'Skin swatches',(0.,0.,4.4),0,'black',43)
    f.lights=[sun(-75,intensity,(1.,1.,1.))]
    auth=p/'author';auth.mkdir(exist_ok=True);matnames=['warm','gray']
    (auth/'scene.vice.json').write_text(json.dumps(dict(schema='vice.blender.scene',version=1,materials={n:{} for n in matnames},warnings=[])))
    for n,x,c in zip(matnames,[-.89,.89],[[.46,.23,.135,1],[.28,.28,.28,1]]):
        f.materials[n]={}
        m=stage(auth,f.assets,n,{'surface':'skin','channels':{},'base_factor':c,'id':uid('mat/'+n),'uv':'UVMap','roughness':.53})
        if kind=='ordinary': m.write_text(m.read_text().replace('fragment vice_skin_fs','fragment vice_surface_fs'))
        f.sphere(n,n,(x,0.,0.),.78)
    f.finish()
    return p/'reference.viceproj'
def capture(p,kind,intensity,views):
    project=generate(p,kind,intensity);run([bin/'vice_cli/vice','project','build',project],p/'cook.log')
    args=json.loads((p/'cook.log').read_text())['data']
    for v in views:
        dest=p/('view'+str(v));dest.mkdir(exist_ok=True)
        run([bin/'render_reference/vice_render_reference',args['runtime_manifest'],args['runtime_content_root'],dest,384,200,2,1,0,1,v],p/('view'+str(v)+'.log'))
def get(p,v):
    with (p/('view'+str(v))/'0-raw.rgba16f').open('rb') as s:
        s.readline();return np.frombuffer(s.read(),np.float16).reshape(200,384,4).astype(float)[:,:,:3]
if __name__=='__main__':
    for n,mode,l,vs in [('ordinary','ordinary',2.0,[0,1,2,4,5]),('skin','skin',2.0,[0,1,2,4,5]),('dark','skin',0,[0,4])]:
        p=S/n
        capture(p,mode,l,vs)
    old,new,dark=[S/k for k in ['ordinary','skin','dark']]
    b,a=get(old,4),get(new,4); speca,specb=get(new,5),get(old,5)
    albedo=get(new,1); normals=get(new,2)
    mask=(albedo[:,:,0]>.25)&(np.abs(albedo[:,:,0]-albedo[:,:,1])<.01)
    grazing=mask&(b.max(2)==0)&(a[:,:,0]>.0003)
    print('matched normal and base color?',np.allclose(normals,get(old,2),atol=0),np.allclose(albedo,get(old,1),atol=0))
    print('inside grazing band',grazing.sum(),'mean direct',a[grazing].mean(0),'before',b[grazing].mean(0))
    print('black skin no direct',get(dark,4)[mask].max(),'peak spec',speca[mask].max(),specb[mask].max())
    assert np.allclose(normals,get(old,2),atol=0) and np.allclose(albedo,get(old,1),atol=0)
    assert grazing.sum()>40 and np.allclose(b[grazing],0,atol=1e-6)
    avg=a[grazing].mean(0);assert avg[0]>avg[1]>avg[2]>=0 and get(dark,4)[mask].max()==0
    assert 0<speca[mask].max()<specb[mask].max()
    assert not np.any(speca[grazing]>.00003)
    print('PASS')
