#!/usr/bin/env python3
"""NRU 002: conventional exhaustive object-view learning on the full master.
Reference geometry only. Stored mask/depth, not final shaded RGB or scene images.
"""
import argparse
import collections
import fractions
import hashlib
import json
import math
import time
from pathlib import Path
import numpy as np
from numba import njit
from learn import read

SIDE=64
YAW=np.arange(0,360,15)
ELEV=np.arange(-90,91,30)

@njit(cache=True)
def raster(p,faces,n):
    zbuf=np.full((n,n),-2.0,np.float32)
    for k in range(len(faces)):
        a,b,c=p[faces[k,0]],p[faces[k,1]],p[faces[k,2]]
        ux,uy=b[0]-a[0],b[1]-a[1]
        vx,vy=c[0]-a[0],c[1]-a[1]
        det=ux*vy-uy*vx
        if abs(det)<1.e-10:continue
        inv=1.0/det
        x0=max(0,int(math.ceil(min(a[0],b[0],c[0])-.5)))
        x1=min(n-1,int(math.floor(max(a[0],b[0],c[0])-.5)))
        y0=max(0,int(math.ceil(min(a[1],b[1],c[1])-.5)))
        y1=min(n-1,int(math.floor(max(a[1],b[1],c[1])-.5)))
        for y in range(y0,y1+1):
            dy=y+.5-a[1]
            for x in range(x0,x1+1):
                dx=x+.5-a[0]
                u=(dx*vy-dy*vx)*inv
                v=(ux*dy-uy*dx)*inv
                if u>=-1.e-7 and v>=-1.e-7 and u+v<=1.0000001:
                    z=a[2]+u*(b[2]-a[2])+v*(c[2]-a[2])
                    if z>zbuf[y,x]:zbuf[y,x]=z
    return zbuf

def capture(vertices,faces,yaw,elev):
    a,b=np.radians([yaw,elev])
    ca,sa,cb,sb=np.cos(a),np.sin(a),np.cos(b),np.sin(b)
    right=np.array([ca,0,-sa])
    forward=np.array([sa*cb,sb,ca*cb])
    up=np.cross(forward,right)
    n=SIDE*2
    p=vertices@np.stack((right,-up,forward)).T
    p[:,:2]=n/2+p[:,:2]*(n/2-2)
    raw=raster(np.ascontiguousarray(p),faces,n)
    raw=raw.reshape(SIDE,2,SIDE,2)
    valid=raw>-1.5
    count=valid.sum(axis=(1,3))
    alpha=np.rint(count*255/4).astype(np.uint8)
    mean=(np.where(valid,raw,0).sum(axis=(1,3))/np.maximum(count,1))
    depth=np.where(count>0,np.clip(np.rint((mean+1)*32767)+1,1,65535),0).astype(np.uint16)
    return alpha,depth

def box():
    v=np.array([(x,y,z) for x in (-.5,.5) for y in (-.5,.5) for z in (-.5,.5)],dtype=np.float64)
    f=[]
    for axis in range(3):
        for val in (-.5,.5):
            ix=np.flatnonzero(v[:,axis]==val)
            f.extend([[ix[0],ix[1],ix[3]],[ix[0],ix[3],ix[2]]])
    return v,np.array(f,dtype=np.int32)

def sphere(foliage=False):
    rings,segs=(9,18) if foliage else (8,12)
    v=[];f=[]
    for i in range(rings+1):
        a=i*math.pi/rings
        for j in range(segs):
            b=j*2*math.pi/segs
            r=1
            if foliage:r+=.075*math.sin(5*b+2*a)+.055*math.cos(9*b-3*a)+.04*math.sin(7*a+4*b)
            v.append([.5*math.sin(a)*r*math.cos(b),.5*math.cos(a),.5*math.sin(a)*r*math.sin(b)])
    for i in range(rings):
        for j in range(segs):
            a=i*segs+j;b=(i+1)*segs+j;c=(i+1)*segs+(j+1)%segs;d=i*segs+(j+1)%segs
            if i>0:f.append([a,b,d])
            if i<rings-1:f.append([b,c,d])
    return np.array(v),np.array(f,dtype=np.int32)

