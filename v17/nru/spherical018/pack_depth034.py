"""NRU034 depth-aware local HDR atlas from new native Cycles EXRs.
Store first-hit distance in A, zero for sky/invalid. No source geometry at playback.
"""
import argparse,json,math
from pathlib import Path
import numpy as np
from compose_shell026 import channels,get,rgb_exr,calibrate,direction_grid
from local_shell025 import sample_panorama
def nearest(im,d):
    h,w=im.shape[:2];u=((np.arctan2(d[...,0],d[...,2])/(2*np.pi)+.5)*w).astype(int)%w
    v=np.clip(((.5-np.arcsin(np.clip(d[...,1],-1,1))/np.pi)*h).astype(int),0,h-1)
    return im[v,u]
def pack(root,plan,out,side):
    shells=sorted(json.loads(plan.read_text())["shells"],key=lambda s:s["id"]);ids={s["id"]:i for i,s in enumerate(shells)}
    if len(shells)!=620:raise ValueError("unexpected shell count")
    w=side*2;cols=4096//w;rows=math.ceil(len(shells)*6/cols)
    atlas=np.zeros((rows*side,cols*w,4),"<f2");dirs=direction_grid(side,w);cal={};got=set();finite=0;sky=0
    for p in sorted(root.glob("*/shells/*/manifest.json")):
        m=json.loads(p.read_text());s=m["shell"];i=ids[s["id"]]
        if i in got or s!=shells[i]:raise ValueError("invalid shell")
        got.add(i);key=(p.parent/m["calibration"]).resolve()
        if key not in cal:cal[key]=calibrate(rgb_exr(key))[0]
        d=dirs@cal[key].T;anchors=np.asarray(m["anchors_world"])
        for j,name in enumerate(m["files"]):
            ch=channels(p.parent/name)
            rgb=get(ch,["Combined"],"RGB");position=get(ch,["Position"],"XYZ");z=get(ch,["Depth"],"Z")
            valid=(z>0)&(z<1e8)&np.isfinite(z)&np.isfinite(position).all(axis=-1)
            dist=np.linalg.norm(position-anchors[j],axis=-1)
            depth=np.where(valid&(dist<65504)&(dist>1e-5),dist,0)
            col=sample_panorama(rgb,d)
            depth=nearest(depth,d)
            if not np.isfinite(col).all() or not np.isfinite(depth).all():raise ValueError("invalid HDR")
            k=i*6+j;x=(k%cols)*w;y=(k//cols)*side
            atlas[y:y+side,x:x+w,:3]=np.clip(col,0,65504).astype(np.float16)
            atlas[y:y+side,x:x+w,3]=depth.astype(np.float16)
            finite+=int((depth>0).sum());sky+=int((depth==0).sum())
    if len(got)!=620 or finite==0 or sky==0:raise ValueError("incomplete or invalid depth bank")
    out.mkdir(parents=True,exist_ok=False);atlas.tofile(out/"light-depth.bin")
    data=dict(schema="NRU034-local-depth-v1",shells=len(got),probes=len(got)*6,width=cols*w,height=rows*side,columns=cols,probe_width=w,probe_height=side,finite_depth=finite,sky=sky,bytes=atlas.nbytes)
    (out/"manifest.json").write_text(json.dumps(data,indent=2));print("NRU034 depth atlas",json.dumps(data),flush=True)
if __name__=="__main__":
    p=argparse.ArgumentParser()
    for k in ("root","plan","out"):p.add_argument("--"+k,type=Path,required=True)
    p.add_argument("--side",type=int,default=64);a=p.parse_args();pack(a.root,a.plan,a.out,a.side)
