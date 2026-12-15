"""1000 deterministic differential upgrade passes, including exact linear photometry."""
from random import Random
from time import perf_counter
from PIL import Image
from canonical import Atlas,Region,Patch
from visibility import Surface
from tiled import Session
import json

def main():
    rng=Random(170271)
    im=Image.new('RGBA',(64,16))
    for y in range(16):
        for x in range(64):
            alpha=255 if x<16 else (0 if x<32 else rng.choice((0,64,127,254,255)))
            im.putpixel((x,y),(rng.randrange(256),rng.randrange(256),rng.randrange(256),alpha))
    atlas=Atlas(im,{str(i):Region((i*16,0,(i+1)*16,16)) for i in range(4)})
    totals=[0.,0.];fragments=[0,0]
    for trial in range(1000):
        size=(rng.randint(8,40),rng.randint(8,40));block=rng.choice((4,8,16,32))
        surfaces=[];lights={}
        for j in range(rng.randint(1,12)):
            x,y=rng.randint(-8,size[0]-1),rng.randint(-8,size[1]-1)
            w,h=rng.randint(1,24),rng.randint(1,24)
            inv=(16/w,0,-x*16/w,0,16/h,-y*16/h)
            if trial%4==0:inv+= (.0002,.0003,1.)
            mask=None
            if j%3==0:
                mask=Image.new('L',(w,h))
                mask.putdata([rng.choice((0,0,64,255)) for _ in range(w*h)])
            depth=(rng.choice((0.,.01,-.01)),rng.choice((0.,.02,-.02)),rng.choice((.1,.5,1.,2.)))
            surfaces.append(Surface(Patch(str(rng.randrange(4)),(x,y,x+w,y+h),inv,rng.randrange(3),mask),depth))
            lights[j]=(rng.choice((.25,1.,1.5)),tuple(rng.choice((0.,.02)) for _ in range(3)))
        if trial%2:lights=None
        results=[]
        for i,optimized in enumerate((False,True)):
            session=Session(atlas,2**20);t=perf_counter()
            out,stats=session.compose(size,surfaces,block,lights,optimized=optimized)
            totals[i]+=perf_counter()-t;fragments[i]+=stats['fragment_tests']
            results.append(out.tobytes())
        assert results[0]==results[1],f'upgrade mismatch at pass {trial}'
    print(json.dumps(dict(passes=1000,pixel_mismatches=0,baseline_seconds=totals[0],optimized_seconds=totals[1],baseline_fragments=fragments[0],optimized_fragments=fragments[1]),indent=2))
if __name__=='__main__':main()
