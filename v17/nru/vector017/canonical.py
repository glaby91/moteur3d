"""NRU 017 canonical 2D atlas: reference compositor, not yet WARP runtime."""
from dataclasses import dataclass
from math import isfinite, floor
from PIL import Image, ImageChops

@dataclass(frozen=True)
class Region:
    box: tuple

@dataclass(frozen=True)
class Patch:
    region: str
    bounds: tuple  # screen rectangle, exclusive right/bottom
    inverse: tuple # global screen -> region-local affine (6) or projective (8)
    order: int = 0
    mask: object = None # screen rectangle local L mask

class Atlas:
    def __init__(self,image,regions):
        self.image=image.convert('RGBA')
        self.regions={}
        for name,region in regions.items():
            l,t,r,b=region.box
            if not (0<=l<r<=self.image.width and 0<=t<b<=self.image.height):
                raise ValueError('invalid region '+name)
            self.regions[name]=self.image.crop(region.box)
    def compose(self,size,patches):
        out=Image.new('RGBA',size)
        for p in sorted(patches,key=lambda x:x.order):
            if len(p.inverse) not in (6,8,9) or not all(isfinite(x) for x in p.inverse):
                raise ValueError('invalid inverse transform')
            x,y,r,b=p.bounds
            if not all(isinstance(v,int) for v in p.bounds) or r<=x or b<=y:
                raise ValueError('invalid bounds')
            l,t,rr,bb=max(0,x),max(0,y),min(size[0],r),min(size[1],b)
            if rr<=l or bb<=t:continue
            a,c,e,d,f,g=p.inverse[:6]
            local=(a,c,e+a*l+c*t,d,f,g+d*l+f*t)
            method=Image.Transform.AFFINE
            if len(p.inverse)>=8:
                h,i=p.inverse[6:8]
                j=p.inverse[8] if len(p.inverse)==9 else 1.
                # Reject patches crossing the projective horizon. Preparation
                # must split them before composition.
                den=[j+h*xx+i*yy for xx in (l,rr) for yy in (t,bb)]
                if not all(isfinite(v) for v in den) or min(abs(v) for v in den)<1e-9 or min(den)*max(den)<=0:
                    if len(p.inverse)==8:raise ValueError('projective horizon inside patch')
                    # Full homogeneous descriptors may cross a horizon outside the visible mask.
                    tile=sample_singular(self.regions[p.region],(l,t,rr,bb),p.inverse)
                    method=None
                else:
                    k=den[0]
                    local=tuple(v/k for v in (*local,h,i))
                    method=Image.Transform.PERSPECTIVE
            if method is not None:tile=self.regions[p.region].transform((rr-l,bb-t),method,local,Image.Resampling.BILINEAR)
            if p.mask is not None:
                if p.mask.size!=(r-x,b-y):raise ValueError('mask dimensions')
                mask=p.mask.convert('L').crop((l-x,t-y,rr-x,bb-y))
                tile.putalpha(ImageChops.multiply(tile.getchannel('A'),mask))
            out.alpha_composite(tile,(l,t))
        return out


def sample_singular(source,box,inv):
    """Slow guarded fallback for homogeneous charts; premultiplied bilinear."""
    l,t,r,b=box
    out=Image.new('RGBA',(r-l,b-t));dst=out.load()
    src=source.convert('RGBa');px=src.load();w,h=src.size
    a,c,e,d,f,g,i,j,k=inv
    for y in range(t,b):
        for x in range(l,r):
            X,Y=x+.5,y+.5;z=i*X+j*Y+k
            if not isfinite(z) or abs(z)<1e-14:continue
            u=(a*X+c*Y+e)/z;v=(d*X+f*Y+g)/z
            if not (0<=u<w and 0<=v<h):continue
            u=max(0.,min(w-1.,u-.5));v=max(0.,min(h-1.,v-.5))
            ix,iy=floor(u),floor(v);fx,fy=u-ix,v-iy
            p=[px[ix,iy],px[min(ix+1,w-1),iy],px[ix,min(iy+1,h-1)],px[min(ix+1,w-1),min(iy+1,h-1)]]
            weights=((1-fx)*(1-fy),fx*(1-fy),(1-fx)*fy,fx*fy)
            q=[sum(c[n]*weight for c,weight in zip(p,weights)) for n in range(4)]
            if q[3]>0:dst[x-l,y-t]=tuple(min(255,round(v*255/q[3])) for v in q[:3])+(round(q[3]),)
    return out
