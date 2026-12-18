"""Render neutral native fixtures for colored architectural glass compositing."""

from pathlib import Path
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
from PIL import Image
import numpy as np
S=Path(__file__).resolve().parents[2]
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--cli', type=Path, required=True)
parser.add_argument('--capture', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
args=parser.parse_args()
T=args.output.resolve()
T.mkdir(parents=True,exist_ok=True)
sys.path[:0]=[str(S/'scripts'),str(S/'tools'/'blender_export')]
from validate_dielectric_transport import create,resource
from stage_material import stage
os.environ['VICE_REFERENCE_DISABLE']='taa'
cli=args.cli.resolve()
cap=args.capture.resolve()
tintA=[.72,.35,.81,.12];tintB=[.44,.85,.56,.16]
color_back=(.82,.4,1.24)
dynamic=(.28,1.2,.61)
front=(.18,.45,.77)

def T0(factor):
  m=(1-factor[3])*np.asarray(factor[:3],dtype=float)
  f=.04
  return (1-f)**2*m/(1-(f*m)**2)

def project(root):
  create(root)
  A=root/'assets'
  original=(A/'materials'/'water.vmat').read_text()
  (A/'materials'/'water.vmat').unlink()
  auth=root/'author';auth.mkdir()
  doc={'schema':'vice.blender.scene','version':1,'warnings':[],'materials':{'Pane':{}}}
  (auth/'scene.vice.json').write_text(json.dumps(doc))
  shader=A/'shaders'/'water.hlsl'
  # The backing still uses the unchanged opaque legacy fragment.
  for k,rgb in [(11,color_back),(21,dynamic),(22,front)]:
    mat=original.replace('vice-render-material 5','vice-render-material 3').replace('vice_water_surface_fs','vice_surface_fs').replace(resource(4),resource(k))
    mat=mat.replace('base_color 0 0 0 0.5','base_color 0 0 0 1').replace('emissive_color 0 0 0','emissive_color '+' '.join(map(str,rgb))).replace('emissive_intensity 0','emissive_intensity 1')
    (A/'materials'/f'{k}.vmat').write_text(mat)
  mesh=A/'meshes'/'plane.vmesh'
  (A/'meshes/backing.vmesh').write_text(mesh.read_text().replace(resource(5),resource(12)))
  for k,col,em in [(4,tintA,[.06,.23,.04]),(14,tintB,[.19,.03,.10]),(15,[1,1,1,.14],[0,0,0]),(16,[1,1,1,.14],[0,0,0])]:
    mode='architectural_glass' if k==16 else 'colored_architectural_glass'
    mapping={'id':resource(k),'surface':mode,'channels':{},'uv':'UVMap','base_factor':col,'emissive_factor':em,
             'emissive_intensity':.15 if max(em)>0 else 0}
    stage(auth,A,'Pane',mapping)
  return A
def hdr(A,probe):
  hdr=A/'environment/unit.hdr'
  px=(80,150,192,129) if probe else (0,0,0,0)
  hdr.write_bytes(b'#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 4 +X 4\n'+bytes(px)*16)
def run(root,A,label,glass=[],probe=False,backing=11,frontblock=False,resolve=False,drawn=False):
  hdr(A,probe)
  w=A/'worlds/site.vworld'
  cfg='vice-world-source 1\nregion 1 10 0 0 0 0 0 0 full none\n'
  res=[5,12,*[x[0] for x in glass],*[backing]*(backing is not None),*[22]*frontblock]
  cfg+=''.join(f'resource {resource(i)}\n' for i in sorted(set(res)))
  cfg+= f'entity {resource(6)} spatial 0 3 0 1 transform -0.70710678 0 0 0.70710678 1 1 1 camera perspective 32 0.1 40 primary\n'
  for i,(k,h) in enumerate(glass):
    cfg+=f'entity {resource(30+i)} spatial 0 {h} 0 1 resource render_mesh {resource(5)} resource render_material {resource(k)}\n'
  if backing is not None:
    cfg+=f'entity {resource(13)} spatial 0 -1 0 1 resource render_mesh {resource(12)} resource render_material {resource(backing)}\n'
  if frontblock:
    cfg+=f'entity {resource(31+len(glass))} spatial 0 0.8 0 1 resource render_mesh {resource(12)} resource render_material {resource(22)}\n'
  w.write_text(cfg)
  o=subprocess.run([cli,'project','build',root/'water.viceproj'],capture_output=True)
  assert not o.returncode,(o.stdout+o.stderr)[-18000:]
  d=json.loads(o.stdout)['data']
  p=root/'render'
  p.mkdir();wn=241 if drawn else 65
  o=subprocess.run([cap,d['runtime_manifest'],d['runtime_content_root'],p,str(wn),str(wn),'3','2','0.01','1','0'],
                   env={**os.environ,'VICE_REFERENCE_DISABLE':'' if resolve else 'taa'},capture_output=True)
  assert not o.returncode,(o.stdout+o.stderr)[-16000:]
  hdr1=p/'0-raw.rgba16f'
  with hdr1.open('rb') as f: f.readline();data=np.frombuffer(f.read(),np.float16).reshape(wn,wn,4).astype(np.float32)
  if drawn:
     Image.open(p/'0-display.ppm').save(T/(label+'.png'))
  shutil.rmtree(p)
  print(label,data[wn//2,wn//2,:].tolist(),flush=True)
  return data
def test_stager(root,A):
  auth=root/'author'
  image=auth/'color.png'
  Image.new('RGBA',(2,2),(150,92,210,37)).save(image)
  bs=image.read_bytes()
  doc={'schema':'vice.blender.scene','version':1,'warnings':[],'materials':{'Pane':{}},
       'images':{'paint':{'source':'FILE','color_space':'sRGB','files':[{'path':image.name,'bytes':len(bs),'sha256':hashlib.sha256(bs).hexdigest()}]}}}
  (auth/'scene.vice.json').write_text(json.dumps(doc))
  out={}
  for k,added in [('rgb',{}),('rgba',{'alpha':{'image':'paint','component':'A'}})]:
      channels={'base_color':{'image':'paint'},**added}
      mat=stage(auth,A,'Pane',{'id':resource(23),'surface':'colored_architectural_glass','channels':channels,'uv':'UVMap'})
      fields=dict(line.split(' ',1) for line in mat.read_text().splitlines())
      texture=next((A/'textures').glob(fields['base_color_texture']+'.png'))
      with Image.open(texture) as im: alpha=im.getpixel((0,0))[3]
      out[k]=(fields['base_color'],alpha)
  assert out=={'rgb':('1 1 1 0',255),'rgba':('1 1 1 1',37)},out
  print('stager explicit absorbance controls',out,flush=True)
  return out

def center(a): return a[a.shape[0]//2,a.shape[1]//2,:3]
def maxerr(a,e): return float(np.max(np.abs(a-e)))

with tempfile.TemporaryDirectory(prefix='viceneutralglazing-',dir=T) as wr:
  p=Path(wr)/'project'
  A=project(p)
  table={}
  for label,args in [
      ('open',{}),('dynamic_open',{'backing':21}),('opaque_control',{'backing':None,'frontblock':True,'probe':True}),
      ('new_white',{'glass':[(15,0)],'probe':True}),('legacy_white',{'glass':[(16,0)],'probe':True}),
      ('a_black',{'glass':[(4,0)],'backing':None,'probe':True}),
      ('b_black',{'glass':[(14,-.35)],'backing':None,'probe':True}),
      ('bare_with_probe',{'probe':True}),
      ('ab_hdr',{'glass':[(4,0),(14,-.35)],'probe':True}),('ab_hdr_reordered_source',{'glass':[(14,-.35),(4,0)],'probe':True}),
      ('reverse_depth',{'glass':[(4,-.35),(14,0)],'probe':True}),
      ('dynamic_ab_hdr',{'glass':[(4,0),(14,-.35)],'backing':21,'probe':True}),
      ('ab_no_probe',{'glass':[(4,0),(14,-.35)],'probe':False}),('a_no_probe',{'glass':[(4,0)],'backing':None}),
      ('b_no_probe',{'glass':[(14,-.35)],'backing':None}),('ab_occluded',{'glass':[(4,0),(14,-.35)],'probe':True,'backing':None,'frontblock':True}),
  ]:
    table[label]=run(p,A,label,**args)
  a,b0=T0(tintA),T0(tintB)
  base=center(table['bare_with_probe'])
  R1=center(table['a_black']);R2=center(table['b_black'])
  reference_checks={
      'white_full_frame_preservation':maxerr(table['new_white'],table['legacy_white']),
      'stable_depth_sort':maxerr(table['ab_hdr'],table['ab_hdr_reordered_source']),
      'back_front_formula':maxerr(center(table['ab_hdr']),R1+a*(R2+b0*base)),
      'reverse_formula':maxerr(center(table['reverse_depth']),R2+b0*(R1+a*base)),
      'dynamic_delta':maxerr(center(table['dynamic_ab_hdr'])-center(table['ab_hdr']),a*b0*(center(table['dynamic_open'])-center(table['open']))),
      'empty_probe_formula':maxerr(center(table['ab_no_probe']),center(table['a_no_probe'])+a*(center(table['b_no_probe'])+b0*center(table['open']))),
      'opaque_depth_occlusion':maxerr(table['ab_occluded'],table['opaque_control']),
  }
  assert float(np.max(np.abs(center(table['reverse_depth'])-center(table['ab_hdr']))))>.012
  for k,e in reference_checks.items():
    assert e<.006,(k,e)
  x={'errors':reference_checks,'outputs':{k:center(v).tolist() for k,v in table.items()},'stager':test_stager(p,A)}
  (T/'engine_optics_result.json').write_text(json.dumps(x,indent=2))
  print(json.dumps(x,indent=2),flush=True)
