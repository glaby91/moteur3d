"""NRU035 physical-resolution plan for immutable facet masters.
Resolution is driven by the enclosing physical sphere diameter, never on-screen size.
Keep existing 512 captures for tiers they already satisfy.
"""
import argparse,json,math
from pathlib import Path
from collections import Counter
def build(plan,out,pitch,pilot_per_tier):
    m=json.loads(plan.read_text());rows=[]
    for s in sorted(m["shells"],key=lambda s:s["id"]):
        diameter=2*float(s["radius_m"])
        face=max(512,2**math.ceil(math.log2(diameter/pitch)))
        if face>16384:raise ValueError("split physically oversized object before acquisition")
        rows.append(dict(asset=s["asset"],shell=s["id"],diameter_m=diameter,face_side=face,logical_atlas_width=face*4,logical_atlas_height=face*3,pixel_pitch_m=diameter/face,native_samples=6*face*face,reuse_512=face==512))
    if len(rows)!=620 or len({r["asset"] for r in rows})!=620:raise ValueError("unexpected physical catalogue")
    tiers=Counter(r["face_side"] for r in rows);pilot=[]
    for face in sorted(tiers):
        if face==512:continue
        group=sorted((r for r in rows if r["face_side"]==face),key=lambda r:(r["diameter_m"],r["asset"]))
        n=min(pilot_per_tier,len(group))
        for i in sorted({round(k*(len(group)-1)/max(1,n-1)) for k in range(n)}):
            r=group[i];pilot.append(dict(asset=r["asset"],face=r["face_side"]))
    out.mkdir(parents=True,exist_ok=False)
    report=dict(schema="NRU035-physical-resolution-v1",pitch_target_m=pitch,facets=len(rows),tiers=dict(tiers),native_samples=sum(r["native_samples"] for r in rows),reused=sum(r["reuse_512"] for r in rows),pilot=len(pilot),masters=rows)
    (out/"physical-plan.json").write_text(json.dumps(report,indent=2));(out/"pilot-matrix.json").write_text(json.dumps({"include":pilot}))
    print("NRU035 physical",json.dumps({k:v for k,v in report.items() if k!="masters"}),flush=True)
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--plan",type=Path,required=True);p.add_argument("--out",type=Path,required=True);p.add_argument("--pitch",type=float,default=.002);p.add_argument("--pilot-per-tier",type=int,default=6);a=p.parse_args();build(a.plan,a.out,a.pitch,a.pilot_per_tier)
