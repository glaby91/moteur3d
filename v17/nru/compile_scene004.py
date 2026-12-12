#!/usr/bin/env python3
"""Compile the immutable WARP master and its learned 002/003 patterns to NRU scene 004.

Exact source transforms and source geometry remain available for the near-field.
The compiled scene is separate from master. No final texture or lighting bake.
"""
import argparse
import collections
import fractions
import json
import math
import struct
import time
from pathlib import Path
import numpy as np
import baseline002 as base

def put(f,fmt,*values):
    f.write(struct.pack("<"+fmt,*values))

def pack_atlas(src,dst):
    # Random-access sparse rows; no full atlas decompression at runtime.
    with np.load(src,allow_pickle=False) as data:
        a,d=data["alpha"],data["depth"]
        ys=np.asarray(data["yaw"] if "yaw" in data else base.YAW,dtype=np.int16)
        es=np.asarray(data["elevation"] if "elevation" in data else base.ELEV,dtype=np.int16)
    if a.shape!=(len(es),len(ys),64,64) or a.dtype!=np.uint8 or d.shape!=a.shape or d.dtype!=np.uint16:
        raise ValueError("invalid atlas "+str(src))
    if len(ys)<2 or len(es)<2 or np.any(np.diff(ys)<=0) or np.any(np.diff(es)<=0):
        raise ValueError("invalid atlas angle grid")
    with dst.open("wb") as f:
        f.write(b"NRA4");put(f,"HH",len(ys),len(es))
        f.write(ys.astype("<i2").tobytes());f.write(es.astype("<i2").tobytes())
        index=f.tell();f.write(bytes(8*len(ys)*len(es)))
        offsets=[]
        for j in range(len(es)):
            for i in range(len(ys)):
                offsets.append(f.tell())
                mask,dep=a[j,i],d[j,i]
                runs=[]
                for y in range(64):
                    xs=np.flatnonzero(mask[y])
                    if not len(xs):continue
                    for part in np.split(xs,np.flatnonzero(np.diff(xs)>1)+1):
                        l,r=int(part[0]),int(part[-1])+1
                        arr=np.empty((r-l,3),np.uint8)
                        arr[:,0]=mask[y,l:r]
                        arr[:,1]=dep[y,l:r]&255
                        arr[:,2]=dep[y,l:r]>>8
                        runs.append((y,l,r-l,arr.tobytes()))
                put(f,"H",len(runs))
                for y,l,n,payload in runs:
                    put(f,"BBB",y,l,n);f.write(payload)
        f.seek(index)
        for offset in offsets:put(f,"Q",offset)

def pack_mesh(dst,v,f):
    with dst.open("wb") as out:
        out.write(b"NRG4");put(out,"II",len(v),len(f))
        out.write(np.asarray(v,dtype="<f4").tobytes())
        out.write(np.asarray(f,dtype="<u4").tobytes())

def read_assets(manifest):
    root=manifest.resolve().parent
    data=base.read(root,manifest.name)
    mats={};cams={}
    for sector in data["sectors"]:
        for kind,field,target in (("materials","materials",mats),("cameras","cameras",cams)):
            for rel in sector.get(kind,[]):
                for v in base.read(root,rel).get(field,[]):
                    k=v["id"]
                    if k in target and target[k]!=v:raise ValueError("conflicting asset "+k)
                    target[k]=v
    return mats,cams

