import numpy as np
from pack_raylearn020 import convert_pixels
from viewbank import encode_view,decode_view
rng=np.random.default_rng(2020)
for i in range(1000):
    a=rng.uniform(.01,1,(4,4)).astype(np.float32)
    rgb=rng.uniform(0,1,(4,4,3)).astype(np.float32)*a[...,None]
    radius=rng.uniform(.1,10);d=rng.uniform(-1,1,(4,4)).astype(np.float32);z=(3+d)*radius
    rgba,depth,lost=convert_pixels(rgb,a,z,radius,3*radius)
    assert lost==0 and np.allclose(depth,d[:,::-1],atol=1e-6)
    assert np.array_equal(rgba[...,3],np.rint(a[:,::-1]*255).astype(np.uint8))
    x,y=decode_view(encode_view(rgba,depth),4,4)
    assert np.array_equal(x,rgba) and np.array_equal(y,depth)
rgb=np.array([[[1.,0.,0.],[0.,0.,.5]]],dtype=np.float32)
rgba,d,lost=convert_pixels(rgb,np.array([[1.,.5]],np.float32),np.array([[2.,4.]],np.float32),1.,3.)
assert rgba.tolist()==[[[0,0,255,128],[255,0,0,255]]]
assert d.tolist()==[[1.,-1.]]
print('PACK020 1000 randomized cases + asymmetric alpha/depth fixture passed')
