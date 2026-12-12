#!/usr/bin/env python3
"""Offline ordered bounding hierarchy for immutable NRU .geo meshes.
Levels cover 16,32,64,128,256 and larger consecutive triangle ranges.
Bounds are exact min/max of the stored float32 vertices. Draw order is preserved.
"""
import argparse
import hashlib
import json
import struct
import time
from pathlib import Path
import numpy as np

def build(path):
    raw=path.read_bytes()
    magic,nv,nf=struct.unpack_from("<4sII",raw)
    assert magic==b"NRG4" and 0<nv<=200000 and 0<nf<=80000
    assert len(raw)==12+12*(nv+nf)
    v=np.frombuffer(raw,dtype="<f4",count=3*nv,offset=12).reshape(nv,3)
    f=np.frombuffer(raw,dtype="<u4",count=3*nf,offset=12+12*nv).reshape(nf,3)
    assert np.isfinite(v).all() and f.max()<nv
    tri=v[f]
    lo=tri.min(axis=1);hi=tri.max(axis=1)
    idx=np.arange(0,nf,16)
    lo=np.minimum.reduceat(lo,idx,axis=0);hi=np.maximum.reduceat(hi,idx,axis=0)
    levels=[]
    while True:
        bounds=np.concatenate((lo,hi),axis=1).astype("<f4")
        levels.append(bounds)
        if len(lo)==1:break
        idx=np.arange(0,len(lo),2)
        lo=np.minimum.reduceat(lo,idx,axis=0);hi=np.maximum.reduceat(hi,idx,axis=0)
    # Verify independently at every level. This is offline work, not runtime work.
    for i,level in enumerate(levels):
        group=16<<i
        for j,b in enumerate(level):
            pts=tri[j*group:min((j+1)*group,nf)].reshape(-1,3)
            assert np.array_equal(pts.min(axis=0),b[:3]) and np.array_equal(pts.max(axis=0),b[3:])
    # SHA256 source/sidecar provenance is recorded in the package manifest.
    dst=path.with_suffix(".nrb")
    with dst.open("wb") as out:
        out.write(struct.pack("<4sIII",b"NRB8",nv,nf,len(levels)))
        for level in levels:
            out.write(struct.pack("<I",len(level)));out.write(level.tobytes())
    return {"mesh":path.name,"source_sha256":hashlib.sha256(raw).hexdigest(),
            "hierarchy_sha256":hashlib.sha256(dst.read_bytes()).hexdigest(),
            "triangles":nf,"nodes":sum(map(len,levels)),"bytes":dst.stat().st_size}

def main():
    p=argparse.ArgumentParser()
    p.add_argument("scene",type=Path)
    args=p.parse_args()
    t=time.perf_counter()
    files=sorted((args.scene/"families").glob("*.geo"))
    assert files,"no source meshes"
    rows=[build(f) for f in files]
    report={"meshes":len(rows),"triangles":sum(r["triangles"] for r in rows),
            "nodes":sum(r["nodes"] for r in rows),"bytes":sum(r["bytes"] for r in rows),
            "seconds":time.perf_counter()-t,"records":rows}
    (args.scene/"hierarchy008.json").write_text(json.dumps(report,indent=2))
    print(json.dumps({k:v for k,v in report.items() if k!="records"},indent=2))
if __name__=="__main__":main()
