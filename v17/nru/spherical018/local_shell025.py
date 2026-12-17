"""NRU025: independent local light shells and immutable object-master planning.
No WARP renderer dependency. Blender/Cycles acquisition uses raylearn020.
All radiance is linear HDR; camera directions and positions use WARP world axes.
"""
import argparse, json, math, subprocess, sys
from pathlib import Path
import numpy as np

def unit(x):
    x=np.asarray(x,dtype=np.float64)
    length=np.linalg.norm(x,axis=-1,keepdims=True)
    if np.any(length<=1e-12): raise ValueError("zero direction")
    return x/length

def plan(catalogue, out, prefix="v650_zorb_facet_", resolution=16384, tile=512):
    """One local shell per physical placement, one immutable material/geometry master per asset.
    Existing catalogue partitions are physical, not screen dependent.
    """
    if resolution<16 or resolution>65536 or tile<1: raise ValueError("resolution/tile")
    c=Path(catalogue); out=Path(out)
    assets={a["id"]:a for a in json.loads((c/"assets.json").read_text())}
    placements=[p for p in json.loads((c/"placements.json").read_text()) if p["parent"].startswith(prefix)]
    if not placements: raise ValueError("no matching authored facets")
    shells=[]; masters={}
    for p in placements:
        a=assets[p["asset"]]; v=np.asarray(a["vertices"],float)
        if not len(v) or not np.isfinite(v).all(): raise ValueError("bad geometry")
        r=float(np.linalg.norm(v,axis=1).max())
        if r<=0: raise ValueError("degenerate geometry")
        # Small enclosing shell, 2% clearance, no global ZORB sphere.
        radius=r*1.02
        extent=np.ptp(v,axis=0)
        masters[a["id"]]=dict(asset=a["id"],resolution=resolution,tile=tile,
            extent_m=extent.tolist(),radius_m=r,material=a["material"],view_grid=[17,64],
            acquisition="Blender Cycles; physical master; independent of shell",
            storage="planned tiled EXR; current RayLearn writer uses scanline ZIP EXR")
        shells.append(dict(id=p["parent"]+":"+":".join(map(str,p["cell"])),asset=a["id"],
            parent=p["parent"],center=p["center"],yaw=p["yaw"],radius_m=radius,
            anchors=(np.concatenate((np.eye(3),-np.eye(3)))*radius).tolist(),
            extent_m=extent.tolist()))
    if len({s["id"] for s in shells})!=len(shells): raise ValueError("duplicate placement")
    if out.exists(): raise FileExistsError(out)
    result=dict(schema="NRU025",masters=list(masters.values()),shells=shells,
        physical_facets=len({p["parent"] for p in placements}),placement_count=len(shells),
        shell_contract="six local spatial anchors, independent directional RGB HDR at each anchor; approximate visibility",
        status="plan only; not acquired")
    out.parent.mkdir(parents=True,exist_ok=True)
    out.write_text(json.dumps(result,indent=2));return result

def sample_panorama(img,d):
    """Longitude atan2(x,z), latitude asin(y); rows north to south. Bilinear, periodic longitude."""
    img=np.asarray(img); d=unit(d)
    h,w=img.shape[:2]
    u=(np.arctan2(d[...,0],d[...,2])/(2*np.pi)+.5)*w-.5
    v=np.clip((.5-np.arcsin(np.clip(d[...,1],-1,1))/np.pi)*h-.5,0,h-1)
    x=np.floor(u).astype(int); y=np.floor(v).astype(int)
    fx=(u-x)[...,None]; fy=(v-y)[...,None]
    return (img[y,x%w]*(1-fx)+img[y,(x+1)%w]*fx)*(1-fy)+(img[np.minimum(y+1,h-1),x%w]*(1-fx)+img[np.minimum(y+1,h-1),(x+1)%w]*fx)*fy

class LightShell:
    """6 spatial anchor panoramas, world directions, local anchor locations.
    This is a sparse approximation to a 4D incident radiance field, not a single HDRI.
    """
    def __init__(self,center,radius,panos,yaw=0):
        self.center=np.asarray(center,float); self.radius=float(radius); self.panos=np.asarray(panos,np.float32)
        if self.center.shape!=(3,) or not np.isfinite(self.center).all() or not np.isfinite(radius) or radius<=0: raise ValueError("shell geometry")
        if self.panos.ndim!=4 or self.panos.shape[0]!=6 or self.panos.shape[-1]!=3 or min(self.panos.shape[1:3])<2 or not np.isfinite(self.panos).all() or np.any(self.panos<0):raise ValueError("six linear HDR panoramas required")
        c,s=np.cos(yaw),np.sin(yaw); rot=np.array([[c,0,s],[0,1,0],[-s,0,c]])
        self.anchors=self.center+(np.concatenate((np.eye(3),-np.eye(3)))@rot.T)*radius
    def read(self,point,direction):
        p=np.asarray(point,float); d=unit(direction)
        if p.shape!=d.shape or p.shape[-1]!=3: raise ValueError("point/direction shape")
        dist=np.linalg.norm(p[...,None,:]-self.anchors,axis=-1)/self.radius
        weights=1/np.maximum(dist,1e-4)**4;weights/=weights.sum(axis=-1,keepdims=True)
        return sum(sample_panorama(im,d)*weights[...,i,None] for i,im in enumerate(self.panos))
    def mirror(self,point,normal,eye):
        n=unit(normal);v=unit(np.asarray(eye)-point)
        d=2*np.sum(n*v,axis=-1,keepdims=True)*n-v
        return self.read(point,d)

