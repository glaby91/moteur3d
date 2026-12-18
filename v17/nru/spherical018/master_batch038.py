"""NRU038 sequential master batches. One full native master, verified archive, then next.
Only requested ranks are processed; no automatic continuation.
"""
import argparse,json,re,subprocess,sys
from pathlib import Path
from master_queue038 import prepare,profile,digest
from archive_master038 import archive

def run(a):
    q=json.loads(a.queue.read_text())["masters"]
    if q!=sorted(q,key=lambda x:(-x["instances"],x["asset"])):raise ValueError("unsorted instance priority queue")
    if a.start<1 or a.count<1 or a.start+a.count-1>len(q):raise ValueError("invalid rank selection")
    if a.min_face not in (512,1024,2048,4096,8192,16384):raise ValueError("face floor")
    if not 1<=a.samples<=4096 or a.threads<1:raise ValueError("invalid sample/thread count")
    a.out.mkdir(parents=True,exist_ok=True)
    for rank in range(a.start,a.start+a.count):
        m=q[rank-1];tag=f"{rank:04d}";p=profile(m);side=max(a.min_face,p["face_side"]);job=a.out/f"job-{tag}";bank=a.out/f"bank-{tag}"
        request=a.out/f"request-{tag}.json";spec=dict(rank=rank,asset=m["asset"],face_side=side,tile_side=min(1024,side),samples=a.samples)
        if request.exists():
            if json.loads(request.read_text())!=spec:raise ValueError("existing request differs")
        else:request.write_text(json.dumps(spec,indent=2))
        if not job.exists():prepare(a.queue,a.catalogue,request,job)
        j=json.loads((job/"job.json").read_text());p=j["profile"]
        if j["asset"]!=m["asset"] or p["face_side"]!=side or p["samples"]!=a.samples:raise ValueError("existing job identity differs")
        name=re.sub(r"[^a-zA-Z0-9_-]+","-",j["material"])
        out=a.out/f"NRU038-master-{tag}-{name}-{side*4//1024}K-HDR.zip";report=a.out/f"master038-{tag}-report.json"
        if out.exists() or report.exists():
            if not out.exists() or not report.exists():raise ValueError("incomplete archive/report pair")
            r=json.loads(report.read_text())
            if not r["verified"] or r["asset"]!=j["asset"] or r["profile"]!=p or digest(out)!=r["archive_sha256"]:raise ValueError("invalid existing archive")
            print("REUSED",rank,flush=True);continue
        print("START",rank,j["instances"],j["material"],flush=True)
        with (a.out/f"blender-{tag}.log").open("a") as log:
            subprocess.run([a.blender,"-b","-t",str(a.threads),"--python-exit-code","1","--python",str(Path(__file__).with_name("master_sphere038.py")),"--","acquire","--catalogue",str(job),"--plan",str(job/"plan.json"),"--texture-root",str(a.texture_root),"--out",str(bank),"--face",str(side),"--tile",str(p["tile_side"]),"--samples",str(a.samples)],stdout=log,stderr=subprocess.STDOUT,check=True)
        archive(bank,job/"job.json",out,report)
        print("DONE",rank,out.name,out.stat().st_size,flush=True)
    print("BATCH COMPLETE",flush=True)

if __name__=="__main__":
    p=argparse.ArgumentParser()
    for k in ("queue","catalogue","texture-root","out"):p.add_argument("--"+k,type=Path,required=True)
    p.add_argument("--start",type=int,required=True);p.add_argument("--count",type=int,required=True)
    p.add_argument("--min-face",type=int,default=2048);p.add_argument("--samples",type=int,default=32)
    p.add_argument("--threads",type=int,default=8);p.add_argument("--blender",default="blender")
    run(p.parse_args())
