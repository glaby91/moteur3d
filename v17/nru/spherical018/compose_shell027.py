"""NRU026: fixed-pose HDR composition with independent local incident-light shells.
Only OpenEXR arrays are consumed, no scene triangles, WARP or Blender.
The optical approximation is measured against the unchanged Cycles reference.
"""
import argparse,json,math,hashlib
from pathlib import Path
import numpy as np
from local_shell025 import unit,sample_panorama

def channels(path):
    import OpenEXR
    with OpenEXR.File(str(path),separate_channels=True) as f:
        out={}
        for i in range(len(f.parts)):
            for k,v in f.channels(i).items():
                if k in out:raise ValueError("duplicate "+k)
                out[k]=v.pixels.copy()
        return out

def get(ch,names,components):
    result=[]
    for c in components:
        hits=[v for k,v in ch.items() if any(k==n+"."+c or k.endswith("."+n+"."+c) for n in names)]
        if len(hits)!=1:raise ValueError("missing/ambiguous "+str((names,c,list(ch))))
        result.append(hits[0])
    return np.stack(result,axis=-1) if len(result)>1 else result[0]

def rgb_exr(path):
    ch=channels(path);return np.stack([ch[c] for c in "RGB"],axis=-1)

def direction_grid(h,w):
    lon=((np.arange(w)+.5)/w-.5)*2*np.pi
    lat=(.5-(np.arange(h)+.5)/h)*np.pi
    l,t=np.meshgrid(lon,lat)
    return np.stack((np.sin(l)*np.cos(t),np.sin(t),np.cos(l)*np.cos(t)),axis=-1)

def calibrate(im):
    if im.ndim!=3 or im.shape[-1]!=3 or not np.isfinite(im).all():raise ValueError("invalid calibration")
    actual=im*2-1;ideal=direction_grid(*im.shape[:2])
    if np.min(np.linalg.norm(actual,axis=-1))<.8:raise ValueError("calibration sphere coverage")
    a=ideal.reshape(-1,3);b=unit(actual).reshape(-1,3)
    u,_,v=np.linalg.svd(a.T@b);mat=u@v
    err=np.linalg.norm(a@mat-b,axis=-1)
    if np.quantile(err,.99)>.08:raise ValueError("direction calibration failed "+str(np.quantile(err,.99)))
    return mat,float(np.quantile(err,.99))

def shell_read(p,d,s,panos,mat,n=None,mode="baseline"):
    center=np.asarray(s["center"]);radius=float(s["radius_m"])
    yaw=s["yaw"];c,si=np.cos(yaw),np.sin(yaw)
    rot=np.array([[c,0,si],[0,1,0],[-si,0,c]])
    anchors=center+np.asarray(s["anchors"])@rot.T
    # Analytic local envelope lookup only; no scene intersection.
    delta=p-center;bd=np.sum(delta*d,axis=-1)
    travel=-bd+np.sqrt(np.maximum(0,bd*bd+radius*radius-np.sum(delta*delta,axis=-1)))
    q=p+d*travel[:,None]
    dist=np.linalg.norm(q[:,None,:]-anchors,axis=-1)/radius
    if mode=="baseline":
        weights=1/np.maximum(dist,1e-4)**4
    else:
        # A nearby probe behind the reflecting surface can see a different environment.
        vec=anchors[None,:,:]-p[:,None,:]
        distance=np.linalg.norm(vec,axis=-1)
        hemisphere=np.sum(vec*n[:,None,:],axis=-1)>=-radius*.015 if n is not None else np.ones_like(dist,dtype=bool)
        hemisphere|=~hemisphere.any(axis=1,keepdims=True)
        angular=np.maximum(0,np.sum(vec*d[:,None,:],axis=-1)/np.maximum(distance,1e-6))
        score=np.where(hemisphere,dist/(.35+.65*angular),np.inf)
        if mode=="nearest":
            weights=np.eye(6)[np.argmin(score,axis=-1)]
        else:
            power=8 if mode=="sharp" else 4
            weights=np.where(hemisphere,1/np.maximum(score,1e-4)**power,0)
            if mode=="two":
                keep=np.argsort(score,axis=-1)[:,:2]
                mask=np.zeros_like(weights,dtype=bool);np.put_along_axis(mask,keep,True,axis=-1)
                weights=np.where(mask,weights,0)
    weights/=weights.sum(axis=-1,keepdims=True)
    uvdir=d@mat.T
    return sum(sample_panorama(im,uvdir)*weights[:,i,None] for i,im in enumerate(panos))

