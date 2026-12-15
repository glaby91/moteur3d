from random import Random
from math import tan,radians
from PIL import Image
from project import project_quad,box_faces
from canonical import Atlas,Region
from tiled import Session

def run():
    rng=Random(17022)
    uv=((0,0),(32,0),(32,32),(0,32))
    viewport=(128,96)
    f=64/tan(radians(35))
    for _ in range(1000):
        z=rng.uniform(3,10)
        dx,dy=rng.uniform(-1,1),rng.uniform(-1,1)
        corners=tuple((dx+x,dy+y,z+.2*x+.1*y) for x,y in ((-1,-1),(1,-1),(1,1),(-1,1)))
        s=project_quad('a',corners,uv,viewport)
        assert s is not None
        a,b,c=s.reciprocal_depth
        h=s.patch.inverse
        for (x,y,z),(u,v) in zip(corners,uv):
            X,Y=64+f*x/z,48-f*y/z
            assert abs(a*X+b*Y+c-1/z)<1e-10
            d=1+h[6]*X+h[7]*Y
            assert abs((h[0]*X+h[1]*Y+h[2])/d-u)<1e-7
            assert abs((h[3]*X+h[4]*Y+h[5])/d-v)<1e-7
    faces=list(box_faces((2,2,2),(0,0,5)))
    assert len(faces)==6
    atlas=Atlas(Image.new('RGBA',(32,32),'red'),{'a':Region((0,0,32,32))})
    # Front and back faces overlap; the front surface must own the center.
    a=project_quad('a',faces[4][2],uv,viewport)
    b=project_quad('a',faces[5][2],uv,viewport)
    assert a.reciprocal_depth[2]>b.reciprocal_depth[2]
    out,_=Session(atlas).compose(viewport,[a,b])
    assert out.getpixel((64,48))==(255,0,0,255)
    assert project_quad('a',[(x,y,-1) for x,y in uv],uv,viewport) is None
    try:project_quad('a',[(0,0,-1),(1,0,1),(1,1,1),(0,1,-1)],uv,viewport)
    except ValueError:pass
    else:raise AssertionError('unsupported near crossing silently accepted')
    print('NRU projection: 1000 camera-space quads and box overlap OK')
if __name__=='__main__':run()