def geometry(mesh,ratio):
    kind=mesh["type"]
    if kind=="box":v,f=box()
    elif kind=="uv_sphere":v,f=sphere()
    elif kind=="foliage_canopy":
        v,f=sphere(True)
    elif kind=="triangle_mesh":
        v=np.asarray(mesh["vertices"],dtype=np.float64)
        f=np.asarray(mesh["faces"],dtype=np.int32)
    else:raise ValueError("unsupported geometry "+kind)
    if v.ndim!=2 or v.shape[1]!=3 or f.ndim!=2 or f.shape[1]!=3 or not len(f) or not len(v):
        raise ValueError("invalid geometry array")
    if not np.isfinite(v).all() or f.min()<0 or f.max()>=len(v):raise ValueError("invalid mesh")
    v=v*np.array(ratio)
    # Exact bridge foliage facet recipe, in scaled local coordinates.
    if kind=="foliage_canopy":
        extra=[]
        for i in range(36):
            a=i*2.39996323;e=.35*math.sin(i*1.731)
            n=np.array([math.cos(e)*math.cos(a),math.sin(e),math.cos(e)*math.sin(a)])
            helper=np.array([0,1,0] if abs(n[1])<.8 else [1,0,0])
            tangent=np.cross(n,helper);tangent/=np.linalg.norm(tangent)
            center=n*np.array(ratio)*.5*.93
            width=(.12+.035*(i%3))*min(ratio[0],ratio[2]);height=width*(1.15+.20*(i%4))
            extra.extend([center-tangent*width*.45,center+np.array([0,height*.4,0]),
                          center+tangent*width*.4+np.array([0,height*.24,0])+n*height*.24])
        f=np.vstack((f,np.arange(len(v),len(v)+len(extra),dtype=np.int32).reshape(-1,3)))
        v=np.vstack((v,np.array(extra)))
    center=(v.min(axis=0)+v.max(axis=0))/2
    v-=center
    radius=float(np.linalg.norm(v,axis=1).max())
    if not math.isfinite(radius) or radius<=0:raise ValueError("zero radius")
    return np.ascontiguousarray(v/radius),np.ascontiguousarray(f),center.tolist(),radius

def catalogue(manifest):
    root=manifest.resolve().parent
    data=read(root,manifest.name)
    meshes={};instances={};materials={}
    for sector in data["sectors"]:
        for kind,field,target in (("geometry","meshes",meshes),("instances","instances",instances),
                                  ("materials","materials",materials)):
            for rel in sector.get(kind,[]):
                for v in read(root,rel).get(field,[]):
                    k=v["id"]
                    if k in target and target[k]!=v:raise ValueError("conflicting ID "+k)
                    target[k]=v
    groups={}
    mapping={}
    types=collections.Counter()
    for ident,v in sorted(instances.items()):
        mesh=meshes[v["geometry"]];kind=mesh["type"]
        size=[fractions.Fraction(str(x)) for x in v.get("size",[1,1,1])]
        if len(size)!=3 or min(size)<=0:raise ValueError("invalid size "+ident)
        scale=max(size);ratio=tuple(str(x/scale) for x in size)
        # Exact reuse only; no approximate merge of similar meshes in baseline.
        family=(mesh["id"] if kind=="triangle_mesh" else kind,ratio)
        if family not in groups:groups[family]={"mesh":mesh,"ids":[]}
        groups[family]["ids"].append(ident)
        mat=materials.get(v.get("material"),{})
        mapping[ident]={"family":family,"scale":float(scale),"position":v.get("position",[0,0,0]),
                        "rotationY":v.get("rotationY",0),"material":v.get("material"),
                        "transmission":mat.get("transmission",None)}
        types[kind]+=1
    return data.get("revision"),groups,mapping,dict(types)

def mask_error(a,b):
    a=a.astype(np.int16);b=b.astype(np.int16)
    return float(np.abs(a-b).sum(dtype=np.int64)/max(1,np.maximum(a,b).sum(dtype=np.int64)))

def depth_error(a,b,am,bm):
    both=(am>=128)&(bm>=128)
    if not np.any(both):return None
    return float(np.abs(a[both].astype(np.int32)-b[both].astype(np.int32)).mean()/65534)

def fit(v,f):
    alpha=np.empty((len(ELEV),len(YAW),SIDE,SIDE),np.uint8)
    depth=np.empty_like(alpha,dtype=np.uint16)
    for j,e in enumerate(ELEV):
        for i,a in enumerate(YAW):
            alpha[j,i],depth[j,i]=capture(v,f,a,e)
    return alpha,depth

def evaluate(v,f,alpha,depth):
    near=[];interp=[];dnear=[];dinterp=[]
    # Distinct half-step elevations and azimuths. No test samples in dictionary.
    for j in range(len(ELEV)-1):
        for i in range(0,len(YAW),2):
            a,e=capture(v,f,YAW[i]+7.5,ELEV[j]+15)
            k=(i+1)%len(YAW)
            corners=[(j,i),(j,k),(j+1,i),(j+1,k)]
            # Nearest ties resolved consistently at lower index.
            aa,dd=alpha[j,i],depth[j,i]
            near.append(mask_error(a,aa))
            de=depth_error(e,dd,a,aa)
            if de is not None:dnear.append(de)
            # Simple bilinear interpolation is a deliberately naive baseline.
            aa=np.rint(sum(alpha[x].astype(np.float32) for x in corners)/4).astype(np.uint8)
            weights=sum(alpha[x].astype(np.float32) for x in corners)
            dd=np.rint(sum(depth[x].astype(np.float32)*alpha[x] for x in corners)/np.maximum(weights,1)).astype(np.uint16)
            interp.append(mask_error(a,aa))
            de=depth_error(e,dd,a,aa)
            if de is not None:dinterp.append(de)
    def stats(x):
        return {"mean":float(np.mean(x)),"p95":float(np.percentile(x,95)),"max":float(max(x))} if x else None
    return {"nearest":stats(near),"bilinear":stats(interp),
            "depth_nearest":stats(dnear),"depth_bilinear":stats(dinterp),"views":len(near)}

