"""Sparse measured-view composition pilot. No invented angular observations or source mesh.
Orthographic camera shared by all instances; first-hit depth, linear alpha blend.
Unmeasured directions are rejected. Studio radiance is not contextual lighting.
"""
import argparse,json,math,time
from pathlib import Path
import numpy as np
from PIL import Image
from pack_raylearn020 import read_view

def compose(layers,w,h,background=(.025,.025,.025)):
    # Stable far-to-near per-pixel ordering; depth in shared world units.
    colors=np.zeros((len(layers),h,w,4),np.float32)
    depths=np.full((len(layers),h,w),-np.inf,np.float32)
    for k,(rgba,dep,x,y,base,radius,diameter) in enumerate(layers):
        n=rgba.shape[0]
        L,T,R,B=max(0,x),max(0,y),min(w,x+diameter),min(h,y+diameter)
        if L>=R or T>=B:continue
        ix=np.minimum(n-1,((np.arange(L-x,R-x)+.5)*n/diameter).astype(int))
        iy=np.minimum(n-1,((np.arange(T-y,B-y)+.5)*n/diameter).astype(int))
        c=rgba[iy[:,None],ix].astype(np.float32)/255
        d=dep[iy[:,None],ix]*radius+base
        rgb=c[...,:3]
        c[...,:3]=np.where(rgb<=.04045,rgb/12.92,((rgb+.055)/1.055)**2.4)
        colors[k,T:B,L:R]=c
        depths[k,T:B,L:R]=np.where(c[...,3]>0,d,-np.inf)
    order=np.argsort(-depths,axis=0,kind='stable')
    result=np.broadcast_to(np.array(background,np.float32),(h,w,3)).copy()
    yy,xx=np.indices((h,w))
    for k in order:
        c=colors[k,yy,xx]
        result=result*(1-c[...,3:])+c[...,:3]*c[...,3:]
    result=np.clip(result,0,1)
    result=np.where(result<=.0031308,12.92*result,1.055*result**(1/2.4)-.055)
    return np.rint(result*255).astype(np.uint8)

def main():
    p=argparse.ArgumentParser()
    p.add_argument('input',type=Path);p.add_argument('output',type=Path)
    a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
    names=('luminaire','lift','zorb')
    masters={}
    for name in names:
        root=a.input/name;m=json.loads((root/'manifest.json').read_text())
        assert m['resolution']==1024
        views={(v['elevation'],v['azimuth']):v for v in m['views']}
        assert len(views)==len(m['views'])==3
        masters[name]=(root,m,views)
    common=set.intersection(*(set(x[2]) for x in masters.values()))
    assert common=={(8,0),(8,16),(8,32)}
    report=[]
    for angle in sorted(common):
        layers=[];observations=[]
        for name,cx in zip(names,(350,960,1570)):
            root,m,views=masters[name];v=views[angle]
            rgba,d,lost=read_view(root/v['file'],m,v)
            # Equal scale in world units: 220 pixels per metre, no invented geometry.
            r=m['radius'];diameter=max(1,round(440*r))
            layers.append((rgba,d,cx-diameter//2,540-diameter//2,8.,r,diameter))
            Image.fromarray(rgba).save(a.output/f'{name}-{angle[1]:03d}.png')
            observations.append(dict(asset=name,source_sha=v['sha256'],radius=r,discarded=lost,visible=int(np.count_nonzero(rgba[...,3]))))
        start=time.perf_counter();frame=compose(layers,1920,1080);elapsed=time.perf_counter()-start
        Image.fromarray(frame).save(a.output/f'composition-{angle[1]:03d}.png')
        report.append(dict(angle=angle,seconds=elapsed,observations=observations))
    # Synthetic occlusion and alpha regression: nearer opaque red hides far green.
    red=np.array([[[255,0,0,255]]],np.uint8);green=np.array([[[0,255,0,255]]],np.uint8);d=np.zeros((1,1),np.float32)
    assert np.array_equal(compose([(red,d,0,0,1.,1.,1),(green,d,0,0,2.,1.,1)],1,1)[0,0],[255,0,0])
    (a.output/'report.json').write_text(json.dumps(dict(scope='studio display derivatives, orthographic diagnostic layout; not original scene; only measured directions',frames=report),indent=2))
if __name__=='__main__':main()
