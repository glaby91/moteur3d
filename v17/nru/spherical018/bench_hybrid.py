"""Benchmark all NPM Hybrid budgets on an identical camera sequence."""
import argparse,json,time,statistics,math
from pathlib import Path
import numpy as np
from asset import Library
from viewbank import convert
from npm_hybrid import HybridLibrary
from runtime import Session,Instance

def main():
    p=argparse.ArgumentParser();p.add_argument('library',type=Path);p.add_argument('out',type=Path);p.add_argument('--width',type=int,default=960);a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=True);bank=a.out/'views';bank.mkdir(exist_ok=True)
    for src in sorted((a.library/'assets').glob('*.nru')):convert(src,bank/(src.stem+'.nrv'))
    m=json.loads((a.library/'scene.json').read_text());objs=[Instance(**r) for r in m['instances']]
    sequence=[]
    for name in ('v4_piscine','v4_place'):
        c=m['cameras'][name];eye=np.array(c['position']);target=np.array(c['target']);d=target-eye
        # Same camera positions and modest yaw changes for all cache budgets.
        for angle in (0,0,5,-5,10,-10,0):
            r=math.radians(angle);co,si=math.cos(r),math.sin(r)
            new=eye+np.array([co*d[0]+si*d[2],d[1],-si*d[0]+co*d[2]])
            sequence.append(dict(eye=eye,target=new,hfov=float(c.get('fovDegrees',70))))
    args=((a.width,round(a.width*9/16)),objs)
    import hashlib
    refs=[];baseline=Session(Library(a.library/'assets'))
    for kw in sequence:
        im,_=baseline.render(*args,**kw);refs.append(hashlib.sha256(im.tobytes()).hexdigest())
    del baseline
    results={}
    for budget in (64,128,256,512):
        t=time.perf_counter();lib=HybridLibrary(bank,limit=budget<<20);preload=time.perf_counter()-t
        initial_reads=lib.disk_reads;s=Session(lib);times=[];misses=[];peak=0
        for i,kw in enumerate(sequence):
            before=lib.loads;t=time.perf_counter();im,_=s.render(*args,**kw);times.append(time.perf_counter()-t)
            assert hashlib.sha256(im.tobytes()).hexdigest()==refs[i],(budget,i)
            assert lib.bytes<=budget<<20
            peak=max(peak,lib.bytes);misses.append(lib.loads-before)
        assert lib.disk_reads==initial_reads
        results[str(budget)]=dict(preload_seconds=preload,compressed_bytes=lib.compressed_bytes,active_peak_bytes=peak,active_final_bytes=lib.bytes,frame_seconds=times,median_seconds=statistics.median(times),misses_per_frame=misses,loads=lib.loads,hits=lib.hits,evictions=lib.evictions,runtime_disk_reads=0,pixel_mismatches=0)
        lib.close();del s,lib
    report=dict(frames=len(sequence),resolution=list(args[0]),budgets=results)
    (a.out/'report.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
if __name__=='__main__':main()
