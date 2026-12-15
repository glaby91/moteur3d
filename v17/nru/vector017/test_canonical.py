from canonical import Atlas,Region,Patch
from PIL import Image

def run():
    im=Image.new('RGBA',(16,8),'red')
    im.paste('blue',(8,0,16,8))
    atlas=Atlas(im,{'red':Region((0,0,8,8)),'blue':Region((8,0,16,8))})
    base=Patch('red',(0,0,8,8),(1,0,0,0,1,0))
    mask=Image.new('L',(8,8),0);mask.paste(255,(0,0,4,8))
    top=Patch('blue',(0,0,8,8),(1,0,0,0,1,0),1,mask)
    second=Patch('red',(8,0,16,8),(1,0,-8,0,1,0))
    image=atlas.compose((16,8),[top,base,second])
    assert image.getpixel((1,1))==(0,0,255,255)
    assert image.getpixel((6,1))==(255,0,0,255)
    assert image.getpixel((12,1))==(255,0,0,255)
    clip=Patch('blue',(-4,0,4,8),(1,0,4,0,1,0))
    assert atlas.compose((8,8),[clip]).getbbox()==(0,0,4,8)
    try:Atlas(im,{'bad':Region((0,0,17,8))})
    except ValueError:pass
    else:raise AssertionError('invalid atlas accepted')
    # Identity projective mapping must match affine composition.
    identity=Patch('red',(0,0,8,8),(1,0,0,0,1,0,0,0))
    assert atlas.compose((8,8),[identity]).tobytes()==atlas.compose((8,8),[base]).tobytes()
    # Clipping must preserve the global mapping, not move the projective origin.
    gradient=Image.new('RGBA',(64,64))
    gradient.putdata([(x*4,y*4,32,255) for y in range(64) for x in range(64)])
    a=Atlas(gradient,{'g':Region((0,0,64,64))})
    from random import Random
    rng=Random(17017)
    for _ in range(1000):
        ox,oy=rng.randrange(1,12),rng.randrange(1,12)
        h,i=rng.uniform(-.002,.01),rng.uniform(-.002,.01)
        inv=(.8,.12,3,.04,.9,4,h,i)
        full=a.compose((48,48),[Patch('g',(0,0,48,48),inv)])
        k=1+h*ox+i*oy
        shifted=tuple(v/k for v in (inv[0],inv[1],inv[2]+inv[0]*ox+inv[1]*oy,inv[3],inv[4],inv[5]+inv[3]*ox+inv[4]*oy,h,i))
        clipped=a.compose((48-ox,48-oy),[Patch('g',(-ox,-oy,48-ox,48-oy),shifted)])
        target=full.crop((ox,oy,48,48))
        assert max(abs(x-y) for x,y in zip(clipped.tobytes(),target.tobytes()))<=1
    try:a.compose((20,20),[Patch('g',(0,0,20,20),(1,0,0,0,1,0,-.1,0))])
    except ValueError:pass
    else:raise AssertionError('projective horizon accepted')
    print('NRU canonical atlas checks passed; 1000 projective crop cases')
if __name__=='__main__':run()