def reflect(p,n,eye,s,panos,mat,rough,mode="baseline"):
    n=unit(n);v=unit(eye-p);d=unit(2*np.sum(n*v,axis=-1,keepdims=True)*n-v)
    # Five direction taps for approximate roughness; no geometry evaluated.
    r=max(0.,min(1.,float(rough)))**2*(.75 if mode=="baseline" else .25)
    if r<.005:return shell_read(p,d,s,panos,mat,n,mode)
    axis=np.zeros_like(d);axis[:,1]=1;axis[np.abs(d[:,1])>.9]=[1,0,0]
    t=unit(np.cross(d,axis));b=np.cross(d,t)
    result=shell_read(p,d,s,panos,mat,n,mode)*.4
    for tangent in (t,-t,b,-b):
        result+=.15*shell_read(p,unit(d+r*tangent),s,panos,mat,n,mode)
    return result

def write_output(root,name,rgb):
    from PIL import Image
    import OpenEXR
    OpenEXR.File({"compression":OpenEXR.ZIP_COMPRESSION},{c:rgb[...,i].astype(np.float32).copy() for i,c in enumerate("RGB")}).write(str(root/(name+".exr")))
    # Same exposure and display transform for both images.
    mapped=np.maximum(rgb,0)/(1+np.maximum(rgb,0))
    srgb=np.where(mapped<=.0031308,12.92*mapped,1.055*mapped**(1/2.4)-.055)
    Image.fromarray(np.rint(np.clip(srgb,0,1)*255).astype(np.uint8)).save(root/(name+".png"))

