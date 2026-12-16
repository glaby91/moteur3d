"""Verify phase continuity and texture acquisition, not subjective visual quality."""
import numpy as np
from materials import sample,signature,sample_uv,box_uv,acquisition_resolution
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
    # Asymmetric fixture: red top-left, green top-right, blue bottom-left.
    marker=np.array([[[255,0,0],[0,255,0]],[[0,0,255],[255,255,0]]],np.uint8)
    uv=np.array([[.25,.75],[.75,.75],[.25,.25],[.75,.25]])
    assert np.array_equal(sample_uv(marker,uv),marker.reshape(-1,3))
    # Every WARP box face has the authored corner winding.
    size=np.array([4.,2.,.2])
    for sign in (-1,1):
        p=np.array([[-sign*2,-1,sign*.1],[sign*2,1,sign*.1]])
        assert np.allclose(box_uv(p,[0,0,sign],size,True),[[0,0],[1,1]])
    assert acquisition_resolution(32,True,64,size,True,12,True)==256
    assert acquisition_resolution(32,True,64,size,False,12,True)==96
    # Acquire asymmetric artwork on both opposite faces.
    v=np.asarray(list(triangles(dict(type='box',size=size.tolist()))))
    radius=np.linalg.norm(v,axis=2).max()
    image,_=bake(v/radius,(255,255,255,255),128,3,8,marker,np.zeros(3),radius,1.,False,None,size,True)
    # Front observer +Z has screen right -X; authored +X U increases to screen left.
    for i in (0,4):
        view=image[1,i];yy,xx=np.nonzero(view[...,3]);cy=(yy.min()+yy.max())//2;cx=(xx.min()+xx.max())//2
        y=(yy.min()+cy)//2;left=(xx.min()+cx)//2;right=(cx+xx.max())//2
        assert np.array_equal(view[y,left,:3],[0,255,0])
        assert np.array_equal(view[y,right,:3],[255,0,0])
    print('1000 texture phase tests; depth and silhouette exact; textured fixture passed')
if __name__=='__main__':main()
