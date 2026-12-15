"""Planar chart projection including near-plane clipping, without triangle draws."""
from math import tan,radians,isfinite,floor,ceil
from itertools import combinations
from PIL import Image,ImageDraw
from canonical import Patch
from visibility import Surface
from prepare import solve

def clip_polygon(poly,near):
    out=[]
    for a,b in zip(poly,poly[1:]+poly[:1]):
        ia,ib=a[2]>=near,b[2]>=near
        if ia:out.append(a)
        if ia!=ib:
            t=(near-a[2])/(b[2]-a[2])
            out.append((a[0]+t*(b[0]-a[0]),a[1]+t*(b[1]-a[1]),near))
    return out

def chart(region,origin,U,V,extent,viewport,hfov=70.,near=.05,order=0,aa=4,outline=None):
    # Camera position of a chart texel (u,v): origin + u*U + v*V.
    w,h=viewport;tw,th=extent
    if min(w,h,tw,th,near)<=0 or not 0<hfov<180 or aa not in (1,2,4,8):
        raise ValueError('invalid chart dimensions')
    if not all(len(p)==3 and all(isfinite(x) for x in p) for p in (origin,U,V)):
        raise ValueError('invalid chart basis')
    f=w/(2*tan(radians(hfov)/2))
    poly=[tuple(o+u*a+v*b for o,a,b in zip(origin,U,V)) for u,v in (outline if outline is not None else ((0,0),(tw,0),(tw,th),(0,th)))]
    poly=clip_polygon(poly,near)
    if len(poly)<3:return None
    screen=[(w*.5+f*x/z,h*.5-f*y/z) for x,y,z in poly]
    l=max(0,floor(min(x for x,y in screen)));t=max(0,floor(min(y for x,y in screen)))
    r=min(w,ceil(max(x for x,y in screen)));b=min(h,ceil(max(y for x,y in screen)))
    if r<=l or b<=t:return None
    # Invert the homogeneous map directly, avoiding projection of behind-camera corners.
    M=((f*U[0]+w*.5*U[2],f*V[0]+w*.5*V[2],f*origin[0]+w*.5*origin[2]),
       (-f*U[1]+h*.5*U[2],-f*V[1]+h*.5*V[2],-f*origin[1]+h*.5*origin[2]),
       (U[2],V[2],origin[2]))
    try:
        cols=[solve([(*row,float(i==j)) for i,row in enumerate(M)]) for j in range(3)]
    except ValueError:return None # edge-on chart has zero screen area
    A,B,C=zip(*cols)
    inv=(*A,*B,*C)
    mask=Image.new('L',((r-l)*aa,(b-t)*aa))
    ImageDraw.Draw(mask).polygon([((x-l)*aa,(y-t)*aa) for x,y in screen],fill=255)
    if aa>1:mask=mask.resize((r-l,b-t),Image.Resampling.BOX)
    return Surface(Patch(region,(l,t,r,b),inv,order,mask),tuple(C))
