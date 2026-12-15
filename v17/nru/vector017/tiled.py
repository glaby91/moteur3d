"""CPU tile scheduler and reference compositor, with bounded exact sample cache."""
from collections import OrderedDict
from math import isfinite
from PIL import Image
from canonical import Patch
from light import SRGB_TO_LINEAR, encode, shade

class Session:
    def __init__(self,atlas,cache_bytes=32*1024*1024):
        self.atlas=atlas # immutable while cached; replace via set_atlas
        self.limit=max(0,cache_bytes)
        self.cache=OrderedDict()
        self.bytes=0
    def invalidate(self):
        self.cache.clear()
        self.bytes=0
    def set_atlas(self,atlas):
        self.invalidate()
        self.atlas=atlas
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
        if len(p.inverse)==9:
            h,i,j=p.inverse[6:]
            inv=(*inv,h,i,j+h*l+i*t)
        tile=self.atlas.compose((r-l,b-t),[Patch(p.region,(0,0,r-l,b-t),inv,p.order,mask)])
        cost=(r-l)*(b-t)*4+(len(key[3]) if key[3] else 0)+512
        if cost<=self.limit:
            while self.cache and self.bytes+cost>self.limit:
                _,(_,n)=self.cache.popitem(last=False);self.bytes-=n
            self.cache[key]=(tile,cost);self.bytes+=cost
        return tile,False
    def compose(self,size,surfaces,block=16,lighting=None,optimized=True):
        # Optional per-surface linear (gain, emission RGB) values. With
        # lighting=None, preserve the encoded-RGBA reference exactly.
        w,h=size
        if min(w,h,block)<=0:raise ValueError('invalid dimensions')
        bins={};lights={};alphas={}
        stats=dict(empty=0,single=0,multiple=0,cache_hits=0,fragment_tests=0,occlusion_rejected=0,transparent_rejected=0)
        for index,s in enumerate(surfaces):
            p=s.patch
            if lighting is not None:
                gain,emit=lighting.get(index,(1.,(0.,0.,0.)))
                if len(emit)!=3 or not all(isfinite(q) and q>=0 for q in (gain,*emit)):
                    raise ValueError('invalid photometry')
                lights[index]=(gain,emit)
            a,b,c=s.reciprocal_depth
            if not all(isfinite(v) for v in (a,b,c)):raise ValueError('invalid depth')
            if len(p.inverse) not in (6,8,9) or not all(isfinite(v) for v in p.inverse):raise ValueError('invalid transform')
            x,y,r,d=p.bounds
            if r<=x or d<=y:raise ValueError('invalid bounds')
            l,t,rr,bb=max(0,x),max(0,y),min(w,r),min(h,d)
            if rr<=l or bb<=t:continue
            image,hit=self.sample(p,(l,t,rr,bb))
            stats['cache_hits']+=hit
            alpha=image.getchannel('A');coverage=alpha.getbbox()
            if coverage is None:
                stats['transparent_rejected']+=1;continue
            if optimized and coverage!=(0,0,rr-l,bb-t):
                u,v,ex,ey=coverage;image=image.crop(coverage);l,t,rr,bb=l+u,t+v,l+ex,t+ey;alpha=alpha.crop(coverage)
            item=(l,t,rr,bb,image,image.load(),a,b,c,p.order,index)
            if optimized:alphas[index]=alpha
            for by in range(t//block,(bb-1)//block+1):
                for bx in range(l//block,(rr-1)//block+1):
                    bins.setdefault((bx,by),[]).append(item)
        out=Image.new('RGBA',size);dst=out.load()
        stats['empty']=((w+block-1)//block)*((h+block-1)//block)-len(bins)
        for (bx,by),items in bins.items():
            x0,y0=bx*block,by*block
            x1,y1=min(w,x0+block),min(h,y0+block)
            # Conservative tile-wide occlusion: an opaque covering layer must
            # be strictly nearer than the entire candidate at every corner.
            occluders=[]
            for item in items:
                l,t,r,b,im,px,a,d,c,order,index=item
                if l<=x0 and t<=y0 and r>=x1 and b>=y1:
                    if (alphas[index] if optimized else im.getchannel('A')).crop((x0-l,y0-t,x1-l,y1-t)).getextrema()==(255,255):
                        zmin=min(a*(x+.5)+d*(y+.5)+c for x in (x0,x1-1) for y in (y0,y1-1))
                        if zmin>0:occluders.append((zmin,index))
            if occluders:
                cutoff,owner=max(occluders)
                kept=[]
                for item in items:
                    l,t,r,b,im,px,a,d,c,order,index=item
                    zmax=max(a*(x+.5)+d*(y+.5)+c for x in (max(l,x0),min(r,x1)-1) for y in (max(t,y0),min(b,y1)-1))
                    if index!=owner and zmax<cutoff-1e-10:stats['occlusion_rejected']+=1
                    else:kept.append(item)
                items=kept
            if len(items)==1:
                l,t,r,b,im,px,a,d,c,_,index=items[0]
                u,v,rr,bb=max(l,x0),max(t,y0),min(r,x1),min(b,y1)
                if min(a*(x+.5)+d*(y+.5)+c for x in (u,rr-1) for y in (v,bb-1))>0:
                    crop=im.crop((u-l,v-t,rr-l,bb-t))
                    if lighting is not None:
                        gain,emit=lights[index]
                        crop=shade(crop,gain,emission=emit)
                        # Maintain zero RGB at zero coverage.
                        crop=Image.composite(crop,Image.new('RGBA',crop.size),crop.getchannel('A').point([0]+[255]*255))
                    out.paste(crop,(u,v))
                    stats['single']+=1
                    continue
            stats['multiple']+=1
            for y in range(y0,y1):
                rowitems=[it for it in items if it[1]<=y<it[3]] if optimized else items
                for x in range(x0,x1):
                    fr=[]
                    for l,t,r,b,im,px,a,d,c,order,index in rowitems:
                        if not (l<=x<r and t<=y<b):continue
                        stats['fragment_tests']+=1
                        rgba=px[x-l,y-t];z=a*(x+.5)+d*(y+.5)+c
                        if rgba[3] and z>0:fr.append((z,order,index,rgba))
                    remain=1.;rgb=[0.,0.,0.]
                    for _,_,index,rgba in sorted(fr,reverse=True):
                        weight=remain*rgba[3]/255
                        if lighting is None:
                            for k in range(3):rgb[k]+=weight*rgba[k]
                        else:
                            gain,emit=lights[index]
                            for k in range(3):rgb[k]+=weight*(SRGB_TO_LINEAR[rgba[k]]*gain+emit[k])
                        remain-=weight
                        if remain<=1e-12:break
                    alpha=1-remain
                    if alpha>0:
                        color=tuple((round(v/alpha) if lighting is None else encode(v/alpha)) for v in rgb)
                        dst[x,y]=color+(round(alpha*255),)
        return out,stats
