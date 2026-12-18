"""NRU030 experimental physical point LODs from the actual NRU028 sample bank.
No newly synthesized positions or colors: retain a real point nearest each aligned cell center.
Each facet/normal group is independent. Expanded splat footprint is a playback approximation.
"""
import argparse,json,math
from pathlib import Path
import numpy as np

def reduce_group(rows,center,rot,factor):
    p=(rows[:,:3]-center)@rot
    n=rows[:,3:6]@rot
    dominant=np.argmax(np.abs(n),axis=1)
    group=dominant*2+(n[np.arange(len(n)),dominant]<0)
    output=[]
    for g in np.unique(group):
        ix=np.flatnonzero(group==g);axis=int(g)//2
        xy=p[ix][:,[a for a in range(3) if a!=axis]]
        pitch=float(np.median(rows[ix,11]*np.abs(n[ix,axis])/.84))
        if not math.isfinite(pitch) or pitch<=0:raise ValueError("invalid physical pitch")
        coords=np.rint((xy-xy.min(axis=0))/pitch).astype(np.int64)
        cells=coords//factor
        distance=((coords%factor-(factor-1)*.5)**2).sum(axis=1)
        order=np.lexsort((ix,distance,cells[:,1],cells[:,0]))
        ordered_cells=cells[order]
        first=np.r_[True,np.any(ordered_cells[1:]!=ordered_cells[:-1],axis=1)]
        selected=rows[ix[order[first]]].copy()
        selected[:,11]*=factor
        output.append(selected)
    return np.concatenate(output)

def build(root,out):
    info=json.loads((root/"manifest.json").read_text())
    points=np.memmap(root/"points.bin",dtype="<f4",mode="r",shape=(info["points"],13))
    meta=np.fromfile(root/"shells.bin",dtype="<f4").reshape(2,info["shells"],4)
    if info["point_stride_floats"]!=13 or info["sample_step"]!=4:raise ValueError("expected NRU028 physical 1/16 samples")
    ids=points[:,-1].astype(np.int32)
    starts=np.r_[0,np.flatnonzero(np.diff(ids))+1,len(points)]
    if len(starts)!=info["facets"]+1 or len(np.unique(ids))!=info["facets"]:raise ValueError("facet blocks not contiguous")
    out.mkdir(parents=True,exist_ok=False)
    levels=[dict(factor=16,count=len(points),file="points.bin",bytes=int(points.nbytes),radius_q95=float(np.quantile(points[:,11],.95)),base=True)]
    for scale in (2,4,8):
        name=f"points-{16*scale*scale}.bin";count=0;per=[]
        with (out/name).open("wb") as fd:
            for a,b in zip(starts[:-1],starts[1:]):
                i=ids[a];c,s=meta[1,i,:2]
                rot=np.array([[c,0,s],[0,1,0],[-s,0,c]])
                reduced=reduce_group(points[a:b],meta[0,i,:3],rot,scale)
                if not len(reduced) or not np.isfinite(reduced).all():raise ValueError("bad LOD")
                fd.write(reduced.astype("<f4",copy=False).tobytes());count+=len(reduced);per.append(len(reduced))
        levels.append(dict(factor=16*scale*scale,count=count,file=name,bytes=(out/name).stat().st_size,min_per_facet=min(per),max_per_facet=max(per),radius_q95=float(np.quantile(np.memmap(out/name,dtype="<f4",mode="r",shape=(count,13))[:,11],.95)),base=False))
    result=dict(source_points=len(points),original_master_samples=info["source_samples"],schema="NRU030-physical-lod-v1",levels=levels,
        method="real sample nearest aligned physical cell center per facet, axis and side; only radius scaled; no source mesh")
    (out/"lod.json").write_text(json.dumps(result,indent=2));print(json.dumps(result,indent=2))

if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--root",type=Path,required=True);p.add_argument("--out",type=Path,required=True);a=p.parse_args();build(a.root,a.out)
