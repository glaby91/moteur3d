"""NRU024: repair authored mural coverage and test neutral mirror display.
Offline preparation from original scene descriptors; presentation uses learned
rectangular face patterns and legacy angular maps, no source triangles.
"""
import argparse,json,math,time
from pathlib import Path
import numpy as np
from PIL import Image
from runtime import Instance,Session,basis
from asset import Library
from bake_warp import read_scene
from spatial import blocks
from materials import load_texture,box_uv,sample_uv

class Faces:
    def __init__(self,texture,half,alpha):
        self.half=np.asarray(half);self.texture=texture;self.alpha=alpha
        self.rgba=self
        self.cache={}
    def select(self,normal):
        n=np.asarray(normal);axis=int(np.argmax(np.abs(n)))
        return axis,1 if n[axis]>=0 else -1
    def __getitem__(self,key):
        if key not in self.cache:
            axis,sign=key;n=np.zeros(3);n[axis]=sign
            u,v,_=basis(-n);ue=abs(u)@self.half;ve=abs(v)@self.half
            # Rectangular source footprint; sample in exact original parent coordinates.
            # Square logical atlas is avoided by the explicit face sampler below.
            self.cache[key]=(u,v,ue,ve,n)
        return self.cache[key]
    def sample_face(self,normal,sx,sy):
        u,v,ue,ve,n=self[self.select(normal)]
        points=sx[...,None]*u+sy[...,None]*v+n*self.half
        uv=box_uv(points,n,self.half*2,True)
        rgb=sample_uv(self.texture,uv,clamp=True)
        return np.concatenate((rgb,np.full(rgb.shape[:-1]+(1,),self.alpha,np.uint8)),axis=-1)

class Neutral:
    def __init__(self,old):
        self.old=old;self.rgba=self;self.depth=old.depth;self.cache={}
        self.shape=old.rgba.shape
    def select(self,d):return self.old.select(d)
    def __getitem__(self,k):
        if k not in self.cache:
            rgba=self.old.rgba[k].copy()
            # Diagnostic only: remove chromatic cast while retaining linear luminance.
            c=rgba[...,:3].astype(np.float32)/255
            c=np.where(c<=.04045,c/12.92,((c+.055)/1.055)**2.4)
            l=c@np.array([.2126,.7152,.0722],np.float32)
            y=np.where(l<=.0031308,12.92*l,1.055*l**(1/2.4)-.055)
            rgba[...,:3]=np.rint(np.clip(y,0,1)*255).astype(np.uint8)[...,None]
            self.cache[k]=rgba
        return self.cache[k]

class Maps:
    def __init__(self,lib,extra,neutral):self.lib=lib;self.extra=extra;self.neutral=neutral
    def __getitem__(self,k):
        if k in self.extra:return self.extra[k]
        if k in self.neutral:return Neutral(self.lib[k])
        return self.lib[k]

