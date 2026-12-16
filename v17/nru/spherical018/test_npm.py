"""Validate page offsets, zero-copy CPU selection, budget, and frame equivalence."""
import tempfile
from pathlib import Path
import numpy as np
from asset import write_asset,read_asset
from npm import PageLibrary
from runtime import Session,Instance

def main():
    rng=np.random.default_rng(18006)
    with tempfile.TemporaryDirectory() as d:
        root=Path(d);original={}
        for i in range(7):
            key=f'{i:064x}';shape=(3,8,8+i,9+i)
            rgba=rng.integers(0,256,shape+(4,),dtype=np.uint8)
            depth=rng.uniform(-1,1,shape).astype('<f4')
            write_asset(root/(key+'.nru'),rgba,depth);original[key]=(rgba,depth)
        lib=PageLibrary(root);loads=lib.loads
        for _ in range(1000):
            key=list(original)[rng.integers(0,7)];m=lib[key];j,i=int(rng.integers(0,3)),int(rng.integers(0,8))
            p=m.page((j,i));a=m.rgba[j,i];b=m.depth[j,i]
            assert np.shares_memory(a,lib.arena) and np.shares_memory(b,lib.arena)
            assert a.ctypes.data-lib.arena.ctypes.data==p['color_offset']
            assert b.ctypes.data-lib.arena.ctypes.data==p['depth_offset']
            assert a.tobytes()==original[key][0][j,i].tobytes()
            assert b.tobytes()==original[key][1][j,i].tobytes()
        assert lib.loads==loads
        try:PageLibrary(root,limit=1)
        except MemoryError:pass
        else:raise AssertionError('budget')
        maps={k:read_asset(root/(k+'.nru'))[0] for k in original}
        objs=[Instance(k,(i*.3-1,0,3+i*.2),.6) for i,k in enumerate(original)]
        a,_=Session(maps).render((96,64),objs);b,_=Session(lib).render((96,64),objs)
        assert a.tobytes()==b.tobytes()
        print('1000 NPM offset checks; shared CPU memory, budget, no additional loads and render parity passed')
if __name__=='__main__':main()
