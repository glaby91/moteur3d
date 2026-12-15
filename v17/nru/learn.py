#!/usr/bin/env python3
"""NRU 001: learn shared orthographic box silhouette patterns offline.
Only opaque box mask geometry is supported. No textures or scene rendering yet.
"""
import argparse
import collections
import fractions
import json
import math
from pathlib import Path

SIDE=32
Q=256
LIMIT=0.02
ELEVATIONS=(0,30,60)

def spans(ratio,yaw,elev):
    """Reference: project eight corners, compute convex hull, intersect scanlines."""
    a,b=math.radians(yaw),math.radians(elev)
    sa,ca,sb,cb=math.sin(a),math.cos(a),math.sin(b),math.cos(b)
    radius=math.sqrt(sum(v*v for v in ratio))
    scale=(SIDE-2)/(2*radius)
    pts=[]
    for x in (-ratio[0],ratio[0]):
        for y in (-ratio[1],ratio[1]):
            for z in (-ratio[2],ratio[2]):
                pts.append((SIDE/2+(x*ca-z*sa)*scale,
                            SIDE/2-(y*cb-(x*sa+z*ca)*sb)*scale))
    pts=sorted(set(pts))
    def cross(a,b,c):
        return (b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0])
    def chain(seq):
        out=[]
        for p in seq:
            while len(out)>1 and cross(out[-2],out[-1],p)<=1.e-10:
                out.pop()
            out.append(p)
        return out
    hull=chain(pts)[:-1]+chain(reversed(pts))[:-1]
    result=[]
    for y in range(SIDE):
        yy=y+.5
        xs=[]
        for p,t in zip(hull,hull[1:]+hull[:1]):
            if min(p[1],t[1])<=yy<max(p[1],t[1]):
                xs.append(p[0]+(t[0]-p[0])*(yy-p[1])/(t[1]-p[1]))
        if xs:
            l,r=min(xs),max(xs)
        else:
            l=r=min(hull,key=lambda p:abs(p[1]-yy))[0]
        result.append(tuple(max(0,min(SIDE*Q,round(v*Q))) for v in (l,r)))
    return result

def interpolate(a,b,i,n):
    return [tuple((x*(n-i)+y*i+n//2)//n for x,y in zip(p,q)) for p,q in zip(a,b)]

def error(a,b):
    # Symmetric difference of silhouette scanline intervals / union area.
    diff=union=0
    for (l,r),(p,q) in zip(a,b):
        overlap=max(0,min(r,q)-max(l,p))
        area=(r-l)+(q-p)
        diff+=area-2*overlap
        union+=area-overlap
    return diff/max(1,union)

def learn(ratio,elev):
    refs=[spans(ratio,a,elev) for a in range(91)]
    keys={0,90}
    def split(lo,hi):
        if hi-lo<=1:return
        err,at=max((error(refs[k],interpolate(refs[lo],refs[hi],k-lo,hi-lo)),k)
                   for k in range(lo+1,hi))
        if err>LIMIT:
            keys.add(at)
            split(lo,at)
            split(at,hi)
    split(0,90)
    keys=sorted(keys)
    # Independent half-degree evaluation. Never describe this as a continuous bound.
    worst=0.
    total=0.
    count=0
    for lo,hi in zip(keys,keys[1:]):
        for k in range(2*lo+1,2*hi,2):
            e=error(spans(ratio,k/2,elev),interpolate(refs[lo],refs[hi],k-2*lo,2*(hi-lo)))
            worst=max(worst,e);total+=e;count+=1
    return [(k*10,refs[k]) for k in keys],worst,total/count

def read(root,rel):
    path=(root/rel).resolve()
    if not path.is_relative_to(root):raise ValueError("outside scene root")
    return json.loads(path.read_text(encoding="utf-8-sig"))

def ratio_key(size):
    if len(size)!=3:raise ValueError("expected XYZ size")
    vals=[fractions.Fraction(str(x)) for x in size]
    if min(vals)<=0:raise ValueError("nonpositive dimensions")
    return tuple(str(x/max(vals)) for x in vals)

def groups_from_master(manifest):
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
    groups=collections.defaultdict(list)
    skipped=collections.Counter()
    for ident,v in instances.items():
        mesh=meshes[v["geometry"]]
        mat=materials.get(v.get("material"))
        if mesh.get("type")!="box":
            skipped["non_box"]+=1;continue
        if mat is None or float(mat.get("transmission",0))>0:
            skipped["unknown_or_transmissive_material"]+=1;continue
        try:key=ratio_key(v.get("size",mesh.get("size",[])))
        except (ValueError,TypeError,ZeroDivisionError):
            skipped["invalid_size"]+=1;continue
        groups[key].append(ident)
    return data.get("revision"),len(instances),groups,dict(skipped)

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--scene",type=Path)
    p.add_argument("--out",type=Path,required=True)
    p.add_argument("--max-shapes",type=int,default=8)
    args=p.parse_args()
    if not 1<=args.max_shapes<=128:raise ValueError("max-shapes out of range")
    if args.scene:
        rev,total,groups,skipped=groups_from_master(args.scene)
    else:
        rev,total,skipped="synthetic",1000,{}
        groups={ratio_key([4,.25,4]):["tile"+str(i) for i in range(800)],
                ratio_key([1,4,1]):["column"+str(i) for i in range(200)]}
    selected=sorted(groups.items(),key=lambda kv:(-len(kv[1]),kv[0]))[:args.max_shapes]
    if not selected:raise ValueError("no eligible shapes")
    args.out.mkdir(parents=True,exist_ok=True)
    rows=[];report=[]
    for pid,(ratio,ids) in enumerate(selected):
        dims=[float(fractions.Fraction(v)) for v in ratio]
        for elevation in ELEVATIONS:
            states,worst,mean=learn(dims,elevation)
            rows.append(f"{pid} {elevation} {len(states)}")
            for angle,mask in states:
                rows.append(str(angle)+" "+" ".join(str(x) for lr in mask for x in lr))
            report.append({"pattern":pid,"ratio":ratio,"elevation":elevation,"instances":len(ids),
                           "states":len(states),"held_out_max":worst,"held_out_mean":mean})
    (args.out/"dictionary.nru").write_text(f"NRU1 {SIDE} {len(report)}\n"+"\n".join(rows)+"\n",encoding="ascii")
    (args.out/"instances.json").write_text(json.dumps({ident:pid for pid,(_,ids) in enumerate(selected)
                                                      for ident in ids},indent=2),encoding="utf-8")
    n=sum(v["states"] for v in report)
    # 2 uint16 endpoints/row + uint16 angle, not text serialization size.
    result={"source":rev,"instances":total,"eligible_box_instances":sum(map(len,groups.values())),
            "unique_aspect_ratios":len(groups),"selected_instances":sum(len(ids) for _,ids in selected),
            "skipped":skipped,"patterns":len(selected),"angular_states":n,
            "full_360_degree_states":360*len(report),
            "packed_state_bytes":n*(2+4*SIDE),
            "full_360_degree_packed_bytes":360*len(report)*(2+4*SIDE),
            "dictionary_file_bytes":(args.out/"dictionary.nru").stat().st_size,
            "validation":report,
            "limitations":"Orthographic opaque box silhouettes only; fixed elevation bands; scanline mask area error only; no texture/depth/full-scene rendering."}
    (args.out/"report.json").write_text(json.dumps(result,indent=2)+"\n",encoding="utf-8")
    print(json.dumps(result,indent=2))
    assert n<=91*len(report)
    assert all(0<=v["held_out_max"]<=1 for v in report)

if __name__=="__main__":main()
