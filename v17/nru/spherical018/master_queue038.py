"""NRU038 — single-master queue. Offline metadata only; no rendering."""
import argparse,hashlib,json,math,shutil
from pathlib import Path

def read(p):return json.loads(Path(p).read_text())
def write(p,x):Path(p).write_text(json.dumps(x,indent=2)+"\n")
def digest(p):
    with Path(p).open("rb") as f:return hashlib.file_digest(f,"sha256").hexdigest()
def profile(m):
    # Physical target from NRU035, not on-screen size. Native HDR minimum
    # raised for very frequently reused masters, as an explicit quality policy.
    target=.002
    required=math.ceil(2*m["max_instance_radius_m"]/target)
    minimum=2048 if m["instances"]>=1000 else 1024
    side=min(16384,max(minimum,2**math.ceil(math.log2(max(1,required)))))
    return dict(face_side=side,tile_side=min(1024,side),samples=32,
                atlas_extent=[4*side,3*side],pitch_m=2*m["max_instance_radius_m"]/side)

def prepare(queue,catalogue,request,out):
    queue=read(queue)["masters"];req=read(request)
    rank=req["rank"]
    if not isinstance(rank,int) or not 1<=rank<=len(queue):raise ValueError("invalid rank")
    selected=queue[rank-1];ident=selected["asset"]
    if ident!=req["asset"]:raise ValueError("rank/master mismatch")
    p=profile(selected)
    for k in ("face_side","tile_side","samples"):
        if k in req:p[k]=req[k]
    side,tile,samples=(p[k] for k in ("face_side","tile_side","samples"))
    if not all(isinstance(v,int) for v in (side,tile,samples)) or not 512<=side<=16384 or not 128<=tile<=side or side%tile or not 1<=samples<=4096:raise ValueError("invalid profile")
    p.update(atlas_extent=[4*side,3*side],pitch_m=2*selected["max_instance_radius_m"]/side,expected_tiles=6*(side//tile)**2)
    a=[a for a in read(catalogue/"assets.json") if a["id"]==ident]
    if len(a)!=1:raise ValueError("master source missing")
    out.mkdir(parents=True,exist_ok=False)
    write(out/"assets.json",a)
    for f in ("materials.json","pbr.json"):shutil.copyfile(catalogue/f,out/f)
    write(out/"plan.json",dict(masters=[dict(asset=ident)]))
    materials=read(out/"materials.json")
    key=f'{rank:04d}-{ident}-f{side}-t{tile}-s{samples}'
    write(out/"job.json",dict(schema="NRU038-single-master-v1",rank=rank,total_pending_queue=len(queue),asset=ident,material=a[0]["material"],
        instances=selected["instances"],max_instance_radius_m=selected["max_instance_radius_m"],profile=p,archive_key=key,
        release_tag=f"nru038-intrinsic-bank-{(rank-1)//250+1:03d}",resume_run_id=str(req.get("resume_run_id","")),
        asset_source_sha256=hashlib.sha256(json.dumps(a[0],sort_keys=True,separators=(",",":")).encode()).hexdigest()))
    print(json.dumps(read(out/"job.json"),indent=2))

if __name__=="__main__":
    p=argparse.ArgumentParser()
    for k in ("queue","catalogue","request","out"):p.add_argument("--"+k,type=Path,required=True)
    a=p.parse_args();prepare(a.queue,a.catalogue,a.request,a.out)
