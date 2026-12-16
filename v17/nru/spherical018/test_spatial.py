"""Deterministic subdivision and conservative spatial index validation."""
import json,sys,time
from pathlib import Path
import numpy as np
from spatial import blocks,Grid

def main():
    rng=np.random.default_rng(18002)
    for _ in range(1000):
        dims=rng.uniform(.05,12,3);b=list(blocks(dims,2))
        assert np.isclose(sum(np.prod(s) for _,s in b),np.prod(dims))
        assert all(np.all(s<=2+1e-10) and np.all(abs(c)+s/2<=dims/2+1e-10) for c,s in b)
    records=[dict(center=rng.uniform(-30,30,3),half_extent=rng.uniform(.05,3,3),yaw=float(rng.uniform(-3,3)),solid=i%2==0) for i in range(600)]
    g=Grid(records);t=time.perf_counter()
    for _ in range(1000):
        c=rng.uniform(-35,35,3);h=rng.uniform(.1,5,3);r=float(rng.uniform(.1,12))
        brute=[i for i,(lo,hi) in enumerate(g.bounds) if np.all(hi>=c-h) and np.all(lo<=c+h)]
        assert g.query(c-h,c+h)==brute
        assert g.collision_candidates(c,h)==[i for i in brute if records[i]['solid']]
        assert g.nearby_light(c,r)==[i for i,(lo,hi) in enumerate(g.bounds) if np.linalg.norm(np.maximum(0,np.maximum(lo-c,c-hi)))<=r]
        new=c+h
        assert g.light_changes(c,new,r)==sorted(set(g.nearby_light(c,r))|set(g.nearby_light(new,r)))
    report=dict(subdivision_cases=1000,spatial_cases=1000,mismatches=0,seconds=time.perf_counter()-t)
    if len(sys.argv)>1:
        m=json.loads(Path(sys.argv[1]).read_text());g=Grid(m['spatial']);assert len(m['spatial'])==len(m['instances'])
        report.update(split_parents=m['split_parents'],expanded_instances=m['expanded_instances'],cells=len(g.cells),large=len(g.large),solid=sum(bool(r['solid']) for r in m['spatial']))
    print(json.dumps(report,indent=2))
if __name__=='__main__':main()
