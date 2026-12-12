#!/usr/bin/env python3
"""Learn a small planar primitive vocabulary from the immutable NRU master.

The same affine unit square describes every accepted parallelogram. Positions
remain in the source mesh (no quantization). Only adjacent, opaque-safe pairs
within the existing 32-face blocks are candidates. Runtime can always fall back.
"""
import argparse,json,struct,time,collections,hashlib
from pathlib import Path
import numpy as np

def compile_mesh(path):
    raw=path.read_bytes()
    magic,nv,nf=struct.unpack_from("<4sII",raw)
    assert magic==b"NRG4" and len(raw)==12+12*(nv+nf) and nv>0 and nf>0
    v=np.frombuffer(raw,dtype="<f4",count=3*nv,offset=12).reshape(nv,3).astype(np.float64)
    f=np.frombuffer(raw,dtype="<u4",count=3*nf,offset=12+12*nv).reshape(nf,3)
    assert f.max()<nv and np.isfinite(v).all()
    # Canonicalize identical coordinates, not nearby vertices.
    _, ids=np.unique(v,axis=0,return_inverse=True)
    records=[]; histogram=collections.Counter()
    i=0
    while i<nf:
        if i+1<nf and i//32==(i+1)//32:
            a,b=f[i],f[i+1]
            ka,kb=ids[a],ids[b]
            shared=set(ka)&set(kb)
            if len(set(ka))==len(set(kb))==3 and len(shared)==2:
                # The shared edge must be the diagonal of the unit-square pattern.
                diag=[int(x) for x in a if ids[x] in shared]
                u=next(int(x) for x in a if ids[x] not in shared)
                w=next(int(x) for x in b if ids[x] not in shared)
                p,q=diag; e=v[u]-v[p];g=v[w]-v[p]
                scale=max(np.linalg.norm(e),np.linalg.norm(g),1e-12)
                closure=np.linalg.norm(v[q]-(v[p]+e+g))
                area=np.linalg.norm(np.cross(e,g))
                if closure<=scale*2e-7 and area>scale*scale*1e-8:
                    # Geometry stays original; this signature only measures reuse.
                    l1,l2=sorted((np.linalg.norm(e),np.linalg.norm(g)))
                    cosine=abs(float(np.dot(e,g)/(l1*l2)))
                    signature=(round(float(l1/l2),2),round(cosine,2))
                    histogram[signature]+=1
                    records.append((i,p,u,q,w))
                    i+=2;continue
        i+=1
    # Sparse list of original face IDs and four boundary vertices.
    dst=path.with_suffix(".nrp9")
    with dst.open("wb") as out:
        out.write(struct.pack("<4sIII",b"NRP9",nv,nf,len(records)))
        for r in records:out.write(struct.pack("<5I",*r))
    return dict(mesh=path.name,faces=nf,quads=len(records),bytes=dst.stat().st_size,
                source_sha256=hashlib.sha256(raw).hexdigest(),
                sidecar_sha256=hashlib.sha256(dst.read_bytes()).hexdigest()),histogram

def main():
    p=argparse.ArgumentParser();p.add_argument("scene",type=Path);args=p.parse_args()
    t=time.perf_counter();rows=[];hist=collections.Counter()
    for path in sorted((args.scene/"families").glob("*.geo")):
        row,h=compile_mesh(path);rows.append(row);hist.update(h)
    assert rows
    report={"meshes":len(rows),"source_triangles":sum(x["faces"] for x in rows),
            "affine_quad_instances":sum(x["quads"] for x in rows),
            "primitive_types":["unit_triangle","affine_unit_square"],
            "shape_signature_bins":len(hist),"top_shape_signatures":[[list(k),n] for k,n in hist.most_common(20)],
            "bytes":sum(x["bytes"] for x in rows),"seconds":time.perf_counter()-t,
            "scope":"Exact-coordinate adjacency and near-exact affine closure; no approximate shared-mesh replacement. Runtime validates opaque/convex/near constraints.","records":rows}
    (args.scene/"primitives009.json").write_text(json.dumps(report,indent=2))
    print(json.dumps({k:v for k,v in report.items() if k!="records"},indent=2))
if __name__=="__main__":main()
