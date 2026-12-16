"""Verify phase continuity and texture acquisition, not subjective visual quality."""
import numpy as np
from materials import sample,signature
from bake_warp import bake
from scene import triangles

def main():
    rng=np.random.default_rng(18004);tex=rng.integers(0,256,(32,32,3),dtype=np.uint8)
    for _ in range(1000):
        p=rng.uniform(-10,10,(32,3));offset=rng.integers(-10,11,3)
        assert np.array_equal(sample(tex,p,[0,0,1]),sample(tex,p+offset,[0,0,1]))
        assert signature(tex,offset,1.,1.)==signature(tex,[0,0,0],1.,1.)
    v=np.asarray(list(triangles(dict(type='box',size=[1,1,.1]))))
    r=float(np.linalg.norm(v,axis=2).max());rgba,depth=bake(v/r,(200,200,200,255),48,3,8,tex,np.zeros(3),r,1.)
    flat,flat_depth=bake(v/r,(200,200,200,255),48,3,8)
    assert np.array_equal(depth,flat_depth)
    assert np.array_equal(rgba[...,3],flat[...,3])
    assert len(np.unique(rgba[rgba[...,3]>0,:3],axis=0))>100
    print('1000 texture phase tests; depth and silhouette exact; textured fixture passed')
if __name__=='__main__':main()
