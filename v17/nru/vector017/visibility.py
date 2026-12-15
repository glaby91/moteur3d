"""Reference local depth compositor. Depth is reciprocal positive camera Z.
Opaque or translucent patches are sorted only where their screen coverage overlaps.
This is a correctness reference, not the intended GPU implementation.
"""
from dataclasses import dataclass
from math import isfinite
from PIL import Image
from canonical import Patch

@dataclass(frozen=True)
class Surface:
    patch: Patch
    reciprocal_depth: tuple # ax+by+c, evaluated at pixel center

def compose_visible(atlas,size,surfaces):
    w,h=size
    if w<=0 or h<=0:raise ValueError('invalid viewport')
    rows=[[] for _ in range(h)]
    for index,s in enumerate(surfaces):
        a,b,c=s.reciprocal_depth
        if not all(isfinite(v) for v in (a,b,c)):raise ValueError('invalid depth')
        p=s.patch
        x,y,r,d=p.bounds
        l,t,rr,bb=max(0,x),max(0,y),min(w,r),min(h,d)
        if rr<=l or bb<=t:continue
        # Compose only the clipped rectangle, translating the inverse mapping.
        u,v,k,m,n,q=p.inverse[:6]
        inv=(u,v,k+u*l+v*t,m,n,q+m*l+n*t)
        if len(p.inverse)==8:
            g,i=p.inverse[6:]
            den=1+g*l+i*t
            if abs(den)<1e-9:raise ValueError('projective origin on horizon')
            inv=tuple(z/den for z in (*inv,g,i))
        if len(p.inverse)==9:
            h,i,j=p.inverse[6:]
            inv=(*inv,h,i,j+h*l+i*t)
        mask=None
        if p.mask is not None:
            if p.mask.size!=(r-x,d-y):raise ValueError('mask dimensions')
            mask=p.mask.crop((l-x,t-y,rr-x,bb-y))
        tile=atlas.compose((rr-l,bb-t),[Patch(p.region,(0,0,rr-l,bb-t),inv,p.order,mask)])
        pixels=tile.load()
        for yy in range(t,bb):
            rows[yy].append((l,rr,t,pixels,a,b,c,p.order,index))
    out=Image.new('RGBA',size)
    target=out.load()
    for y,spans in enumerate(rows):
        if not spans:continue
        for x in range(min(s[0] for s in spans),max(s[1] for s in spans)):
            fragments=[]
            for l,r,t,pixels,a,b,c,order,index in spans:
                if not l<=x<r:continue
                rgba=pixels[x-l,y-t]
                z=a*(x+.5)+b*(y+.5)+c
                if rgba[3] and z>0:fragments.append((z,order,index,rgba))
            if not fragments:continue
            # Near to far, stop at fully opaque coverage.
            remain=1.;rgb=[0.,0.,0.]
            for _,_,_,rgba in sorted(fragments,reverse=True):
                weight=remain*rgba[3]/255
                for k in range(3):rgb[k]+=weight*rgba[k]
                remain-=weight
                if remain<=1e-12:break
            alpha=1-remain
            if alpha>0:target[x,y]=tuple(round(v/alpha) for v in rgb)+(round(alpha*255),)
    return out
