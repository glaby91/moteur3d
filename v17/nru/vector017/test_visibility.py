from visibility import Surface,compose_visible
from canonical import Atlas,Region,Patch
from PIL import Image
from random import Random

def run():
    image=Image.new('RGBA',(24,8),'red')
    image.paste((0,0,255,255),(8,0,16,8))
    image.paste((0,255,0,128),(16,0,24,8))
    atlas=Atlas(image,{k:Region((i*8,0,(i+1)*8,8)) for i,k in enumerate('rbg')})
    def patch(k):return Patch(k,(0,0,8,8),(1,0,0,0,1,0))
    rng=Random(17019)
    for _ in range(1000):
        slope=rng.uniform(.01,.1);cross=rng.uniform(.6,7.4)
        a=Surface(patch('r'),(slope,0,1))
        b=Surface(patch('b'),(0,0,1+slope*cross))
        out=compose_visible(atlas,(8,8),[a,b])
        for x in range(8):
            assert out.getpixel((x,4))==((255,0,0,255) if x+.5>cross else (0,0,255,255))
        assert out.tobytes()==compose_visible(atlas,(8,8),[b,a]).tobytes()
    r=Surface(patch('r'),(0,0,1))
    g=Surface(patch('g'),(0,0,2))
    assert compose_visible(atlas,(8,8),[g,r]).getpixel((4,4))==(127,128,0,255)
    clipped=Surface(Patch('b',(-4,0,4,8),(1,0,4,0,1,0)),(0,0,2))
    out=compose_visible(atlas,(8,8),[r,clipped])
    assert out.getpixel((0,4))==(0,0,255,255)
    assert out.getpixel((4,4))==(255,0,0,255)
    print('NRU visibility: 1000 crossing depth cases, alpha and clipping OK')
if __name__=='__main__':run()
