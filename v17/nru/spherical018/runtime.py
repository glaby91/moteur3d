"""NRU018 CPU reference: one angular atlas per asset, sphere placement, Z-before-copy.
Orthographic learned views are a first approximation, not an exact near-field light field.
No mesh data is used by the runtime. RGB is unlit; depth is camera-relative.
"""
from dataclasses import dataclass
from collections import OrderedDict
import math
import numpy as np
from PIL import Image

def unit(v):
    v=np.asarray(v,dtype=np.float64);n=np.linalg.norm(v)
    if n==0:raise ValueError('zero direction')
    return v/n

def basis(direction):
    z=unit(direction);up=np.array([0.,1.,0.])
    if abs(z@up)>.999:up=np.array([0.,0.,1.])
    x=unit(np.cross(up,z));return x,np.cross(z,x),z

@dataclass
class AngularMap:
    # Each angular cell is a circular orthographic observation of the SAME asset.
    # A single logical atlas stores RGBA and signed relative depth channels.
    rgba: np.ndarray # elevation, azimuth, y, x, rgba
    depth: np.ndarray # elevation, azimuth, y, x; normalized [-1,1]
    def __post_init__(self):
        if self.rgba.ndim!=5 or self.rgba.shape[-1]!=4 or self.depth.shape!=self.rgba.shape[:-1]:
            raise ValueError('atlas shape')
        if self.rgba.dtype!=np.uint8 or not np.isfinite(self.depth).all() or np.any(np.abs(self.depth)>1.000001):raise ValueError('atlas channels or depth range')
        self.rgba.setflags(write=False);self.depth.setflags(write=False)
    def select(self,direction):
        x,y,z=unit(direction);e,a=self.rgba.shape[:2]
        yaw=math.atan2(x,z)%math.tau
        pitch=math.asin(max(-1.,min(1.,y)))
        return min(e-1,max(0,round((pitch/math.pi+.5)*(e-1)))),round(yaw/math.tau*a)%a

@dataclass(frozen=True)
class Instance:
    asset:str
    center:tuple
    radius:float
    yaw:float=0.
    box_half:tuple|None=None

