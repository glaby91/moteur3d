"""NRU033: immutable intrinsic coverage masks, extracted only from original EXR alpha.
256x256 per physical facet/direction, bit packed, no invented geometry or boundaries.
"""
import argparse,json,math
from pathlib import Path
import numpy as np
from compose_shell026 import channels,get
VIEWS=["px","nx","py","ny","pz","nz"]
def build(bank,plan,out):
    shells=sorted(json.loads(plan.read_text())["shells"],key=lambda s:s["id"])
    if len(shells)!=620:raise ValueError("unexpected shell count")
    ids={s["asset"]:i for i,s in enumerate(shells)}
    n=256;rowbytes=n//8;cols=128;rows=math.ceil(len(shells)*6/cols)
    atlas=np.zeros((rows*n,cols*rowbytes),np.uint8);seen=set();opaque=0
    for p in sorted(bank.rglob("manifest.json")):
        m=json.loads(p.read_text());ident=m["asset"]
        if ident not in ids or ident in seen or not m["complete"] or m["face_side"]!=512:raise ValueError("unexpected intrinsic capture")
        seen.add(ident);i=ids[ident];covered=set()
        for v in m["views"]:
            direction=v["direction"]
            if direction in covered or v["width"]!=512 or v["height"]!=512 or v["x"]!=0 or v["y"]!=0:raise ValueError("unexpected mask tiling")
            covered.add(direction);a=get(channels(p.parent/v["file"]),["Combined"],"A")
            if a.shape!=(512,512) or not np.isfinite(a).all():raise ValueError("bad alpha")
            sampled=a[1::2,1::2]>.5
            opaque+=int(sampled.sum())
            bits=np.packbits(sampled,axis=1,bitorder="little")
            slot=i*6+VIEWS.index(direction);x=slot%cols*rowbytes;y=slot//cols*n
            atlas[y:y+n,x:x+rowbytes]=bits
        if covered!=set(VIEWS):raise ValueError("incomplete six-direction mask")
    if seen!=set(ids) or opaque==0:raise ValueError("incomplete master bank")
    out.mkdir(parents=True,exist_ok=False);atlas.tofile(out/"coverage.bin")
    m=dict(schema="NRU033-alpha-mask-v1",side=n,rowbytes=rowbytes,columns=cols,width=atlas.shape[1],height=atlas.shape[0],facets=len(seen),masks=len(seen)*6,opaque=opaque,bytes=atlas.nbytes)
    (out/"manifest.json").write_text(json.dumps(m,indent=2));print("NRU033 masks",json.dumps(m),flush=True)
if __name__=="__main__":
    p=argparse.ArgumentParser()
    for k in ("bank","plan","out"):p.add_argument("--"+k,type=Path,required=True)
    a=p.parse_args();build(a.bank,a.plan,a.out)
