"""Prepare NRU 2D patches from projected planar contours; not a scene renderer."""
from math import floor,ceil,isfinite
from PIL import Image,ImageDraw
from canonical import Patch

def solve(rows):
    a=[list(r) for r in rows]
    n=len(a)
    for k in range(n):
        p=max(range(k,n),key=lambda j:abs(a[j][k]))
        if abs(a[p][k])<1e-12:raise ValueError('degenerate correspondence')
        a[k],a[p]=a[p],a[k]
        d=a[k][k];a[k]=[v/d for v in a[k]]
        for j in range(n):
            if j==k:continue
            d=a[j][k]
            a[j]=[x-d*y for x,y in zip(a[j],a[k])]
    return tuple(r[-1] for r in a)

def inverse_quad(screen,uv):
    if len(screen)!=4 or len(uv)!=4:raise ValueError('four corners required')
    rows=[]
    for (x,y),(u,v) in zip(screen,uv):
        if not all(isfinite(q) for q in (x,y,u,v)):raise ValueError('nonfinite corner')
        rows.extend([(x,y,1,0,0,0,-u*x,-u*y,u),(0,0,0,x,y,1,-v*x,-v*y,v)])
    return solve(rows)

def patch_from_quad(region,screen,uv,viewport,order=0,aa=4):
    if aa not in (1,2,4,8):raise ValueError('invalid mask sampling')
    if len(screen)!=4:raise ValueError('four corners required')
    turns=[]
    for j in range(4):
        a,b,c=(screen[(j+i)%4] for i in range(3))
        turns.append((b[0]-a[0])*(c[1]-b[1])-(b[1]-a[1])*(c[0]-b[0]))
    if not (all(v>0 for v in turns) or all(v<0 for v in turns)):
        raise ValueError('quad must be strictly convex and ordered')
    inv=inverse_quad(screen,uv)
    l=max(0,floor(min(x for x,y in screen)));t=max(0,floor(min(y for x,y in screen)))
    r=min(viewport[0],ceil(max(x for x,y in screen)));b=min(viewport[1],ceil(max(y for x,y in screen)))
    if r<=l or b<=t:return None
    mask=Image.new('L',((r-l)*aa,(b-t)*aa))
    ImageDraw.Draw(mask).polygon([((x-l)*aa,(y-t)*aa) for x,y in screen],fill=255)
    if aa>1:mask=mask.resize((r-l,b-t),Image.Resampling.BOX)
    return Patch(region,(l,t,r,b),inv,order,mask)
