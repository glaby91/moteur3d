from random import Random
from PIL import Image
from canonical import Atlas,Region,Patch
from visibility import Surface,compose_visible
from tiled import Session

def run():
    rng=Random(17020)
    im=Image.new('RGBA',(32,32))
    im.putdata([(rng.randrange(256),rng.randrange(256),rng.randrange(256),rng.choice((0,64,128,255))) for _ in range(1024)])
    atlas=Atlas(im,{'a':Region((0,0,32,32))})
    session=Session(atlas,65536)
    total=0
    for _ in range(1000):
        surfaces=[]
        for j in range(rng.randrange(1,6)):
            x,y=rng.randrange(-8,24),rng.randrange(-8,24)
            r,b=x+rng.randrange(1,24),y+rng.randrange(1,24)
            inv=(1,0,-x,0,1,-y)
            if j%2:inv+= (0.001,0.002)
            mask=Image.new('L',(r-x,b-y),rng.choice((64,128,255))) if j%3==0 else None
            surfaces.append(Surface(Patch('a',(x,y,r,b),inv,j,mask),(rng.uniform(-.05,.05),rng.uniform(-.05,.05),rng.uniform(-.5,2))))
        ref=compose_visible(atlas,(32,32),surfaces)
        actual,stats=session.compose((32,32),surfaces,rng.choice((4,8,16,32)))
        assert ref.tobytes()==actual.tobytes(), 'tile parity'
        repeat,stats=session.compose((32,32),surfaces,16)
        assert ref.tobytes()==repeat.tobytes()
        assert session.bytes<=session.limit
        total+=stats['cache_hits']
    assert total>0
    session.invalidate()
    assert session.bytes==0 and not session.cache
    print('NRU tiled: 1000 exact reference parity scenes; cache hits',total)
if __name__=='__main__':run()
