"""CPU organization: project a canonical planar region from camera-space corners.
No triangle rasterization. Near-plane crossing is explicitly unsupported in this
first bridge; the caller must retain those surfaces for a future clipping path.
"""
from math import isfinite,tan,radians
from prepare import patch_from_quad,solve
from visibility import Surface

def project_quad(region,corners,uv,viewport,hfov=70.,near=.05,order=0,aa=4):
    if len(corners)!=4 or len(uv)!=4:raise ValueError('four corners required')
    w,h=viewport
    if w<=0 or h<=0 or not 0<hfov<180 or near<=0:raise ValueError('invalid camera')
    if not all(len(p)==3 and all(isfinite(q) for q in p) for p in corners):
        raise ValueError('invalid camera corners')
    if all(p[2]<near for p in corners):return None
    if any(p[2]<near for p in corners):raise ValueError('near clipping required')
    f=w/(2*tan(radians(hfov)/2))
    screen=tuple((w*.5+f*x/z,h*.5-f*y/z) for x,y,z in corners)
    # Reciprocal camera depth of a planar region is affine in screen coordinates.
    depth=solve([(x,y,1,1/p[2]) for (x,y),p in zip(screen[:3],corners[:3])])
    x,y=screen[3]
    if abs(depth[0]*x+depth[1]*y+depth[2]-1/corners[3][2])>1e-8*max(1,1/corners[3][2]):
        raise ValueError('nonplanar quad')
    p=patch_from_quad(region,screen,uv,viewport,order,aa)
    return Surface(p,depth) if p is not None else None

def box_faces(size,center=(0,0,0)):
    """Six canonical rectangular faces, in stable order, for a box primitive."""
    if len(size)!=3 or any(not isfinite(v) or v<=0 for v in size):raise ValueError('invalid box')
    if len(center)!=3 or not all(isfinite(v) for v in center):raise ValueError('invalid center')
    for axis in range(3):
        u,v=(axis+1)%3,(axis+2)%3
        for sign in (-1,1):
            face=[]
            for a,b in ((-1,-1),(1,-1),(1,1),(-1,1)):
                p=list(center);p[axis]+=sign*size[axis]*.5
                p[u]+=a*size[u]*.5;p[v]+=b*size[v]*.5
                face.append(tuple(p))
            yield axis,sign,tuple(face)
