"""NPM CPU reference: immutable preloaded RAM pages addressed by byte offsets.
One arena, no per-view decompression, no per-selection pixel copy.
This is NOT a GPU allocation or a claim of driver-level zero copy.
"""
import math
import numpy as np
from asset import read_asset
from runtime import unit

class PageMap:
    def __init__(self,rgba,depth,offset):
        self.rgba=rgba;self.depth=depth;self.offset=offset
    def select(self,direction):
        x,y,z=unit(direction);e,a=self.depth.shape[:2]
        yaw=math.atan2(x,z)%math.tau;pitch=math.asin(max(-1.,min(1.,y)))
        return min(e-1,max(0,round((pitch/math.pi+.5)*(e-1)))),round(yaw/math.tau*a)%a
    def page(self,angle):
        j,i=angle;e,a,h,w=self.depth.shape
        if not (0<=j<e and 0<=i<a):raise IndexError(angle)
        index=j*a+i;n=h*w
        return dict(color_offset=self.offset+index*n*4,depth_offset=self.offset+e*a*n*4+index*n*4,width=w,height=h,color_stride=w*4,depth_stride=w*4)

class PageLibrary:
    def __init__(self,root,limit=1536<<20):
        from pathlib import Path
        import json,zipfile
        self.maps={};self.loads=0;self.decoded_bytes=0
        # First scan descriptors only, fail before allocating beyond budget.
        entries=[];total=0
        for p in sorted(Path(root).glob('*.nru')):
            with zipfile.ZipFile(p) as z:
                m=json.loads(z.read('manifest.json'))
            shape=tuple(m['layers']['depth']['shape'])
            if len(shape)!=4 or min(shape)<=0:raise ValueError('shape')
            n=math.prod(shape);offset=(total+63)&~63;total=offset+n*8
            if total>limit:raise MemoryError(f'NPM budget exceeded: {total} > {limit}')
            entries.append((p,shape,offset,n))
        self.arena=np.empty(total,np.uint8);self.bytes=total
        for p,shape,offset,n in entries:
            m,_=read_asset(p)
            if m.depth.shape!=shape:raise ValueError('descriptor')
            rgba=np.ndarray(shape+(4,),np.uint8,buffer=self.arena,offset=offset)
            depth=np.ndarray(shape,'<f4',buffer=self.arena,offset=offset+4*n)
            rgba[:]=m.rgba;depth[:]=m.depth
            rgba.setflags(write=False);depth.setflags(write=False)
            self.maps[p.stem]=PageMap(rgba,depth,offset)
            self.loads+=1;self.decoded_bytes+=8*n
        self.arena.setflags(write=False)
    def __getitem__(self,key):return self.maps[key]