def compose(patches,width,height,stride=1):
    """Fixed camera, opaque first-hit points only; premultiplied linear HDR patches.
    Each patch is independent, sparse or dense. x/y in master pixel coordinates.
    Stride is points retained per output cell (area factor 1,4,8,16,64).
    Downsample uses deterministic regular grid and resolves visibility before averaging.
    """
    if stride not in (1,4,8,16,64): raise ValueError("sampling factor")
    sx,sy={1:(1,1),4:(2,2),8:(4,2),16:(4,4),64:(8,8)}[stride]
    # This is point selection, not FSAA: select one aligned point per output footprint.
    z=np.full((height,width),np.inf); rgb=np.zeros((height,width,3),np.float32)
    owner=np.full((height,width),-1,np.int32)
    for idx,p in enumerate(patches):
        x,y,d,c=map(np.asarray,(p["x"],p["y"],p["depth"],p["rgb"]))
        if x.shape!=y.shape or x.shape!=d.shape or c.shape!=x.shape+(3,):raise ValueError("patch shape")
        if np.any(x!=np.floor(x)) or np.any(y!=np.floor(y)):raise ValueError("integer coordinates")
        mask=(x%sx==sx//2)&(y%sy==sy//2)&np.isfinite(d)&(d>0)&np.isfinite(c).all(axis=-1)
        x=(x[mask]//sx).astype(int);y=(y[mask]//sy).astype(int);d=d[mask];c=c[mask]
        valid=(x>=0)&(x<width)&(y>=0)&(y<height)
        x,y,d,c=x[valid],y[valid],d[valid],c[valid]
        # Sort far to near; unique closest candidate per pixel, stable tie by input index.
        key=y*width+x; order=np.lexsort((np.arange(len(d)),d,key))
        key=key[order]; unique=np.r_[True,key[1:]!=key[:-1]] if len(key) else np.zeros(0,bool)
        take=order[unique];x,y,d,c=x[take],y[take],d[take],c[take]
        win=d<z[y,x];x,y,d,c=x[win],y[win],d[win],c[win]
        z[y,x]=d;rgb[y,x]=c;owner[y,x]=idx
    return rgb,z,owner

def selftest():
    # Spatially distinct anchors, HDR > 1, invariance for constant environment.
    a=np.zeros((6,8,16,3),np.float32)
    for i in range(6):a[i]=i+2
    shell=LightShell([0,0,0],1,a)
    np.testing.assert_allclose(shell.read(np.array([[1.,0,0]]),np.array([[0.,0,1]])),2,rtol=1e-6)
    np.testing.assert_allclose(shell.read(np.array([[-1.,0,0]]),np.array([[0.,0,1]])),5,rtol=1e-6)
    constant=LightShell([0,0,0],1,np.full_like(a,8))
    np.testing.assert_allclose(constant.mirror(np.array([[0.,0,0]]),np.array([[0.,0,1]]),[0,0,4]),8)
    np.testing.assert_allclose(sample_panorama(a[0],np.array([[1e-8,0,-1],[-1e-8,0,-1]])),2)
    x,y=np.meshgrid(np.arange(16),np.arange(16))
    patches=[dict(x=x,y=y,depth=np.ones_like(x)*d,rgb=np.full(x.shape+(3,),c)) for d,c in [(2,3),(1,9)]]
    for f,(sx,sy) in {1:(1,1),4:(2,2),8:(4,2),16:(4,4),64:(8,8)}.items():
        rgb,z,own=compose(patches,16//sx,16//sy,f)
        assert np.all(rgb==9) and np.all(z==1) and np.all(own==1)
    print("NRU025 self-test: HDR, spatial anchors, reflection, longitude seam, depth, 5 sampling factors PASS")

def main():
    p=argparse.ArgumentParser(); sub=p.add_subparsers(dest="cmd",required=True)
    sub.add_parser("test")
    q=sub.add_parser("plan");q.add_argument("catalogue",type=Path);q.add_argument("out",type=Path);q.add_argument("--prefix",default="v650_zorb_facet_");q.add_argument("--resolution",type=int,default=16384)
    q=sub.add_parser("acquire");q.add_argument("plan",type=Path);q.add_argument("catalogue",type=Path);q.add_argument("texture_root",type=Path);q.add_argument("out",type=Path);q.add_argument("--blender",default="blender");q.add_argument("--size",type=int);q.add_argument("--samples",type=int);q.add_argument("--view-range");q.add_argument("--asset");q.add_argument("--environment",type=Path)
    a=p.parse_args()
    if a.cmd=="test":selftest()
    elif a.cmd=="plan":
        m=plan(a.catalogue,a.out,a.prefix,a.resolution);print("NRU025",m["physical_facets"],"facets",len(m["masters"]),"unique masters",m["placement_count"],"local shells")
    else:
        m=json.loads(a.plan.read_text()); masters=[x for x in m["masters"] if not a.asset or x["asset"]==a.asset]
        if not masters:raise ValueError("no master selected")
        for asset in masters:
            size=a.size or asset["resolution"]
            # Guard scanline reader/writer peak memory: high-res tiled acquisition is not implemented yet.
            if size>8192:raise ValueError("RayLearn scanline path limited to 8192; 16K-64K tiled writer still required")
            dest=a.out/asset["asset"]
            cmd=[a.blender,"-b","--python-exit-code","1","--python",str(Path(__file__).with_name("raylearn020.py")),"--","--catalogue",str(a.catalogue),"--texture-root",str(a.texture_root),"--asset",asset["asset"],"--profile","master","--size",str(size),"--out",str(dest)]
            if a.samples:cmd+=["--samples",str(a.samples)]
            if a.view_range:cmd+=["--view-range",a.view_range]
            if a.environment:cmd+=["--environment",str(a.environment)]
            subprocess.run(cmd,check=True)

if __name__=="__main__":main()
