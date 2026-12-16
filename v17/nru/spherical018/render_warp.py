"""Render a learned WARP scene using ONLY asset library and instance manifest."""
import argparse,json,time
from pathlib import Path
from asset import Library
from runtime import Instance,Session

def main():
    p=argparse.ArgumentParser();p.add_argument('library',type=Path);p.add_argument('out',type=Path)
    p.add_argument('--width',type=int,default=960);p.add_argument('--camera',default='v4_piscine');a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=True)
    m=json.loads((a.library/'scene.json').read_text());objs=[Instance(**r) for r in m['instances']]
    cam=m['cameras'][a.camera];lib=Library(a.library/'assets');session=Session(lib)
    args=((a.width,round(a.width*9/16)),objs)
    kwargs=dict(eye=cam['position'],target=cam['target'],hfov=float(cam.get('fovDegrees',70)))
    t=time.perf_counter();image,stats=session.render(*args,**kwargs);cold=time.perf_counter()-t
    image.save(a.out/'nru018.png')
    import numpy as np
    coverage=float(np.count_nonzero(np.any(np.asarray(image)!=0,axis=2))/ (image.width*image.height))
    assert coverage>.01,'empty or nearly empty frame'
    t=time.perf_counter();repeat,warm_stats=session.render(*args,**kwargs);warm=time.perf_counter()-t
    assert repeat.tobytes()==image.tobytes()
    t=time.perf_counter();ref,_=session.render(*args,**kwargs,early_z=False,use_cache=False);baseline=time.perf_counter()-t
    assert ref.tobytes()==image.tobytes(),'optimization parity'
    report=dict(nonblack_fraction=coverage,visual_validation='not performed; coverage is only a sanity check',expanded_instances=len(objs),split_parents=m.get('split_parents',0),revision=m['revision'],camera=a.camera,source_instances=m['source_instances'],unique_assets=m['unique_assets'],skipped=m['skipped'],acquisition_seconds=m['acquisition_seconds'],cold_seconds=cold,warm_seconds=warm,baseline_seconds=baseline,first=stats,repeat=warm_stats,library_loads=lib.loads,scope=m['scope'])
    (a.out/'report.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
if __name__=='__main__':main()
