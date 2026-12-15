from random import Random
from PIL import Image
from light import fit,response,shade,blend_linear,encode,SRGB_TO_LINEAR
from canonical import Atlas,Region,Patch
from visibility import Surface
from tiled import Session

def run():
    rng=Random(17021)
    dirs=[(0,0),(.5,0),(-.5,0),(0,.5),(0,-.5),(.5,.5)]
    for _ in range(1000):
        coeff=(2.,*(rng.uniform(-.3,.3) for _ in range(5)))
        learned=fit([(u,v,response(coeff,u,v)) for u,v in dirs])
        assert max(abs(a-b) for a,b in zip(coeff,learned))<1e-10
    assert blend_linear([(255,255,255,128),(0,0,0,255)])==(188,188,188,255)
    im=Image.new('RGBA',(8,4),(255,255,255,128))
    im.paste((0,0,0,255),(4,0,8,4))
    atlas=Atlas(im,{'white':Region((0,0,4,4)),'black':Region((4,0,8,4))})
    session=Session(atlas)
    def surface(k,z):return Surface(Patch(k,(0,0,4,4),(1,0,0,0,1,0)),(0,0,z))
    white,black=surface('white',2),surface('black',1)
    out,_=session.compose((4,4),[white,black],lighting={})
    assert out.getpixel((1,1))==(188,188,188,255)
    out,stats=session.compose((4,4),[white,black],lighting={0:(.25,(0,0,0))})
    expected=encode(.25*128/255)
    assert out.getpixel((1,1))==(expected,expected,expected,255)
    assert stats['cache_hits']==2
    # Single layer fast path and slow path must match at identical lighting.
    out,_=session.compose((4,4),[white],lighting={0:(.5,(.1,0,0))})
    absent=surface('black',-1)
    slow,_=session.compose((4,4),[white,absent],lighting={0:(.5,(.1,0,0))})
    assert out.tobytes()==slow.tobytes()
    session.set_atlas(atlas)
    assert not session.cache
    print('NRU light: 1000 calibrated polynomials, linear compositing and cache reuse OK')
if __name__=='__main__':run()
