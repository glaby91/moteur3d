"""NRU 017 CPU reference. Inputs are 2D views and normalized vector masks only."""
from dataclasses import dataclass
from math import cos, sin, radians
from PIL import Image, ImageDraw

@dataclass
class Layer:
    views: dict   # (azimuth, elevation) -> RGBA image
    center: tuple
    size: tuple
    order: int = 0
    rotation: float = 0
    zone: tuple = ()  # normalized 2D contour in the selected image
    decal: object = None
    gain: float = 1.0

def nearest(views, yaw, pitch):
    def score(key):
        a,b=key
        return (((a-yaw+180)%360-180)**2+(b-pitch)**2,b,a)
    return min(views,key=score)

def compose(size,layers,yaw=0,pitch=0):
    out=Image.new('RGBA',size)
    for layer in sorted(layers,key=lambda l:l.order):
        key=nearest(layer.views,yaw,pitch)
        tile=layer.views[key].convert('RGBA')
        w,h=tile.size
        if layer.decal is not None or layer.gain!=1:
            mask=Image.new('L',tile.size,0 if layer.zone else 255)
            if layer.zone:
                ImageDraw.Draw(mask).polygon([(round(x*(w-1)),round(y*(h-1))) for x,y in layer.zone],fill=255)
            edit=tile.copy()
            if layer.decal is not None:
                sticker=layer.decal.convert('RGBA').resize(tile.size,Image.Resampling.BILINEAR)
                edit=Image.composite(sticker,edit,sticker.getchannel('A'))
            rgb=edit.convert('RGB').point(lambda v:v*layer.gain)
            rgb.putalpha(tile.getchannel('A'))
            tile=Image.composite(rgb,tile,mask)
        # Inverse affine map restricted to the visible bounding rectangle.
        x,y=layer.center
        width,height=layer.size
        if min(width,height)<=0: raise ValueError('positive target size required')
        c,s=cos(radians(layer.rotation)),sin(radians(layer.rotation))
        dx=(abs(c)*width+abs(s)*height)/2
        dy=(abs(s)*width+abs(c)*height)/2
        l,t=max(0,int(x-dx)),max(0,int(y-dy))
        r,b=min(size[0],int(x+dx)+1),min(size[1],int(y+dy)+1)
        if l>=r or t>=b: continue
        a,d=c*w/width,s*w/width
        e,f=-s*h/height,c*h/height
        inv=(a,d,w/2+a*(l-x)+d*(t-y),e,f,h/2+e*(l-x)+f*(t-y))
        patch=tile.transform((r-l,b-t),Image.Transform.AFFINE,inv,Image.Resampling.BILINEAR)
        out.alpha_composite(patch,(l,t))
    return out
