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

class Session:
    def __init__(self,maps,cache_bytes=64<<20):
        self.maps=maps;self.limit=cache_bytes;self.cache=OrderedDict();self.bytes=0
    def pattern(self,asset,angle,diameter,stats):
        key=(asset,angle,diameter)
        if key in self.cache:
            self.cache.move_to_end(key);stats['cache_hits']+=1
            return self.cache[key]
        m=self.maps[asset];rgba=m.rgba[angle];depth=m.depth[angle]
        # Nearest preserves mask/depth correspondence. Filtered mode is future work.
        h,w=depth.shape;xs=np.minimum(w-1,((np.arange(diameter)+.5)*w/diameter).astype(int))
        ys=np.minimum(h-1,((np.arange(diameter)+.5)*h/diameter).astype(int))
        p=(rgba[ys[:,None],xs],depth[ys[:,None],xs])
        cost=sum(x.nbytes for x in p)
        stats['extractions']+=1
        if cost<=self.limit:
            while self.cache and self.bytes+cost>self.limit:
                _,old=self.cache.popitem(last=False);self.bytes-=sum(x.nbytes for x in old)
            self.cache[key]=p;self.bytes+=cost
        return p
    def render(self,size,instances,eye=(0,0,0),target=(0,0,1),hfov=70,ambient=1.,early_z=True):
        w,h=size;f=w/(2*math.tan(math.radians(hfov)/2));eye=np.asarray(eye,dtype=float)
        right,up,forward=basis(np.asarray(target)-eye)
        rgb=np.zeros((h,w,3),np.uint8);zbuf=np.full((h,w),np.inf)
        owner=np.full((h,w),-1,np.int32);pending=[]
        stats=dict(objects=len(instances),outside=0,near_unsupported=0,occluded=0,extractions=0,cache_hits=0,placements=0,alpha_fragments=0)
        for i,obj in enumerate(instances):
            if obj.radius<=0:raise ValueError('invalid radius')
            p=np.asarray(obj.center)-eye;x,y,z=(p@right,p@up,p@forward);r=obj.radius
            if z+r<=.05:stats['outside']+=1;continue
            if z-r<=.05:stats['near_unsupported']+=1;continue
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
            angle=self.maps[obj.asset].select((c*x-s*zz,y,s*x+c*zz))
            rgba,dep=self.pattern(obj.asset,angle,d,stats)
            rgba=rgba[T-t:B-t,L-l:R-l];dep=dep[T-t:B-t,L-l:R-l]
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
