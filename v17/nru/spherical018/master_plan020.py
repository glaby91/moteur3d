"""Deterministic bounded master jobs; no full-scene acquisition without explicit budget."""
import argparse,json,math,hashlib
from collections import Counter
from pathlib import Path
def plan(root,out,chunk=8):
    if not 1<=chunk<=64:raise ValueError('chunk')
    assets=json.loads((root/'assets.json').read_text());placements=json.loads((root/'placements.json').read_text())
    use=Counter(p['asset'] for p in placements);materials=json.loads((root/'materials.json').read_text())
    if set(use)!={a['id'] for a in assets}:raise ValueError('catalogue mismatch')
    ordered=sorted(assets,key=lambda a:(-use[a['id']],a['id']))
    out.mkdir(parents=True,exist_ok=True)
    views=17*64;raw_per_view=1024**2*44*4
    with (out/'queue.jsonl').open('w') as f:
        for a in ordered:
            for start in range(0,views,chunk):
                stop=min(views,start+chunk)
                f.write(json.dumps(dict(asset=a['id'],instances=use[a['id']],start=start,stop=stop,profile='master',raw_bytes=(stop-start)*raw_per_view))+'\n')
    report=dict(assets=len(assets),instances=len(placements),views_per_asset=views,total_views=views*len(assets),raw_bytes_per_view=raw_per_view,raw_bytes_total=views*len(assets)*raw_per_view,jobs=len(assets)*math.ceil(views/chunk),chunk=chunk,catalogue_sha256=hashlib.sha256((root/'assets.json').read_bytes()).hexdigest(),note='Uncompressed optical payload, not measured ZIP size. Queue only; no automatic execution.')
    (out/'report.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('catalogue',type=Path);p.add_argument('out',type=Path);p.add_argument('--chunk',type=int,default=8);a=p.parse_args();plan(a.catalogue,a.out,a.chunk)
