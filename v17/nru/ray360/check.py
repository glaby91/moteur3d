"""Small reproducible reference and geometry checks. Run from the build directory."""
from pathlib import Path
import tempfile, subprocess
import numpy as np
from scene import triangles
from rebuild import proxy

with tempfile.TemporaryDirectory() as work:
    d=Path(work)
    tri=d/'box.tri'
    with tri.open('w') as f:
        for t in triangles(dict(type='box',size=[2,2,2])):
            print(*(x for v in t for x in v),file=f)
    def run(ref,grid):
        out=d/'box.raw'
        subprocess.run([Path('bake').resolve(),tri,out,'128',str(grid),str(ref)],check=True)
        return out.read_bytes()
    b=run(0,8)
    assert b==run(1,8)
    pixels=np.frombuffer(b,dtype='f4,3i1,u1',offset=16).reshape(64,128)
    assert (pixels['f2']==255).all()
    # Independent slab solution, exact supersample centres.
    y,x=np.mgrid[:512,:1024]
    u=((x+.5)/1024-.5)*np.pi*2
    v=(.5-(y+.5)/512)*np.pi
    r=1/np.maximum.reduce([abs(np.sin(u)*np.cos(v)),abs(np.sin(v)),abs(np.cos(u)*np.cos(v))])
    err=abs(pixels['f0']-r.reshape(64,8,128,8).mean(axis=(1,3))).max()
    assert err<1e-6,err
    assert b[16:]!=run(0,1)[16:]
    verts,faces=proxy(pixels,[0,0,0],32)
    assert faces.min()==1 and faces.max()==len(verts)
    print('max box radius error',err)
