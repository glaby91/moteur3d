"""Lossless viewbank checks, including randomized IEEE float32 depth values."""
import tempfile
from pathlib import Path
import numpy as np
from asset import write_asset,read_asset
from viewbank import encode_view,decode_view,convert,ViewLibrary
from runtime import Session,Instance

def main():
    rng=np.random.default_rng(18005)
    for i in range(1000):
        h,w=rng.integers(1,33,2)
        rgb=rng.integers(0,256,(h,w,4),dtype=np.uint8)
        d=rng.uniform(-1,1,(h,w)).astype('<f4')
        a,b=decode_view(encode_view(rgb,d),h,w)
        assert np.array_equal(a,rgb)
        assert b.tobytes()==d.tobytes()
    with tempfile.TemporaryDirectory() as tmp:
        root=Path(tmp);key='f'*64
        rgba=rng.integers(0,256,(3,8,16,16,4),dtype=np.uint8)
        depth=rng.uniform(-1,1,(3,8,16,16)).astype('<f4')
        write_asset(root/(key+'.nru'),rgba,depth)
        convert(root/(key+'.nru'),root/(key+'.nrv'))
        v=ViewLibrary(root,limit=4096);m=v[key]
        for j in range(3):
            for i in range(8):
                assert np.array_equal(m.rgba[j,i],rgba[j,i])
                assert m.depth[j,i].tobytes()==depth[j,i].tobytes()
                assert v.bytes<=4096
        full,_=read_asset(root/(key+'.nru'))
        objs=[Instance(key,(0,0,3),1),Instance(key,(.2,0,4),1),Instance(key,(0,0,.8),1)]
        a,_=Session({key:full}).render((64,48),objs)
        b,_=Session(v).render((64,48),objs)
        assert a.tobytes()==b.tobytes()
    print('1000 lossless view round trips; eviction and mesh-free render parity passed')
if __name__=='__main__':main()
