"""World-position orthographic diagnostic using only measured master views.
Only matching yaw and exact acquired azimuths; no fabricated views or source triangles.
Shows the three acquired fragments at their real scene positions, not a full scene.
"""
import argparse,json,math,time
from pathlib import Path
import numpy as np
from PIL import Image
from runtime import basis
from pack_raylearn020 import read_view
from compose_master021 import compose
from compose_tiled022 import compose_tiled

def main():
    p=argparse.ArgumentParser();p.add_argument('masters',type=Path);p.add_argument('catalogue',type=Path);p.add_argument('out',type=Path);a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=True)
    placements=json.loads((a.catalogue/'placements.json').read_text())
    parents={'luminaire':'v633_lamp_1_0_diffuser','lift':'v613_car_door_1_a','zorb':'v650_zorb_facet_000_0_out'}
    items=[]
    for name,parent in parents.items():
        root=a.masters/name;m=json.loads((root/'manifest.json').read_text())
        matches=[x for x in placements if x['asset']==m['asset'] and x['parent']==parent]
        assert len(matches)==1,(name,len(matches))
        x=matches[0];assert abs(x['yaw'])<1e-8
        items.append((name,root,m,x))
    report=[]
    for j,i in ((8,0),(8,16),(8,32)):
        yaw=i*math.tau/64;direction=np.array([math.sin(yaw),0,math.cos(yaw)])
        right,up,forward=basis(-direction)
        coords=np.array([[np.dot(x['center'],v) for v in (right,up,forward)] for _,_,_,x in items])
        radii=np.array([m['radius'] for _,_,m,_ in items])
        lo=(coords[:,:2]-radii[:,None]).min(axis=0);hi=(coords[:,:2]+radii[:,None]).max(axis=0)
        w,h=1920,1080;scale=min((w-80)/(hi[0]-lo[0]),(h-80)/(hi[1]-lo[1]));mid=(lo+hi)/2
        layers=[]
        for k,(name,root,m,x) in enumerate(items):
            v=next(v for v in m['views'] if (v['elevation'],v['azimuth'])==(j,i))
            rgba,d,lost=read_view(root/v['file'],m,v)
            n=max(1,round(2*radii[k]*scale))
            cx=w/2+(coords[k,0]-mid[0])*scale;cy=h/2-(coords[k,1]-mid[1])*scale
            layers.append((rgba,d,round(cx-n/2),round(cy-n/2),coords[k,2],radii[k],n))
        t=time.perf_counter();ref=compose(layers,w,h);baseline=time.perf_counter()-t
        t=time.perf_counter();out=compose_tiled(layers,w,h);elapsed=time.perf_counter()-t
        assert np.array_equal(ref,out)
        Image.fromarray(out).save(a.out/f'world-{i:03d}.png')
        report.append(dict(angle=i,scale=scale,baseline_seconds=baseline,tiled_seconds=elapsed,placements=len(layers)))
    (a.out/'report.json').write_text(json.dumps(dict(scope='three acquired fragments at authored positions, orthographic, not complete WARP',frames=report),indent=2))
if __name__=='__main__':main()
