"""NRU036: compare the immutable WARP catalogue and the actual NRU geode plan.
Tracks direct display coverage, not contextual reflections or historical prototypes.
No source rendering; never counts a planned or reflected asset as displayed.
"""
import argparse,csv,json
from collections import Counter,defaultdict
from pathlib import Path

def key(p):
    return p["parent"],p["asset"],tuple(int(c) for c in p["cell"])

def shell_key(s):
    name=s["id"].rsplit(":",3)
    if len(name)!=4 or name[0]!=s["parent"]:raise ValueError("Invalid shell placement ID")
    return s["parent"],s["asset"],tuple(int(c) for c in name[1:])

def audit(cat,plan,out):
    r=json.loads((cat/"report.json").read_text())
    placements=json.loads((cat/"placements.json").read_text())
    shells=json.loads(plan.read_text())["shells"]
    by_parent=defaultdict(list)
    for p in placements:by_parent[p["parent"]].append(p)
    full={key(p) for p in placements}
    loaded={shell_key(s) for s in shells}
    if len(full)!=len(placements) or len(loaded)!=len(shells):raise ValueError("Duplicate placement")
    if len(by_parent)!=r["source_instances"] or len(full)!=r["placements"]:raise ValueError("Catalogue does not match partition report")
    if not loaded<=full:raise ValueError("Runtime plan is not from this catalogue")
    states=[];groups=Counter();annex=[];annex_placements=[]
    for parent,parts in sorted(by_parent.items()):
        n=len(parts);covered=sum(key(p) in loaded for p in parts)
        state="displayed" if covered==n else ("partial" if covered else "missing")
        groups[state]+=1
        item=dict(parent=parent,status=state,placements=n,displayed_placements=covered,missing_placements=n-covered,unique_assets=len({p["asset"] for p in parts}))
        states.append(item)
        if parent.startswith("v650_zorb_") and state!="displayed":
            annex.append(item);annex_placements.extend(p for p in parts if key(p) not in loaded)
    all_assets={k[1] for k in full};loaded_assets={k[1] for k in loaded}
    report=dict(schema="NRU036-display-coverage-v1",source_release="scene-z-orb-V17.650",scope="direct display using NRU027/028 geode bank, inherited by NRU029–034; contextual lighting and earlier prototypes excluded",
        source_instances=len(by_parent),source_placements=len(full),source_unique_assets=len(all_assets),displayed_instances=groups["displayed"],partial_instances=groups["partial"],missing_instances=groups["missing"],
        displayed_placements=len(loaded),missing_placements=len(full-loaded),displayed_unique_assets=len(loaded_assets),missing_unique_assets=len(all_assets-loaded_assets),
        zorb_annex_missing_instances=len(annex),zorb_annex_missing_placements=len(annex_placements),zorb_annex_new_unique_assets=len({p["asset"] for p in annex_placements}-loaded_assets),zorb_annex=annex,
        other_scene_missing_instances=groups["missing"]-sum(x["status"]=="missing" for x in annex),
        unsupported_partition_types=r.get("unsupported",{}))
    out.mkdir(parents=True,exist_ok=True)
    (out/"scene-coverage.json").write_text(json.dumps(report,indent=2)+"\n")
    with (out/"scene-coverage.csv").open("w",newline="",encoding="utf-8") as f:
        writer=csv.DictWriter(f,fieldnames=list(states[0]),lineterminator="\n");writer.writeheader();writer.writerows(states)
    (out/"zorb-annex-placements.json").write_text(json.dumps(annex_placements,indent=2)+"\n")
    print(json.dumps({k:v for k,v in report.items() if k!="zorb_annex"},indent=2))
    return report

if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--catalogue",type=Path,required=True);p.add_argument("--plan",type=Path,required=True);p.add_argument("--out",type=Path,required=True);a=p.parse_args();audit(a.catalogue,a.plan,a.out)