def main():
    p=argparse.ArgumentParser();p.add_argument('library',type=Path);p.add_argument('scene',type=Path);p.add_argument('out',type=Path);a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=True)
    m=json.loads((a.library/'scene.json').read_text());rev,t=read_scene(a.scene)
    objs=[Instance(**x) for x in m['instances']];lib=Library(a.library/'assets')
    remove=set();extra={};added=[];neutral=set();mural_report=[];mirror_report=[]
    # Index legacy positions for strict correspondence to authored boxes.
    for obj in t['instances'].values():
        mesh=t['geometry'][obj['geometry']];mat=t['materials'].get(obj.get('material'),{})
        if obj.get('material')=='v650_zorb_mirror':
            pos=np.asarray(obj.get('position',[0,0,0]))
            # Mirror instances may have local mesh offsets; match through catalogue separately below.
            mirror_report.append(dict(id=obj['id'],baseColor=mat.get('baseColor'),metallic=mat.get('metallic'),roughness=mat.get('roughness')))
        if mesh['type']!='box' or not (obj.get('material') in ('cse_energetik_fresco','cse_personnage_facade') or mat.get('name') in ('cse_energetik_fresco','cse_personnage_facade')):continue
        dims=np.asarray(obj.get('size',mesh.get('size',[1,1,1])),float);pos=np.asarray(obj.get('position',[0,0,0]),float)
        yaw=math.radians(float(obj.get('rotationY',0)));c,s=math.cos(yaw),math.sin(yaw)
        pieces=list(blocks(dims,2.)) if max(dims)>2 and min(dims)<=.5 and max(dims)/min(dims)>=4 else [(np.zeros(3),dims)]
        hits=[]
        for offset,step in pieces:
            x,y,z=offset;center=pos+np.array([c*x+s*z,y,-s*x+c*z])
            found=[i for i,o in enumerate(objs) if o.box_half is not None and np.allclose(o.center,center,rtol=0,atol=1e-6) and np.allclose(o.box_half,np.asarray(step)/2,rtol=0,atol=1e-6) and abs(o.yaw-yaw)<1e-6]
            if len(found)!=1:break
            hits.extend(found)
        if len(hits)!=len(pieces) or len(set(hits))!=len(hits) or remove.intersection(hits):continue
        tex=load_texture(a.scene.resolve().parent,t['pbr'].get(mat.get('textureSet'),{}))
        if tex is None:continue
        key='mural-'+str(len(added));half=dims/2
        extra[key]=Faces(tex,half,round(255*(1-np.clip(float(mat.get('transmission',0) or 0),0,1))))
        added.append(Instance(key,pos.tolist(),float(np.linalg.norm(half)),yaw,half.tolist()));remove.update(hits)
        mural_report.append(dict(id=obj['id'],pieces=len(hits),size=dims.tolist(),texture_shape=list(tex.shape)))
    print('MURAL_MATCHES',json.dumps(mural_report),flush=True)
    if not added: print('MURAL: no exact legacy mapping; retaining original surfaces',flush=True)
    # Identify mirror asset keys from exact catalogue placements rather than changing all materials.
    cat=json.loads((a.scene.parent/'nru024-placements.json').read_text())
    assets_path=a.scene.parent/'nru024-material-map.json'
    # Inspect source materials and positions before any substitution.
    candidates=[dict(id=o['id'],material=o.get('material'),geometry=t['geometry'][o['geometry']]['type'],position=o.get('position'),size=o.get('size')) for o in t['instances'].values() if any(k in str(o.get('material','')).lower() for k in ('fresco','fresque','personnage','mural'))]
    (a.out/'mural-candidates.json').write_text(json.dumps(candidates,indent=2))
    print('MURAL_CANDIDATES',json.dumps(candidates),flush=True)
    index={}
    for o in objs:index.setdefault(tuple(round(v,6) for v in o.center),[]).append(o)
    for q in cat:
        if not q['parent'].startswith('v650_zorb_facet_'):continue
        for o in index.get(tuple(round(v,6) for v in q['center']),[]):
            if abs(o.yaw-q['yaw'])<1e-6:neutral.add(o.asset)
    assert neutral,'no matched mirror keys'
    modified=[o for i,o in enumerate(objs) if i not in remove]+added
    points=np.array([q['center'] for q in cat if q['parent'].startswith('v650_zorb_facet_')]);center=(points.min(axis=0)+points.max(axis=0))/2
    cameras={'zorb':dict(eye=center+np.array([0.,-2.,22.]),target=center,hfov=65)}
    for k in ('v4_piscine','v4_place'):
        if k in m['cameras']:
            cam=m['cameras'][k];cameras[k]=dict(eye=cam['position'],target=cam['target'],hfov=float(cam.get('fovDegrees',70)))
    report=[]
    for name,kw in cameras.items():
        before,_=Session(lib).render((1920,1080),objs,**kw)
        after,_=Session(Maps(lib,extra,set())).render((1920,1080),modified,**kw)
        gray,_=Session(Maps(lib,extra,neutral)).render((1920,1080),modified,**kw)
        for tag,im in [('before',before),('mural',after),('neutral-test',gray)]:im.save(a.out/f'{name}-{tag}.png')
        report.append(dict(camera=name,mural_changed=int(np.count_nonzero(np.any(np.asarray(before)!=np.asarray(after),axis=2))),neutral_changed=int(np.count_nonzero(np.any(np.asarray(after)!=np.asarray(gray),axis=2)))))
    result=dict(murals=mural_report,mirror_material=mirror_report[:1],neutral_keys=len(neutral),frames=report,scope='neutral mirror diagnostic only, not physically correct reflections')
    (a.out/'report.json').write_text(json.dumps(result,indent=2));print('NRU024',json.dumps(result),flush=True)
    assert any(f['mural_changed']>0 for f in report),'mural not visibly repaired'
    assert any(f['neutral_changed']>0 for f in report),'mirror test no visible change'
if __name__=='__main__':main()
