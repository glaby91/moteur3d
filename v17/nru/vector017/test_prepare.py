from prepare import inverse_quad,patch_from_quad
from canonical import Atlas,Region
from PIL import Image
from random import Random

def apply(h,p):
    x,y=p
    a,b,c,d,e,f,g,i=h
    k=1+g*x+i*y
    return ((a*x+b*y+c)/k,(d*x+e*y+f)/k)

def run():
    rng=Random(17018)
    uv=((0,0),(64,0),(64,64),(0,64))
    for _ in range(1000):
        x,y=rng.uniform(-20,20),rng.uniform(-20,20)
        forward=(rng.uniform(.7,1.3),rng.uniform(-.1,.1),x,rng.uniform(-.1,.1),rng.uniform(.7,1.3),y,rng.uniform(0,.006),rng.uniform(0,.006))
        screen=tuple(apply(forward,p) for p in uv)
        inverse=inverse_quad(screen,uv)
        for u in [(0,0),(64,64),(32,32),(17,43)]:
            v=apply(inverse,apply(forward,u))
            assert max(abs(a-b) for a,b in zip(u,v))<1e-7
        patch=patch_from_quad('a',screen,uv,(96,96))
        if patch:
            l,t,r,b=patch.bounds
            assert patch.mask.size==(r-l,b-t)
            assert 0<=l<r<=96 and 0<=t<b<=96
    atlas=Atlas(Image.new('RGBA',(64,64),'red'),{'a':Region((0,0,64,64))})
    p=patch_from_quad('a',((10,10),(80,20),(70,80),(20,70)),uv,(96,96))
    out=atlas.compose((96,96),[p])
    assert out.getpixel((40,40))==(255,0,0,255)
    assert out.getpixel((11,78))[3]==0
    assert patch_from_quad('a',((-20,-20),(-10,-20),(-10,-10),(-20,-10)),uv,(96,96)) is None
    for invalid in [((0,0),(1,1),(0,1),(1,0)),((0,0),(1,0),(2,0),(0,1))]:
        try:patch_from_quad('a',invalid,uv,(96,96))
        except ValueError:pass
        else:raise AssertionError('invalid contour accepted')
    print('NRU preparation: 1000 homographies, clipping, mask and invalid contours OK')
if __name__=='__main__':run()