def run(root,plan,out,factor,mode="baseline"):
    mplan=json.loads(plan.read_text());planned={s["id"]:s for s in mplan["shells"]}
    manifests=sorted(root.glob("*/fixed/manifest.json"))
    if not manifests:raise ValueError("no fixed master shards")
    m0=json.loads(manifests[0].read_text());W,H=m0["width"],m0["height"]
    sx,sy={1:(1,1),4:(2,2),8:(4,2),16:(4,4),64:(8,8)}[factor]
    if W%sx or H%sy:raise ValueError("nondivisible master")
    w,h=W//sx,H//sy
    patches=[];seen=set();outside=set();shards=set()
    for path in manifests:
        m=json.loads(path.read_text())
        if (m["width"],m["height"],m["camera"],m["source_facets"],m["shards"])!=(W,H,m0["camera"],m0["source_facets"],m0["shards"]):raise ValueError("inconsistent shard")
        if m["shard"] in shards:raise ValueError("duplicate shard")
        shards.add(m["shard"])
        outside.update(m["outside_camera"])
        for e in m["patches"]:
            if e["id"] in seen:raise ValueError("duplicate facet")
            seen.add(e["id"]);patches.append((path.parent,e))
    if shards!=set(range(m0["shards"])) or seen&outside or seen|outside!={s["parent"] for s in planned.values()}:raise ValueError("incomplete master acquisition")
    shells={};cal={}
    for path in sorted(root.glob("*/shells/*/manifest.json")):
        m=json.loads(path.read_text());s=m["shell"]
        if s["id"] not in planned or s!=planned[s["id"]] or s["parent"] in shells:raise ValueError("unexpected shell")
        if len(m["files"])!=6 or any(not (path.parent/f).is_file() for f in m["files"]):raise ValueError("missing probes")
        key=(path.parent/m["calibration"]).resolve()
        if key not in cal:cal[key]=calibrate(rgb_exr(key))
        shells[s["parent"]]=(path.parent,m,cal[key][0])
    if set(shells)!={s["parent"] for s in planned.values()} or len(shells)!=len(planned):raise ValueError("incomplete shell bank")
    patches.sort(key=lambda t:t[1]["id"])
    z=np.full((h,w),np.inf,np.float32);owner=np.full((h,w),-1,np.int32)
    rgb=np.zeros((h,w,3),np.float32);pos=np.zeros_like(rgb);normal=np.zeros_like(rgb)
    gloss=np.zeros_like(rgb);oldspec=np.zeros_like(rgb);alpha=np.zeros((h,w),np.float32)
    for idx,(path,e) in enumerate(patches):
        ch=channels(path/e["file"])
        Z=get(ch,["Depth"],"Z");A=get(ch,["Combined"],"A")
        if Z.shape!=(e["height"],e["width"]):raise ValueError("crop mismatch")
        yy,xx=np.nonzero((A>1e-6)&np.isfinite(Z)&(Z>0)&(Z<1e9))
        x=xx+e["x"];y=yy+e["y"]
        good=(x%sx==sx//2)&(y%sy==sy//2)
        xx,yy,x,y=xx[good],yy[good],x[good]//sx,y[good]//sy
        win=Z[yy,xx]<z[y,x];xx,yy,x,y=xx[win],yy[win],x[win],y[win]
        if not len(x):continue
        z[y,x]=Z[yy,xx];owner[y,x]=idx;alpha[y,x]=A[yy,xx]
        rgb[y,x]=get(ch,["Combined"],"RGB")[yy,xx]
        pos[y,x]=get(ch,["Position"],"XYZ")[yy,xx]
        normal[y,x]=get(ch,["Normal"],"XYZ")[yy,xx]
        G=get(ch,["Glossy Color","GlossCol"],"RGB")[yy,xx]
        gloss[y,x]=G
        oldspec[y,x]=G*(get(ch,["Glossy Direct","GlossDir"],"RGB")[yy,xx]+get(ch,["Glossy Indirect","GlossInd"],"RGB")[yy,xx])
    if not np.isfinite(rgb).all():raise ValueError("invalid reference")
    lit=rgb.copy();pure=np.zeros_like(rgb);eye=np.asarray(m0["camera"]["position"])
    nused=0;eligible=0;outshell=0;changed=0
    for idx,(path,e) in enumerate(patches):
        yy,xx=np.nonzero((owner==idx)&(alpha>.99))
        if not len(xx):continue
        p=pos[yy,xx];n=normal[yy,xx];folder,m,mat=shells[e["id"]];s=m["shell"]
        g=gloss[yy,xx];eligible+=len(xx)
        good=np.isfinite(p).all(axis=-1)&np.isfinite(n).all(axis=-1)&(np.linalg.norm(n,axis=-1)>.5)&np.isfinite(g).all(axis=-1)
        inside=np.linalg.norm(p-np.asarray(s["center"]),axis=-1)<=s["radius_m"]*1.05
        outshell+=int(np.count_nonzero(good&~inside));good&=inside
        yy,xx,p,n,g=yy[good],xx[good],p[good],n[good],g[good]
        if not len(xx):continue
        panos=[rgb_exr(folder/f) for f in m["files"]]
        if any(im.shape!=panos[0].shape or not np.isfinite(im).all() for im in panos):raise ValueError("bad shell radiance")
        L=reflect(p,n,eye,s,panos,mat,e["roughness"],mode)
        new=np.maximum(L,0)*np.maximum(g,0)
        lit[yy,xx]=np.maximum(rgb[yy,xx]-oldspec[yy,xx],0)+new
        pure[yy,xx]=new;nused+=len(xx)
        changed+=int(np.count_nonzero(np.max(np.abs(lit[yy,xx]-rgb[yy,xx]),axis=-1)>1e-4))
    if eligible==0 or nused<eligible*.90 or changed==0:raise ValueError(f"shell coverage/change failed {nused}/{eligible}, outside={outshell}, changed={changed}")
    out.mkdir(parents=True,exist_ok=False)
    write_output(out,"geode-cycles-patches",rgb);write_output(out,"geode-nru-shells",lit);write_output(out,"geode-shell-specular",pure)
    np.save(out/"owner.npy",owner)
    # Boundary and interior scores are separate. No reference pixels are injected.
    valid=owner>=0; edge=np.zeros_like(valid)
    edge[:,1:]|=owner[:,1:]!=owner[:,:-1];edge[:,:-1]|=owner[:,1:]!=owner[:,:-1]
    edge[1:]|=owner[1:]!=owner[:-1];edge[:-1]|=owner[1:]!=owner[:-1]
    def mae(mask):return float(np.mean(np.abs(lit[mask]-rgb[mask]))) if mask.any() else None
    def gradient(im):
        L=im@np.array([.2126,.7152,.0722]);return float(np.mean(np.abs(L[:,1:]-L[:,:-1]))+np.mean(np.abs(L[1:]-L[:-1])))
    report=dict(mode=mode,edge_mae=mae(edge&valid),interior_mae=mae(~edge&valid),gradient_reference=gradient(rgb),gradient_nru=gradient(lit),master=[W,H],output=[w,h],sampling_factor=factor,pixel_aspect=sx/sy,source_facets=m0["source_facets"],acquired_patches=len(patches),shells=len(shells),hdr_probes=len(shells)*6,visible_facets=len(np.unique(owner[owner>=0])),visible_pixels=int(np.count_nonzero(owner>=0)),eligible=eligible,shell_pixels=nused,outside_shell=outshell,changed=changed,mean_abs_linear_error=float(np.mean(np.abs(lit[owner>=0]-rgb[owner>=0]))),calibration_p99_max=max(x[1] for x in cal.values()),scope="fixed-view prototype; sparse incident field; Cycles glossy replaced by approximate local HDR lookup; no authored light import; no full spherical object masters")
    (out/"report.json").write_text(json.dumps(report,indent=2));print("NRU026",json.dumps(report),flush=True)

def selftest():
    grid=direction_grid(64,128);rot=np.array([[0,0,1],[0,1,0],[-1,0,0.]])
    fitted,err=calibrate((grid@rot+1)*.5)
    np.testing.assert_allclose(fitted,rot,atol=1e-8)
    s=dict(center=[0,0,0],radius_m=1.,yaw=0.,anchors=np.concatenate((np.eye(3),-np.eye(3))).tolist())
    im=np.full((16,32,3),4,np.float32);p=np.array([[0.,0.,0.]])
    np.testing.assert_allclose(reflect(p,np.array([[0.,0.,1.]]),np.array([0,0,4]),s,[im]*6,rot,.2),4)
    for mode in ("baseline","nearest","sharp","two","hemisphere"):
        np.testing.assert_allclose(reflect(p,np.array([[0.,0.,1.]]),np.array([0,0,4]),s,[im]*6,rot,.2,mode),4)
    print("NRU027 five optical lookup strategies PASS")

if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--test",action="store_true");p.add_argument("--root",type=Path);p.add_argument("--plan",type=Path);p.add_argument("--out",type=Path);p.add_argument("--factor",type=int,choices=(1,4,8,16,64),default=4);p.add_argument("--mode",choices=("baseline","nearest","sharp","two","hemisphere"),default="baseline");a=p.parse_args()
    if a.test:selftest()
    else:run(a.root,a.plan,a.out,a.factor,a.mode)
