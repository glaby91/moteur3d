"""NRU 017 canonical 2D atlas: reference compositor, not yet WARP runtime."""
from dataclasses import dataclass
from math import isfinite, floor, ceil
from PIL import Image, ImageChops

@dataclass(frozen=True)
class Region:
    box: tuple

@dataclass(frozen=True)
class Patch:
    region: str
    bounds: tuple  # screen rectangle, exclusive right/bottom
    inverse: tuple # global screen -> region-local affine coordinates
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
            if len(p.inverse)!=6 or not all(isfinite(x) for x in p.inverse):
                raise ValueError('invalid affine transform')
            x,y,r,b=p.bounds
            if not all(isinstance(v,int) for v in p.bounds) or r<=x or b<=y:
                raise ValueError('invalid bounds')
            l,t,rr,bb=max(0,x),max(0,y),min(size[0],r),min(size[1],b)
            if rr<=l or bb<=t:continue
            a,c,e,d,f,g=p.inverse
            local=(a,c,e+a*l+c*t,d,f,g+d*l+f*t)
            tile=self.regions[p.region].transform((rr-l,bb-t),Image.Transform.AFFINE,local,Image.Resampling.BILINEAR)
            if p.mask is not None:
                if p.mask.size!=(r-x,b-y):raise ValueError('mask dimensions')
                mask=p.mask.convert('L').crop((l-x,t-y,rr-x,bb-y))
                tile.putalpha(ImageChops.multiply(tile.getchannel('A'),mask))
            out.alpha_composite(tile,(l,t))
        return out