def selftest():
    v,f=box();v/=np.linalg.norm(v,axis=1).max()
    a,d=capture(v,f,0,0)
    assert a[SIDE//2,SIDE//2]==255 and d[SIDE//2,SIDE//2]>32768
    assert a[0,0]==0 and d[0,0]==0
    assert np.array_equal(a,capture(v,f,180,0)[0])
    assert mask_error(a,a)==0 and mask_error(np.zeros_like(a),a)==1

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--scene",type=Path,required=True)
    p.add_argument("--out",type=Path,required=True)
    args=p.parse_args()
    args.out.mkdir(parents=True,exist_ok=True)
    masks=args.out/"patterns";masks.mkdir(exist_ok=True)
    start=time.perf_counter();selftest();warm=time.perf_counter()-start
    t=time.perf_counter();rev,groups,mapping,types=catalogue(args.scene);load=time.perf_counter()-t
    report=[];index={}
    t=time.perf_counter()
    for pid,(key,g) in enumerate(sorted(groups.items(),key=lambda kv:(-len(kv[1]["ids"]),kv[0]))):
        s=time.perf_counter()
        ratio=[float(fractions.Fraction(x)) for x in key[1]]
        v,f,center,radius=geometry(g["mesh"],ratio)
        gtime=time.perf_counter()-s;s=time.perf_counter()
        a,d=fit(v,f);learn=time.perf_counter()-s;s=time.perf_counter()
        quality=evaluate(v,f,a,d);validation=time.perf_counter()-s;s=time.perf_counter()
        path=masks/f"{pid:05d}.npz"
        np.savez_compressed(path,alpha=a,depth=d)
        store=time.perf_counter()-s
        row={"id":pid,"geometry":key[0],"kind":g["mesh"]["type"],"ratio":key[1],
             "instances":len(g["ids"]),"vertices":len(v),"triangles":len(f),
             "center":center,"radius":radius,"geometry_seconds":gtime,"learn_seconds":learn,
             "validation_seconds":validation,"store_seconds":store,"bytes":path.stat().st_size,
             "raw_bytes":a.nbytes+d.nbytes,"quality":quality}
        report.append(row);index[key]=pid
        with (args.out/"progress.jsonl").open("a",encoding="utf-8") as log:
            log.write(json.dumps(row)+"\n")
        if pid%25==0 or pid==len(groups)-1:
            print(f"{pid+1}/{len(groups)} families; {time.perf_counter()-t:.2f}s elapsed",flush=True)
    total=time.perf_counter()-t
    for v in mapping.values():v["family"]=index[v["family"]]
    (args.out/"instances.json").write_text(json.dumps(mapping,indent=2),encoding="utf-8")
    (args.out/"patterns.json").write_text(json.dumps(report,indent=2),encoding="utf-8")
    trained=sum(x["instances"] for x in report)
    assert trained==len(mapping)
    result={"revision":rev,"instances":len(mapping),"trained_instances":trained,"types":types,
            "families":len(report),"mask_side":SIDE,"supersampling":2,
            "train_yaw":YAW.tolist(),"train_elevation":ELEV.tolist(),
            "train_views":len(YAW)*len(ELEV)*len(report),
            "validation_views":sum(x["quality"]["views"] for x in report),
            "warmup_seconds":warm,"catalogue_seconds":load,"campaign_seconds":total,
            "learning_seconds":sum(x["learn_seconds"] for x in report),
            "validation_seconds":sum(x["validation_seconds"] for x in report),
            "compression_seconds":sum(x["store_seconds"] for x in report),
            "dictionary_bytes":sum(x["bytes"] for x in report),
            "raw_dictionary_bytes":sum(x["raw_bytes"] for x in report),
            "nearest_mean_family_error":float(np.mean([x["quality"]["nearest"]["mean"] for x in report])),
            "bilinear_mean_family_error":float(np.mean([x["quality"]["bilinear"]["mean"] for x in report])),
            "worst_family_bilinear_error":max(x["quality"]["bilinear"]["max"] for x in report),
            "slowest_families":sorted(report,key=lambda x:-x["learn_seconds"])[:10],
            "scope":"All source instances represented as local orthographic geometry, including transparent geometry as masks only. No RGB textures, lighting, composited scene, perspective, or runtime integration. Source instance-level authoring overrides not reproduced. Exact ratio/mesh family reuse only."}
    (args.out/"report.json").write_text(json.dumps(result,indent=2)+"\n",encoding="utf-8")
    print(json.dumps({k:v for k,v in result.items() if k!="slowest_families"},indent=2),flush=True)

if __name__=="__main__":main()
