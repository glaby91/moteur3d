"""CPU tile scheduler and reference compositor, with bounded exact sample cache."""
from collections import OrderedDict
from math import isfinite
from PIL import Image
from canonical import Patch

class Session:
    def __init__(self,atlas,cache_bytes=32*1024*1024):
        self.atlas=atlas
        self.limit=max(0,cache_bytes)
        self.cache=OrderedDict()
        self.bytes=0
    def invalidate(self):
        self.cache.clear()
        self.bytes=0
    def sample(self,p,box):
        l,t,r,b=box
        x,y,rr,bb=p.bounds
        mask=None
        if p.mask is not None:
            if p.mask.size!=(rr-x,bb-y):raise ValueError('mask dimensions')
            mask=p.mask.convert('L').crop((l-x,t-y,r-x,b-y))
        key=(p.region,p.inverse,box,mask.tobytes() if mask else None)
        if key in self.cache:
            self.cache.move_to_end(key)
            return self.cache[key][0],True
        a,c,e,d,f,g=p.inverse[:6]
        inv=(a,c,e+a*l+c*t,d,f,g+d*l+f*t)
        if len(p.inverse)==8:
            h,i=p.inverse[6:]
            k=1+h*l+i*t
            if abs(k)<1e-9:raise ValueError('projective origin on horizon')
            inv=tuple(v/k for v in (*inv,h,i))
        tile=self.atlas.compose((r-l,b-t),[Patch(p.region,(0,0,r-l,b-t),inv,p.order,mask)])
        cost=(r-l)*(b-t)*4+(len(key[3]) if key[3] else 0)+512
        if cost<=self.limit:
            while self.cache and self.bytes+cost>self.limit:
                _,(_,n)=self.cache.popitem(last=False);self.bytes-=n
            self.cache[key]=(tile,cost);self.bytes+=cost
        return tile,False
    def compose(self,size,surfaces,block=16):
        w,h=size
        if min(w,h,block)<=0:raise ValueError('invalid dimensions')
        bins={};samples=[]
        stats=dict(empty=0,single=0,multiple=0,cache_hits=0,fragment_tests=0)
        for index,s in enumerate(surfaces):
            p=s.patch
            a,b,c=s.reciprocal_depth
            if not all(isfinite(v) for v in (a,b,c)):raise ValueError('invalid depth')
            if len(p.inverse) not in (6,8) or not all(isfinite(v) for v in p.inverse):raise ValueError('invalid transform')
            x,y,r,d=p.bounds
            if r<=x or d<=y:raise ValueError('invalid bounds')
            l,t,rr,bb=max(0,x),max(0,y),min(w,r),min(h,d)
            if rr<=l or bb<=t:continue
            image,hit=self.sample(p,(l,t,rr,bb))
            stats['cache_hits']+=hit
            item=(l,t,rr,bb,image,image.load(),a,b,c,p.order,index)
            for by in range(t//block,(bb-1)//block+1):
                for bx in range(l//block,(rr-1)//block+1):
                    bins.setdefault((bx,by),[]).append(item)
        out=Image.new('RGBA',size);dst=out.load()
        stats['empty']=((w+block-1)//block)*((h+block-1)//block)-len(bins)
        for (bx,by),items in bins.items():
            x0,y0=bx*block,by*block
            x1,y1=min(w,x0+block),min(h,y0+block)
            if len(items)==1:
                l,t,r,b,im,px,a,d,c,_,_=items[0]
                u,v,rr,bb=max(l,x0),max(t,y0),min(r,x1),min(b,y1)
                if min(a*(x+.5)+d*(y+.5)+c for x in (u,rr-1) for y in (v,bb-1))>0:
                    out.paste(im.crop((u-l,v-t,rr-l,bb-t)),(u,v))
                    stats['single']+=1
                    continue
            stats['multiple']+=1
            for y in range(y0,y1):
                for x in range(x0,x1):
                    fr=[]
                    for l,t,r,b,im,px,a,d,c,order,index in items:
                        if not (l<=x<r and t<=y<b):continue
                        stats['fragment_tests']+=1
                        rgba=px[x-l,y-t];z=a*(x+.5)+d*(y+.5)+c
                        if rgba[3] and z>0:fr.append((z,order,index,rgba))
                    remain=1.;rgb=[0.,0.,0.]
                    for _,_,_,rgba in sorted(fr,reverse=True):
                        weight=remain*rgba[3]/255
                        for k in range(3):rgb[k]+=weight*rgba[k]
                        remain-=weight
                        if remain<=1e-12:break
                    alpha=1-remain
                    if alpha>0:dst[x,y]=tuple(round(v/alpha) for v in rgb)+(round(alpha*255),)
        return out,stats
