"""Regression for complex near-field recovery and optional normal acquisition."""
import numpy as np
from runtime import AngularMap,Instance,Session
from bake_warp import bake
from scene import triangles
from tempfile import TemporaryDirectory
from pathlib import Path
from asset import write_asset,read_asset

def main():
    v=np.asarray(list(triangles(dict(type='box',size=[1,1,.1]))))
    r=float(np.linalg.norm(v,axis=2).max())
    rgba,depth,extra=bake(v/r,(220,180,90,255),48,5,8,vector_layers=True)
    ref,z=bake(v/r,(220,180,90,255),48,5,8)
    assert np.array_equal(ref,rgba) and np.array_equal(z,depth)
    n=extra['normal'][rgba[...,3]>0].astype(float)/127
    assert np.all(abs(np.linalg.norm(n,axis=1)-1)<.02)
    with TemporaryDirectory() as d:
        path=Path(d)/'asset.nru';write_asset(path,rgba,depth,extra)
        m,layers=read_asset(path,('normal',))
        assert np.array_equal(layers['normal'],extra['normal'])
        session=Session({'complex':m})
        obj=Instance('complex',(0,0,.4),r)
        a,s=session.render((128,72),[obj])
        b,t=session.render((128,72),[obj],early_z=False,use_cache=False)
        assert s['near_reprojected']==1 and s['near_unsupported']==0
        assert np.any(np.asarray(a)) and a.tobytes()==b.tobytes()
        print('Normal round-trip, unchanged Basic layers, complex near-field recovery and parity passed')
if __name__=='__main__':main()