def color(mat):
    raw=mat.get("baseColor",[.6,.6,.6])
    if len(raw)!=3:return 0x999999
    # Flat preview, not final PBR or texture albedo. Encode linear color to display RGB.
    vals=[round(255*max(0,min(1,float(x)))**(1/2.2)) for x in raw]
    return (vals[0]<<16)|(vals[1]<<8)|vals[2]

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--scene",type=Path,required=True)
    p.add_argument("--baseline",type=Path,required=True)
    p.add_argument("--learned",type=Path,help="optional completed NRU 003 artifact")
    p.add_argument("--out",type=Path,required=True)
    args=p.parse_args()
    t=time.perf_counter()
    args.out.mkdir(parents=True,exist_ok=True)
    families=args.out/"families";families.mkdir(exist_ok=True)
    rows=json.loads((args.baseline/"patterns.json").read_text())
    rev,groups,instances,types=base.catalogue(args.scene)
    mats,cams=read_assets(args.scene)
    ordered=sorted(groups.items(),key=lambda kv:(-len(kv[1]["ids"]),kv[0]))
    assert len(ordered)==len(rows)
    learned=None
    if args.learned:
        lr=json.loads((args.learned/"report.json").read_text())
        assert lr["revision"]==rev and lr["families"]==len(rows)
        learned=json.loads((args.learned/"families.json").read_text())
        assert len(learned)==len(rows)
    records=[];family_ids={};atlas_bytes=mesh_bytes=point_bytes=0
    point_models=set()
    for pid,(key,g) in enumerate(ordered):
        row=rows[pid]
        assert row["id"]==pid and row["geometry"]==key[0] and tuple(row["ratio"])==key[1]
        family_ids[key]=pid
        kind=g["mesh"]["type"]
        ratio=[float(fractions.Fraction(x)) for x in key[1]]
        v,f,center,radius=base.geometry(g["mesh"],ratio)
        model=-1;mode=0
        # Boxes are analytic planar patterns; no atlas duplication.
        if kind=="box":
            mode=0
        else:
            mode=1
            gp=families/f"{pid:05d}.geo"
            pack_mesh(gp,v,f);mesh_bytes+=gp.stat().st_size
            if learned is None:
                src=args.baseline/"patterns"/f"{pid:05d}.npz"
                dst=families/f"{pid:05d}.atlas"
                pack_atlas(src,dst);atlas_bytes+=dst.stat().st_size
            else:
                lr=learned[pid]
                assert lr["id"]==pid and lr["geometry"]==key[0] and tuple(lr["ratio"])==key[1]
                # Calibration-only safety gate. Retain exact geometry for poorly learned families.
                quality=lr["hybrid_calibration"]["mask"]
                if quality["mean"]>.30 or quality["max"]>.65:
                    mode=3
                elif lr["hybrid_type"]=="atlas":
                    src=args.learned/"hybrid_atlases"/f"{pid:05d}.npz"
                    dst=families/f"{pid:05d}.atlas"
                    pack_atlas(src,dst);atlas_bytes+=dst.stat().st_size
                else:
                    mode=2
                    model=int(lr["model"])
                    if model not in point_models:
                        from export003 import export
                        dst=families/f"{model:05d}.nrp"
                        export(args.learned/"models"/f"{model:05d}.npz",dst)
                        point_models.add(model);point_bytes+=dst.stat().st_size
        records.append(dict(id=pid,mode=mode,kind=kind,ratio=ratio,center=center,radius=radius,
                            model=model,instances=len(g["ids"]),triangles=len(f)))
        if pid%100==0 or pid==len(ordered)-1:
            print(f"{pid+1}/{len(ordered)} families; atlas {atlas_bytes/1e6:.1f} MB; {time.perf_counter()-t:.2f}s",flush=True)
    object_report=[]
    with (args.out/"scene.nru").open("wb") as out:
        out.write(b"NRS4");put(out,"III",len(records),len(instances),len(cams))
        for rec in records:
            put(out,"Iii7f",rec["id"],rec["mode"],rec["model"],*rec["ratio"],*rec["center"],rec["radius"])
        for ident,inst in sorted(instances.items()):
            fid=family_ids[inst["family"]];rec=records[fid]
            mat=mats.get(inst["material"],{})
            trans=float(mat.get("transmission",0) or 0)
            # Same rotation convention as the bridge; authored spheres ignore Y rotation.
            rotation=float(inst.get("rotationY",0) or 0) if rec["kind"] in ("box","triangle_mesh") else 0.
            rgb=color(mat)
            opacity=max(16,min(255,round(255*(1-max(0,min(1,trans))))))
            put(out,"I5fIB",fid,*inst["position"],inst["scale"],rotation,rgb,opacity)
            object_report.append({"id":ident,"family":fid,"material":inst["material"],
                                  "opacity":opacity,"position":inst["position"],"scale":inst["scale"],
                                  "rotationY":rotation})
        for name,cam in sorted(cams.items()):
            tag=name.encode("utf-8")
            if len(tag)>255:raise ValueError("camera ID too long")
            put(out,"B",len(tag));out.write(tag)
            put(out,"7f",*cam["position"],*cam["target"],float(cam.get("fovDegrees",70)))
    report={"revision":rev,"instances":len(instances),"families":len(records),"types":types,
            "camera_count":len(cams),"camera_ids":sorted(cams),
            "analytic_box_instances":sum(x["instances"] for x in records if x["mode"]==0),
            "atlas_families":sum(x["mode"]==1 for x in records),
            "learned_point_families":sum(x["mode"]==2 for x in records),
            "exact_only_families":sum(x["mode"]==3 for x in records),
            "atlas_bytes":atlas_bytes,"near_geometry_bytes":mesh_bytes,
            "optional_point_models":len(point_models),"optional_point_bytes":point_bytes,
            "scene_index_bytes":(args.out/"scene.nru").stat().st_size,
            "compile_seconds":time.perf_counter()-t,
            "limitations":"Flat material color only; no textures, lighting or refraction. Local orthographic learned masks/depth, exact source geometry as close-range fallback. Instance-level authoring overrides are not reproduced. Source scene never modified."}
    (args.out/"report.json").write_text(json.dumps(report,indent=2)+"\n")
    (args.out/"objects.json").write_text(json.dumps(object_report,indent=2)+"\n")
    (args.out/"families.json").write_text(json.dumps(records,indent=2)+"\n")
    print(json.dumps(report,indent=2),flush=True)

if __name__=="__main__":main()
