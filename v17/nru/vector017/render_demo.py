"""Actual NRU CPU demonstration: canonical texture regions and projected planar charts."""
from PIL import Image,ImageDraw
from canonical import Atlas,Region
from clip_project import chart
from tiled import Session
from math import sin,cos
from time import perf_counter
import json
from pathlib import Path
import sys

def main(out):
    out.mkdir(parents=True,exist_ok=True)
    size=(960,540);n=128
    im=Image.new('RGBA',(n*4,n))
    d=ImageDraw.Draw(im)
    for k,color in enumerate(((110,135,145),(180,135,80),(32,110,150),(190,210,220))):
        x=k*n
        d.rectangle((x,0,x+n-1,n-1),fill=color+(255 if k!=3 else 90,))
        for i in range(0,n,16):
            d.line((x+i,0,x+i,n-1),fill=(45,60,65,255 if k!=3 else 120),width=1)
            d.line((x,i,x+n-1,i),fill=(45,60,65,255 if k!=3 else 120),width=1)
    atlas=Atlas(im,{str(k):Region((k*n,0,(k+1)*n,n)) for k in range(4)})
    surfaces=[];lighting={}
    def add(k,o,u,v,gain=1):
        p=chart(str(k),o,tuple(a/n for a in u),tuple(a/n for a in v),(n,n),size,70,.05,len(surfaces))
        if p:
            lighting[len(surfaces)]=(gain,(0,0,0));surfaces.append(p)
    # Room, tiled floor, wall, recessed blue pool and repeating columns.
    add(0,(-8,-2,2),(16,0,0),(0,0,20),.8)
    add(1,(-8,-2,22),(16,0,0),(0,9,0),1.1)
    add(0,(-8,-2,2),(0,0,20),(0,9,0),.7)
    add(0,(8,-2,2),(0,0,20),(0,9,0),.9)
    add(2,(-3,-1.98,5),(6,0,0),(0,0,12),1.1)
    for z in (8,13,18):
        for x in (-5,5):
            add(1,(x,-2,z),(.6,0,0),(0,6,0),1.2)
            add(1,(x+.6,-2,z),(0,0,.7),(0,6,0),.6)
    add(3,(-2,-.8,9),(4,0,0),(0,2.7,0),1)
    session=Session(atlas)
    t=perf_counter();img,stats=session.compose(size,surfaces,16,lighting);elapsed=perf_counter()-t
    bg=Image.new('RGBA',size,(35,45,58,255));bg.alpha_composite(img)
    bg.convert('RGB').save(out/'nru_cpu.png')
    im.save(out/'atlas.png')
    (out/'report.json').write_text(json.dumps(dict(width=size[0],height=size[1],surfaces=len(surfaces),atlas_regions=4,seconds=elapsed,**stats),indent=2))
    print((out/'report.json').read_text())
if __name__=='__main__':main(Path(sys.argv[1] if len(sys.argv)>1 else 'nru-output'))