class Session:
    def __init__(self,maps,cache_bytes=64<<20):
        self.maps=maps;self.limit=cache_bytes;self.cache=OrderedDict();self.bytes=0
    def pattern(self,asset,angle,diameter,stats,m=None,clip=None):
        key=(asset,angle,diameter,clip)
        if key in self.cache:
            self.cache.move_to_end(key);stats['cache_hits']+=1
            return self.cache[key]
        m=self.maps[asset] if m is None else m;rgba=m.rgba[angle];depth=m.depth[angle]
        # Nearest preserves mask/depth correspondence. Filtered mode is future work.
        h,w=depth.shape;L,T,R,B=clip if clip is not None else (0,0,diameter,diameter)
        xs=np.minimum(w-1,((np.arange(L,R)+.5)*w/diameter).astype(int))
        ys=np.minimum(h-1,((np.arange(T,B)+.5)*h/diameter).astype(int))
        p=(rgba[ys[:,None],xs],depth[ys[:,None],xs])
        cost=sum(x.nbytes for x in p)
        stats['extractions']+=1
        if cost<=self.limit:
            while self.cache and self.bytes+cost>self.limit:
                _,old=self.cache.popitem(last=False);self.bytes-=sum(x.nbytes for x in old)
            self.cache[key]=p;self.bytes+=cost
        return p
    def render(self,size,instances,eye=(0,0,0),target=(0,0,1),hfov=70,ambient=1.,early_z=True,use_cache=True):
        w,h=size
        if min(w,h)<=0 or not 0<hfov<180 or not math.isfinite(ambient) or ambient<0:raise ValueError('camera')
        if not use_cache:self.cache.clear();self.bytes=0
        f=w/(2*math.tan(math.radians(hfov)/2));eye=np.asarray(eye,dtype=float)
        right,up,forward=basis(np.asarray(target)-eye)
        rgb=np.zeros((h,w,3),np.uint8);zbuf=np.full((h,w),np.inf)
        owner=np.full((h,w),-1,np.int32);pending=[]
        stats=dict(objects=len(instances),outside=0,near_unsupported=0,near_reprojected=0,near_projected=0,near_empty=0,near_culled=0,near_sample_pixels=0,occluded=0,extractions=0,cache_hits=0,placements=0,alpha_fragments=0)
        for i,obj in enumerate(instances):
            if obj.radius<=0 or not np.isfinite((*obj.center,obj.radius,obj.yaw)).all():raise ValueError('invalid radius')
            p=np.asarray(obj.center)-eye;x,y,z=(p@right,p@up,p@forward);r=obj.radius
            if z+r<=.05:stats['outside']+=1;continue
            if z-r<=.05 or obj.box_half is not None:
                if obj.box_half is None:
                    # Conservative sphere/frustum rejection before loading learned views.
                    tx=w/(2*f);ty=h/(2*f)
                    if abs(x)-z*tx>r*math.sqrt(1+tx*tx) or abs(y)-z*ty>r*math.sqrt(1+ty*ty):stats['near_culled']+=1;continue
                    pending.append((.05,i,obj,p,z,-1,0,0,0,0,w,h));continue
                from nearfield import face_plan
                plan=face_plan(obj.box_half,obj.yaw,p,right,up,forward,f,w,h)
                if not plan:stats['near_culled']+=1;continue
                L,T,R,B=min(a[0] for a in plan),min(a[1] for a in plan),max(a[2] for a in plan),max(a[3] for a in plan)
                pending.append((max(.05,z-r),i,obj,p,z,0,plan,0,L,T,R,B));continue
            # First reference uses centered orthographic sprite projection.
            # Enlarge sphere bound conservatively to include the proxy rectangle.
            d=max(1,math.ceil(2*f*r/z));cx=w*.5+f*x/z;cy=h*.5-f*y/z
            l,t=math.floor(cx-d/2),math.floor(cy-d/2)
            L,T,R,B=max(0,l),max(0,t),min(w,l+d),min(h,t+d)
            if L>=R or T>=B:stats['outside']+=1;continue
            pending.append((z-r,i,obj,p,z,d,l,t,L,T,R,B))
        transparent=[]
        for near,i,obj,p,z,d,l,t,L,T,R,B in sorted(pending,key=lambda v:(v[0],v[1])):
            Z=zbuf[T:B,L:R]
            if early_z and np.all(Z<near-1e-8):stats['occluded']+=1;continue
            # Select camera direction in asset coordinates (inverse yaw).
            c,s=math.cos(obj.yaw),math.sin(obj.yaw);x,y,zz=-p
            m=self.maps[obj.asset]
            angle=m.select((c*x-s*zz,y,s*x+c*zz)) if d>0 else None
            if d==-1:
                from reproject import project_samples
                rgba,depth=project_samples(m,obj,p,right,up,forward,f,w,h)
                stats['near_reprojected']+=1
                if not np.any(rgba[...,3]):stats['near_empty']+=1;continue
            elif d==0:
                from nearfield import project_box
                rgba,depth,bounds=project_box(m,obj.box_half,obj.yaw,p,right,up,forward,f,w,h,plan=l,crop=True)
                assert bounds==(L,T,R,B)
                stats['near_sample_pixels']+=sum((a[2]-a[0])*(a[3]-a[1]) for a in l)
                stats['near_projected']+=1
                if not np.any(rgba[...,3]):stats['near_empty']+=1;continue
            else:
                clip=None if d<=max(w,h)*2 else (L-l,T-t,R-l,B-t)
                rgba,dep=self.pattern(obj.asset,angle,d,stats,m,clip)
                if clip is None:rgba=rgba[T-t:B-t,L-l:R-l];dep=dep[T-t:B-t,L-l:R-l]
                if not use_cache:self.cache.clear();self.bytes=0
                depth=z+dep*obj.radius
            alpha=rgba[:,:,3]
            O=owner[T:B,L:R]
            take=(alpha==255)&((depth<Z)|((depth==Z)&(i>O)))
            rgb[T:B,L:R][take]=rgba[:,:,:3][take];Z[take]=depth[take];O[take]=i
            # Translucent pixels never become opaque occluders.
            yy,xx=np.nonzero((alpha>0)&(alpha<255))
            for a,b in zip(yy,xx):
                transparent.append((float(depth[a,b]),i,T+a,L+b,rgba[a,b].copy()))
            stats['placements']+=1
        # Exact ordering for the learned proxy depth, including translucent overlap.
        for depth,i,y,x,rgba in sorted(transparent,key=lambda p:(-p[0],p[1])):
            if depth>zbuf[y,x] or (depth==zbuf[y,x] and i<owner[y,x]):continue
            a=float(rgba[3])/255
            rgb[y,x]=np.rint(rgb[y,x]*(1-a)+rgba[:3]*a).astype(np.uint8)
            stats['alpha_fragments']+=1
        rgb=np.clip(np.rint(rgb.astype(np.float32)*ambient),0,255).astype(np.uint8)
        return Image.fromarray(rgb),stats
