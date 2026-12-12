#!/usr/bin/env python3
"""NRU 003: distill learned depth masks into reusable compact surface patterns.
Experiments only: orthographic geometry, not an integrated or textured renderer.
Calibration and held-out reference poses are disjoint.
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
from scipy.spatial import cKDTree
import baseline002 as base

SIDE=base.SIDE
# Learn from known atlas poses only. Every list is a subset of 002 training views.
AXES=[(0,0),(90,0),(180,0),(270,0),(0,-90),(0,90)]
DIAGONALS=[(a,e) for e in (-30,30) for a in (45,135,225,315)]
EXTRA=[(a,e) for e in (-60,60) for a in (0,90,180,270)]+[(a,0) for a in (45,135,225,315)]
VIEW_SETS=[AXES,AXES+DIAGONALS,AXES+DIAGONALS+EXTRA]
# Calibration: off-grid angles, distinct from the original 72 validation poses.
CAL=[(a,e) for a,e in [(22.5,-45),(82.5,-15),(142.5,15),(202.5,45),
                      (262.5,-75),(322.5,75),(37.5,-30),(157.5,0),
                      (277.5,30),(10,10),(190,-10),(310,50)]]
TEST=[(float(base.YAW[i])+7.5,float(base.ELEV[j])+15)
      for j in range(len(base.ELEV)-1) for i in range(0,len(base.YAW),2)]
assert not set(CAL)&set(TEST)
STAMP_RADII=(0.45,0.65,0.95,1.25)
GRIDS=(48,96)
# Approximate family reuse is only accepted on measured calibration masks/depth.
MERGE_MASK=.025
MERGE_DEPTH=.025
DEPTH_WEIGHT=.25
# Pareto trade-off: charge bytes and point count, not just error.
BYTE_WEIGHT=.018
POINT_WEIGHT=.008

def basis(yaw,elev):
    a,b=np.radians([yaw,elev])
    right=np.array([np.cos(a),0,-np.sin(a)])
    forward=np.array([np.sin(a)*np.cos(b),np.sin(b),np.cos(a)*np.cos(b)])
    up=np.cross(forward,right)
    return np.stack((right,-up,forward))

def decode_view(alpha,depth,yaw,elev):
    yy,xx=np.nonzero(alpha>0)
    if not len(xx):return np.empty((0,3),np.float32)
    # Downsampled depth encodes the average covered subpixel.
    z=(depth[yy,xx].astype(np.float64)-1)/32767-1
    xyz=np.column_stack(((xx+.5-SIDE/2)/(SIDE/2-1),
                         (yy+.5-SIDE/2)/(SIDE/2-1),z))
    return (xyz@basis(yaw,elev)).astype(np.float32)

def points_from_atlas(alpha,depth,views,grid):
    points=np.concatenate([decode_view(alpha[(e+90)//30,a//15],depth[(e+90)//30,a//15],a,e)
                           for a,e in views])
    if not len(points):return np.empty((0,3),np.int8)
    # Quantize to a shared spatial lattice and eliminate duplicate samples.
    q=np.clip(np.rint(points*grid),-grid,grid).astype(np.int8)
    q=np.unique(q,axis=0)
    return q

@njit(cache=True)
def stamp(q,grid,mat,radius):
    # Reconstruct each surface point from three integers; draw a reusable disk.
    # Per-view projection still costs operations: count stamps explicitly.
    n=SIDE*2
    zbuf=np.full((n,n),-2.,np.float32)
    rr=radius*2
    rr2=rr*rr
    scale=(n/2-2)/grid
    for i in range(len(q)):
        x,y,z=q[i]
        px=n/2+(x*mat[0,0]+y*mat[0,1]+z*mat[0,2])*scale
        py=n/2+(x*mat[1,0]+y*mat[1,1]+z*mat[1,2])*scale
        pz=(x*mat[2,0]+y*mat[2,1]+z*mat[2,2])/grid
        x0=max(0,int(math.ceil(px-rr-.5)));x1=min(n-1,int(math.floor(px+rr-.5)))
        y0=max(0,int(math.ceil(py-rr-.5)));y1=min(n-1,int(math.floor(py+rr-.5)))
        for yy in range(y0,y1+1):
            dy=yy+.5-py
            for xx in range(x0,x1+1):
                dx=xx+.5-px
                if dx*dx+dy*dy<=rr2 and pz>zbuf[yy,xx]:
                    zbuf[yy,xx]=pz
    alpha=np.zeros((SIDE,SIDE),np.uint8)
    depth=np.zeros((SIDE,SIDE),np.uint16)
    for y in range(SIDE):
        for x in range(SIDE):
            c=0;s=0.
            for j in range(2):
                for i in range(2):
                    z=zbuf[y*2+j,x*2+i]
                    if z>-1.5:c+=1;s+=z
            if c:
                alpha[y,x]=int(round(c*255/4))
                depth[y,x]=max(1,min(65535,int(round((s/c+1)*32767)+1)))
    return alpha,depth

def stats(values):
    return {"mean":float(np.mean(values)),"p95":float(np.percentile(values,95)),
            "max":float(max(values))}

def score(q,grid,radius,refs,matrices):
    ms=[];ds=[];missing=0
    for (a,d),mat in zip(refs,matrices):
        x,z=stamp(q,grid,mat,radius)
        ms.append(base.mask_error(a,x))
        err=base.depth_error(d,z,a,x)
        if err is None:
            # Empty masks on both sides are not a depth failure.
            err=0. if not np.any(a) and not np.any(x) else 1.
            missing+=1
        ds.append(err)
    return {"mask":stats(ms),"depth":stats(ds),"no_depth_overlap":missing}

def objective(s,n):
    return s["mask"]["mean"]+DEPTH_WEIGHT*s["depth"]["mean"]+BYTE_WEIGHT*n*3/65536+POINT_WEIGHT*n/4096

@njit(cache=True)
def surface_lattice(v,f,grid):
    # Offline-only: recover thin surfaces absent from the raster atlas.
    # Sample along each triangle's longest edge and across its altitude.
    # Quantized occupancy deduplicates common edges and repeated surfaces.
    n=2*grid+1
    occupied=np.zeros((n,n,n),np.uint8)
    for k in range(len(f)):
        a,b,c=v[f[k,0]],v[f[k,1]],v[f[k,2]]
        ab=np.sum((a-b)**2);bc=np.sum((b-c)**2);ca=np.sum((c-a)**2)
        if bc>ab and bc>=ca:
            a,b,c=b,c,a
        elif ca>ab and ca>bc:
            a,b,c=c,a,b
        edge=b-a
        length=math.sqrt(np.sum(edge*edge))
        if length<1.e-10:continue
        rel=c-a
        height=math.sqrt(max(0.,np.sum(rel*rel)-np.sum(rel*edge)**2/(length*length)))
        rows=max(1,int(math.ceil(height*grid*1.25)))
        for j in range(rows+1):
            t=j/rows
            start=a+(c-a)*t
            end=b+(c-b)*t
            steps=max(1,int(math.ceil(length*(1-t)*grid*1.25)))
            for i in range(steps+1):
                p=start+(end-start)*(i/steps)
                x=max(0,min(n-1,int(round(p[0]*grid))+grid))
                y=max(0,min(n-1,int(round(p[1]*grid))+grid))
                z=max(0,min(n-1,int(round(p[2]*grid))+grid))
                occupied[x,y,z]=1
    return occupied

def points_from_surface(v,f,grid):
    return (np.argwhere(surface_lattice(v,f,grid))-grid).astype(np.int8)

def select_model(a,d,refs,mats,v,f):
    best=None;trials=0
    # Controlled mutations: number of anchors, spatial lattice, stamp radius.
    for views in VIEW_SETS:
        for grid in GRIDS:
            q=points_from_atlas(a,d,views,grid)
            for radius in STAMP_RADII:
                s=score(q,grid,radius,refs,mats);trials+=1
                val=objective(s,len(q))
                if best is None or val<best[0]:
                    best=(val,q,grid,radius,len(views),s)
    # Additional candidate: a lattice learned from actual source surfaces.
    # Zero anchor views denotes this offline surface path.
    for grid in GRIDS:
        q=points_from_surface(v,f,grid)
        for radius in (0.45,0.65,0.95):
            s=score(q,grid,radius,refs,mats);trials+=1
            val=objective(s,len(q))
            if best is None or val<best[0]:
                best=(val,q,grid,radius,0,s)
    return best,trials

def atlas_sample(alpha,depth,ys,es,yaw,elev):
    yaw=yaw%360
    hi=int(np.searchsorted(ys,yaw,side="right"))
    lo=(hi-1)%len(ys);hi%=len(ys)
    delta=(ys[hi]-ys[lo])%360
    u=((yaw-ys[lo])%360)/delta if delta else 0.
    ej=int(np.clip(np.searchsorted(es,elev,side="right"),1,len(es)-1))
    v=float(np.clip((elev-es[ej-1])/(es[ej]-es[ej-1]),0.,1.))
    weights=((1-u)*(1-v),u*(1-v),(1-u)*v,u*v)
    ids=((ej-1,lo),(ej-1,hi),(ej,lo),(ej,hi))
    a=sum(alpha[i].astype(np.float32)*w for i,w in zip(ids,weights))
    d=sum(depth[i].astype(np.float32)*alpha[i]*w for i,w in zip(ids,weights))/np.maximum(a,1.e-6)
    return np.rint(a).astype(np.uint8),np.rint(d).astype(np.uint16)

def atlas_score(alpha,depth,ys,es,refs,poses):
    ms=[];ds=[];missing=0
    for (a,d),(yaw,elev) in zip(refs,poses):
        x,z=atlas_sample(alpha,depth,ys,es,yaw,elev)
        ms.append(base.mask_error(a,x))
        err=base.depth_error(d,z,a,x)
        if err is None:
            err=0. if not np.any(a) and not np.any(x) else 1.
            missing+=1
        ds.append(err)
    return {"mask":stats(ms),"depth":stats(ds),"no_depth_overlap":missing}

def quality_loss(s):
    return s["mask"]["mean"]+DEPTH_WEIGHT*s["depth"]["mean"]

def select_atlas(a,d,refs):
    candidates=[]
    for ystep,estep in ((4,3),(2,2),(2,1),(1,1)):
        yi=np.arange(0,len(base.YAW),ystep)
        ei=np.unique(np.append(np.arange(0,len(base.ELEV),estep),len(base.ELEV)-1))
        ys,es=base.YAW[yi],base.ELEV[ei]
        aa,dd=a[np.ix_(ei,yi)],d[np.ix_(ei,yi)]
        s=atlas_score(aa,dd,ys,es,refs,CAL)
        candidates.append((aa,dd,ys,es,s))
    best=min(quality_loss(x[4]) for x in candidates)
    # Choose the smallest candidate within a one percentage point loss budget.
    return min((x for x in candidates if quality_loss(x[4])<=best+.01),key=lambda x:x[0].nbytes+x[1].nbytes)

def fingerprint(a,d):
    # Coarse view signature for candidate search only; never proof of similarity.
    rows=[]
    for yaw,elev in AXES:
        m=a[(elev+90)//30,yaw//15].astype(np.float32)/255
        z=d[(elev+90)//30,yaw//15].astype(np.float32)/65535
        for image in (m,m*z):
            rows.append(image.reshape(8,8,8,8).mean(axis=(1,3)).ravel())
    return np.concatenate(rows)

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--scene",type=Path,required=True)
    p.add_argument("--baseline",type=Path,required=True)
    p.add_argument("--out",type=Path,required=True)
    p.add_argument("--limit",type=int,default=0,help="0=all families; smoke only otherwise")
    args=p.parse_args()
    args.out.mkdir(parents=True,exist_ok=True)
    models=args.out/"models";models.mkdir(exist_ok=True)
    hybrid=args.out/"hybrid_atlases";hybrid.mkdir(exist_ok=True)
    base_rows=json.loads((args.baseline/"patterns.json").read_text())
    rev,groups,instances,types=base.catalogue(args.scene)
    ordered=sorted(groups.items(),key=lambda kv:(-len(kv[1]["ids"]),kv[0]))
    assert len(ordered)==len(base_rows)
    if args.limit:ordered=ordered[:args.limit]
    start=time.perf_counter()
    # Compute fingerprints across all source families; do not keep 6.78 GB resident.
    fps=[]
    for pid,(key,g) in enumerate(ordered):
        row=base_rows[pid]
        assert row["id"]==pid and row["geometry"]==key[0] and tuple(row["ratio"])==key[1]
        with np.load(args.baseline/"patterns"/f"{pid:05d}.npz",allow_pickle=False) as atlas:
            fps.append(fingerprint(atlas["alpha"],atlas["depth"]))
    tree=cKDTree(np.stack(fps))
    # Verify a known view and a directly learned surface before the campaign.
    sv,sf=base.box();sv/=np.linalg.norm(sv,axis=1).max()
    sa,sd=base.capture(sv,sf,0,0)
    q=points_from_surface(sv,sf,48)
    aa,dd=stamp(q,48,basis(0,0),0.65)
    assert len(q)>0 and aa[SIDE//2,SIDE//2]>0 and dd[SIDE//2,SIDE//2]>32768
    assert base.mask_error(sa,aa)<.20
    cmats=[basis(a,e) for a,e in CAL];tmats=[basis(a,e) for a,e in TEST]
    records=[];assigned={};owned={};trials=0;merges=0;runtime_eval=0.;source_eval=0.
    # Fresh campaign log: don't accumulate duplicate rows from prior runs.
    log=(args.out/"progress.jsonl").open("w",encoding="utf-8")
    for pid,(key,g) in enumerate(ordered):
        t=time.perf_counter()
        ratio=[float(fractions.Fraction(x)) for x in key[1]]
        v,f,center,radius=base.geometry(g["mesh"],ratio)
        cal=[base.capture(v,f,a,e) for a,e in CAL]
        source_eval+=time.perf_counter()-t
        t=time.perf_counter()
        # Search nearby learned families, then verify the actual predicted views.
        _,near=tree.query(fps[pid],k=min(12,len(fps)))
        candidate_ids=sorted({assigned[int(i)] for i in np.atleast_1d(near) if int(i) in assigned})
        best_merge=None
        for rid in candidate_ids:
            q,grid,rad,views=owned[rid]
            s=score(q,grid,rad,cal,cmats);trials+=1
            if s["mask"]["max"]<=MERGE_MASK and s["depth"]["max"]<=MERGE_DEPTH:
                val=objective(s,len(q))
                if best_merge is None or val<best_merge[0]:
                    best_merge=(val,rid,s)
        with np.load(args.baseline/"patterns"/f"{pid:05d}.npz",allow_pickle=False) as atlas:
            aa,dd=atlas["alpha"],atlas["depth"]
            best,n=select_model(aa,dd,cal,cmats,v,f);trials+=n
            alternative=select_atlas(aa,dd,cal);trials+=4
        val,q,grid,rad,views,s=best
        # A merge may not materially degrade the fitted model on calibration.
        if best_merge is not None and best_merge[0]<=val+.005:
            _,rid,s=best_merge
            q,grid,rad,views=owned[rid];merges+=1;size=0
        else:
            rid=pid;owned[rid]=(q,grid,rad,views)
            path=models/f"{rid:05d}.npz"
            np.savez_compressed(path,q=q,grid=np.int16(grid),radius=np.float32(rad))
            size=path.stat().st_size
        assigned[pid]=rid
        aa,dd,ys,es,alt_score=alternative
        # Fallback decision uses calibration only, never the final evaluation.
        use_atlas=quality_loss(alt_score)+.02<quality_loss(s)
        alt_bytes=0
        if use_atlas:
            alt_path=hybrid/f"{pid:05d}.npz"
            np.savez_compressed(alt_path,alpha=aa,depth=dd,yaw=ys,elevation=es)
            alt_bytes=alt_path.stat().st_size
        runtime_eval+=time.perf_counter()-t
        t=time.perf_counter()
        held=[base.capture(v,f,a,e) for a,e in TEST]
        source_eval+=time.perf_counter()-t
        t=time.perf_counter()
        quality=score(q,grid,rad,held,tmats)
        hybrid_quality=atlas_score(aa,dd,ys,es,held,TEST) if use_atlas else quality
        runtime_eval+=time.perf_counter()-t
        b=base_rows[pid]["quality"]
        row={"id":pid,"model":rid,"instances":len(g["ids"]),"kind":g["mesh"]["type"],
             "points":len(q),"grid":grid,"stamp_radius":rad,"anchor_views":views,
             "bytes":size,"calibration":s,"held_out":quality,
             "hybrid_type":"atlas" if use_atlas else "points","hybrid_atlas_bytes":alt_bytes,
             "hybrid_atlas_views":len(ys)*len(es) if use_atlas else 0,
             "hybrid_calibration":alt_score if use_atlas else s,"hybrid_held_out":hybrid_quality,
             "baseline_nearest":b["nearest"]["mean"],"baseline_bilinear":b["bilinear"]["mean"],
             "center":center,"radius":radius,"ratio":key[1],"geometry":key[0]}
        records.append(row);log.write(json.dumps(row)+"\n");log.flush()
        if pid%25==0 or pid==len(ordered)-1:
            print(f"{pid+1}/{len(ordered)} families; {len(owned)} models; {trials} trials; {time.perf_counter()-start:.2f}s",flush=True)
    log.close()
    # Same original hold-out pose set and equal weighting per family.
    def mean(fn):return float(np.mean([fn(r) for r in records]))
    def weighted(fn):
        return sum(fn(r)*r["instances"] for r in records)/sum(r["instances"] for r in records)
    count=sum(r["instances"] for r in records)
    unique_raw=sum(q.nbytes for q,_,_,_ in owned.values())
    baseline_bytes=sum(base_rows[r["id"]]["bytes"] for r in records)
    hybrid_used={r["model"] for r in records if r["hybrid_type"]=="points"}
    hybrid_bytes=sum((models/f"{rid:05d}.npz").stat().st_size for rid in hybrid_used)+sum(r["hybrid_atlas_bytes"] for r in records)
    result={"revision":rev,"families":len(records),"instances":count,"models":len(owned),"merged":merges,
            "candidate_trials":trials,"calibration_views_per_family":len(CAL),
            "held_out_views_per_family":len(TEST),"source_capture_seconds":source_eval,
            "candidate_and_validation_seconds":runtime_eval,"campaign_seconds":time.perf_counter()-start,
            "point_payload_raw_bytes":unique_raw,"model_files_bytes":sum(r["bytes"] for r in records),
            "baseline_model_files_bytes":baseline_bytes,"mean_points_per_family":mean(lambda r:r["points"]),
            "hybrid_files_bytes":hybrid_bytes,
            "hybrid_atlas_families":sum(r["hybrid_type"]=="atlas" for r in records),
            "hybrid_point_models":len(hybrid_used),
            "hybrid_mean_mask_error":mean(lambda r:r["hybrid_held_out"]["mask"]["mean"]),
            "hybrid_weighted_mask_error":weighted(lambda r:r["hybrid_held_out"]["mask"]["mean"]),
            "hybrid_mean_depth_error":mean(lambda r:r["hybrid_held_out"]["depth"]["mean"]),
            "hybrid_worst_mask_error":max(r["hybrid_held_out"]["mask"]["max"] for r in records),
            "hybrid_families_improved":sum(r["hybrid_held_out"]["mask"]["mean"]<r["baseline_bilinear"] for r in records),
            "mean_mask_error":mean(lambda r:r["held_out"]["mask"]["mean"]),
            "weighted_mask_error":weighted(lambda r:r["held_out"]["mask"]["mean"]),
            "baseline_bilinear_mean":mean(lambda r:r["baseline_bilinear"]),
            "baseline_bilinear_weighted":weighted(lambda r:r["baseline_bilinear"]),
            "mean_depth_error":mean(lambda r:r["held_out"]["depth"]["mean"]),
            "worst_mask_error":max(r["held_out"]["mask"]["max"] for r in records),
            "families_improved":sum(r["held_out"]["mask"]["mean"]<r["baseline_bilinear"] for r in records),
            "surface_models":sum(views==0 for _,_,_,views in owned.values()),
            "scope":"NRU 003 research model: quantized surface points distilled from 002 orthographic masks/depth or source geometry; circular coverage stamps; no textures, scene compositor, perspective or integrated runtime. Approximate family merging gated by calibration. Optional sparse atlas fallback chosen on calibration only. No claim of global error bound."}
    family_id={key:pid for pid,(key,_) in enumerate(ordered)}
    inst={k:dict(v,family=family_id[v["family"]],model=assigned[family_id[v["family"]]],
                 hybrid_type=records[family_id[v["family"]]]["hybrid_type"])
          for k,v in instances.items() if v["family"] in family_id}
    assert len(inst)==count
    (args.out/"instances.json").write_text(json.dumps(inst,indent=2))
    (args.out/"families.json").write_text(json.dumps(records,indent=2))
    (args.out/"report.json").write_text(json.dumps(result,indent=2))
    print(json.dumps(result,indent=2),flush=True)

if __name__=="__main__":main()
