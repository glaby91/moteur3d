"""1000 exact cache/Z differential trials and a render with repeated assets."""
from random import Random
from pathlib import Path
from tempfile import TemporaryDirectory
from time import perf_counter
import json,sys
import numpy as np
from runtime import AngularMap,Instance,Session
from acquire import synthetic
from asset import write_asset,read_asset,Library

def main(out):
    out.mkdir(parents=True,exist_ok=True)
    rgba,depth=synthetic(32,5,8)
    key='a'*64
    write_asset(out/(key+'.nru'),rgba,depth,{'bump':np.zeros_like(depth)})
    m,extras=read_asset(out/(key+'.nru'),('bump',))
    assert np.array_equal(m.rgba,rgba) and np.array_equal(m.depth,depth)
    assert extras['bump'].shape==depth.shape
    rng=Random(18001);totals=[0.,0.];hits=0;rejected=0
    for i in range(1000):
        objs=[Instance(key,(rng.uniform(-4,4),rng.uniform(-2,2),rng.uniform(2,15)),rng.uniform(.1,.9),rng.choice((0.,1.,2.))) for j in range(rng.randint(1,16))]
        # Exercise exact same projected transform and overlap.
        objs.extend([Instance(key,(0,0,4),.8),Instance(key,(0,0,4),.8)])
        session=Session({key:m})
        t=perf_counter();a,_=session.render((64,48),objs,early_z=False,use_cache=False);totals[0]+=perf_counter()-t
        t=perf_counter();b,st=session.render((64,48),objs);totals[1]+=perf_counter()-t
        assert a.tobytes()==b.tobytes(),i
        hits+=st['cache_hits'];rejected+=st['occluded']
    lib=Library(out);session=Session(lib)
    objects=[Instance(key,(x*2.2,-.4,z*3.+6),1.,0.) for z in range(12) for x in range(-10,11)]
    t=perf_counter();image,stats=session.render((960,540),objects,eye=(0,2,0),target=(0,0,20));elapsed=perf_counter()-t
    image.save(out/'nru018.png')
    t=perf_counter();repeat,st2=session.render((960,540),objects,eye=(0,2,0),target=(0,0,20));warm=perf_counter()-t
    assert repeat.tobytes()==image.tobytes()
    report=dict(passes=1000,pixel_mismatches=0,baseline_seconds=totals[0],optimized_seconds=totals[1],test_cache_hits=hits,test_occluded=rejected,render_seconds=elapsed,warm_seconds=warm,library_loads=lib.loads,first=stats,repeat=st2,scope='analytic acquisition fixture; not WARP scene or photorealistic')
    (out/'report.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
if __name__=='__main__':main(Path(sys.argv[1] if len(sys.argv)>1 else 'nru018-output'))
