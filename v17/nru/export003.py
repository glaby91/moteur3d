#!/usr/bin/env python3
"""Convert an NRU 003 learned point model into a dependency-free packed runtime file."""
import argparse
import struct
from pathlib import Path
import numpy as np

def export(source,target):
    with np.load(source,allow_pickle=False) as data:
        q=data["q"]
        grid=int(data["grid"].item())
        radius=float(data["radius"].item())
    radii=(.45,.65,.95,1.25)
    ri=min(range(len(radii)),key=lambda i:abs(radii[i]-radius))
    if grid not in (48,96) or abs(radii[ri]-radius)>1.e-5:
        raise ValueError("unsupported grid or radius")
    if q.ndim!=2 or q.shape[1]!=3 or q.dtype.kind not in "iu" or len(q)>2000000:
        raise ValueError("invalid point array")
    if np.any(q < -grid) or np.any(q > grid):
        raise ValueError("point outside grid")
    with target.open("wb") as out:
        out.write(struct.pack("<4sBBI",b"NRP3",grid,ri,len(q)))
        out.write(np.ascontiguousarray(q,dtype=np.int8).tobytes())

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("source",type=Path)
    p.add_argument("target",type=Path)
    a=p.parse_args()
    export(a.source,a.target)
