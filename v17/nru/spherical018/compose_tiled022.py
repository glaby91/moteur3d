"""NRU022 bounded tile compositor: preserve NRU021 display semantics.
No ray tracing or geometry. NumPy CPU reference for future GPU tile dispatch.
"""
import numpy as np
from compose_master021 import compose

def compose_tiled(layers,w,h,tile=128):
    if tile<1:raise ValueError('tile')
    out=np.empty((h,w,3),np.uint8)
    for y in range(0,h,tile):
        for x in range(0,w,tile):
            tw,th=min(tile,w-x),min(tile,h-y)
            active=[(rgba,d,l-x,t-y,z,r,n) for rgba,d,l,t,z,r,n in layers if l<x+tw and l+n>x and t<y+th and t+n>y]
            out[y:y+th,x:x+tw]=compose(active,tw,th)
    return out

def test():
    rng=np.random.default_rng(20261217)
    for _ in range(1000):
        w,h=map(int,rng.integers(1,65,2));layers=[]
        for i in range(int(rng.integers(0,7))):
            n=int(rng.integers(1,20));rgba=rng.integers(0,256,(n,n,4),dtype=np.uint8)
            rgba[...,3]=rng.choice([0,64,128,255],(n,n))
            dep=rng.uniform(-1,1,(n,n)).astype(np.float32)
            x,y=map(int,rng.integers(-30,60,2))
            layers.append((rgba,dep,x,y,float(rng.integers(1,4)),1.,int(rng.integers(1,50))))
        assert np.array_equal(compose(layers,w,h),compose_tiled(layers,w,h,17))
    print('NRU022: 1000 randomized exact parity cases passed',flush=True)

if __name__=='__main__':test()
