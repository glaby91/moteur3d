"""Same-run full atlas versus view-bank benchmark on identical acquired assets."""
import argparse,json,time
from pathlib import Path
import numpy as np
from asset import Library,read_asset
from viewbank import ViewLibrary,convert
from runtime import Session,Instance
from npm import PageLibrary

def main():
    p=argparse.ArgumentParser();p.add_argument('library',type=Path);p.add_argument('out',type=Path);p.add_argument('--npm-budget-mib',type=int,default=3072);a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=True);bank=a.out/'views';bank.mkdir(exist_ok=True)
    m=json.loads((a.library/'scene.json').read_text());objs=[Instance(**r) for r in m['instances']]
    start=time.perf_counter();source_bytes=0
    for src in sorted((a.library/'assets').glob('*.nru')):
        source_bytes+=src.stat().st_size;convert(src,bank/(src.stem+'.nrv'))
    conversion=time.perf_counter()-start;report={}
    t=time.perf_counter();npm=PageLibrary(a.library/'assets',limit=a.npm_budget_mib<<20);preload=time.perf_counter()-t
    initial_loads=npm.loads
    for camera in ('v4_piscine','v4_place'):
        cam=m['cameras'][camera];args=((960,540),objs);kw=dict(eye=cam['position'],target=cam['target'],hfov=float(cam.get('fovDegrees',70)))
        results={};reference=None
        for name,lib in [('full',Library(a.library/'assets')),('views',ViewLibrary(bank)),('npm',npm)]:
            s=Session(lib);times=[]
            for _ in range(3):
                t=time.perf_counter();im,stats=s.render(*args,**kw);times.append(time.perf_counter()-t)
                if reference is None:reference=im.tobytes()
                assert im.tobytes()==reference,(camera,name)
            results[name]=dict(seconds=times,loads=lib.loads,resident_bytes=lib.bytes,decoded_bytes=getattr(lib,'decoded_bytes',None),stats=stats)
        report[camera]=results
    assert npm.loads==initial_loads
    result=dict(npm_preload_seconds=preload,npm_resident_bytes=npm.bytes,npm_render_decompressions=0,conversion_seconds=conversion,source_archive_bytes=source_bytes,view_bank_bytes=sum(p.stat().st_size for p in bank.glob('*.nrv')),pixel_mismatches=0,cameras=report)
    (a.out/'report.json').write_text(json.dumps(result,indent=2));print(json.dumps(result,indent=2))
if __name__=='__main__':main()
