"""NRU028: export intrinsic spherical captures + NRU026 light fields to a mesh-free viewer.
Offline only: consumes EXR maps, local poses and HDR probes, never original mesh vertices.
"""
import argparse,json,math,shutil
from pathlib import Path
import numpy as np
from compose_shell026 import channels,get,rgb_exr,calibrate,direction_grid
from local_shell025 import sample_panorama

def scalar(ch,name):
    a=[v for k,v in ch.items() if name in k.split(".")]
    if len(a)!=1:raise ValueError("ambiguous scalar "+name)
    return a[0]

def export(bank,plan,lights,out,viewer,step,probe_side):
    if step<1 or probe_side not in (32,64):raise ValueError("sampling configuration")
    m=json.loads(plan.read_text());shells=sorted(m["shells"],key=lambda s:s["id"])
    if len(shells)!=620 or len({s["asset"] for s in shells})!=620:raise ValueError("unexpected geode catalogue")
    assets={s["asset"]:i for i,s in enumerate(shells)}
    world_center=np.mean([s["center"] for s in shells],axis=0)
    extent=max(np.linalg.norm(np.asarray(s["center"])-world_center)+s["radius_m"] for s in shells)
    out.mkdir(parents=True,exist_ok=False)
    seen=set();count=0;per_asset={};source_samples=0
    with (out/"points.bin").open("wb") as fd:
        for path in sorted(bank.rglob("manifest.json")):
            master=json.loads(path.read_text());ident=master["asset"]
            if ident not in assets or ident in seen or not master["complete"]:raise ValueError("bad master "+ident)
            seen.add(ident);i=assets[ident];s=shells[i];yaw=s["yaw"];c,si=np.cos(yaw),np.sin(yaw)
            rot=np.array([[c,0,si],[0,1,0],[-si,0,c]])
            center=np.asarray(s["center"])-world_center
            ncount=0;side=master["face_side"]
            for t in master["views"]:
                ch=channels(path.parent/t["file"])
                A=get(ch,["Combined"],"A")
                P=get(ch,["Position"],"XYZ");N=get(ch,["Normal"],"XYZ")
                B=get(ch,["NRUBase"],"RGB");R=scalar(ch,"NRURough");M=scalar(ch,"NRUMetal")
                d=np.asarray(t["view_axis"]);axis=int(np.argmax(np.abs(d)))
                valid=(A>.99)&np.isfinite(P).all(axis=-1)&np.isfinite(N).all(axis=-1)&np.isfinite(B).all(axis=-1)&np.isfinite(R)&np.isfinite(M)
                valid&=(np.linalg.norm(N,axis=-1)>.5)&(np.argmax(np.abs(N),axis=-1)==axis)
                # Select the best-conditioned orthographic direction for each surface.
                # Preserve both sides of a two-sided thin facet by orienting to its capture.
                source_samples+=int(valid.sum())
                ys,xs=np.nonzero(valid)
                pick=((xs+t["x"])%step==step//2)&((ys+t["y"])%step==step//2)
                ys,xs=ys[pick],xs[pick]
                if not len(xs):continue
                p=P[ys,xs];n=N[ys,xs];n=n/np.linalg.norm(n,axis=-1,keepdims=True)
                n=np.where((n@d<0)[:,None],-n,n)
                # Radius derived from acquisition pitch and local surface slope, not screen size.
                pitch=step*float(t["ortho_scale"])/side
                radius=.84*pitch/np.maximum(np.abs(n@d),.5)
                rows=np.column_stack((p@rot.T+center,n@rot.T,np.maximum(B[ys,xs],0),
                    np.clip(R[ys,xs],0,1),np.clip(M[ys,xs],0,1),radius,np.full(len(xs),i))).astype("<f4")
                if not np.isfinite(rows).all():raise ValueError("invalid point")
                if np.any(np.linalg.norm(p,axis=-1)>s["radius_m"]*1.03):raise ValueError("position outside local shell")
                fd.write(rows.tobytes());ncount+=len(rows)
            if not ncount:raise ValueError("empty physical facet "+ident)
            per_asset[ident]=ncount;count+=ncount
    if seen!=set(assets):raise ValueError("missing spherical masters")
    # Canonical world-aligned HDR panoramas packed into a GPU 2D atlas.
    h=probe_side;w=2*h;cols=4096//w;rows=math.ceil(len(shells)*6/cols)
    atlas=np.zeros((rows*h,cols*w,4),dtype="<f2")
    dirs=direction_grid(h,w);cal={};got=set()
    by_id={s["id"]:i for i,s in enumerate(shells)}
    for path in sorted(lights.glob("*/shells/*/manifest.json")):
        data=json.loads(path.read_text());s=data["shell"];i=by_id[s["id"]]
        if i in got or s!=shells[i]:raise ValueError("duplicate or mismatched light shell")
        got.add(i);key=(path.parent/data["calibration"]).resolve()
        if key not in cal:cal[key]=calibrate(rgb_exr(key))[0]
        if len(data["files"])!=6:raise ValueError("incomplete probes")
        for j,name in enumerate(data["files"]):
            im=rgb_exr(path.parent/name);rgb=sample_panorama(im,dirs@cal[key].T)
            if not np.isfinite(rgb).all() or np.max(rgb)>65504:raise ValueError("HDR outside half range")
            tile=i*6+j;x=(tile%cols)*w;y=(tile//cols)*h
            atlas[y:y+h,x:x+w,:3]=np.maximum(rgb,0).astype(np.float16)
            atlas[y:y+h,x:x+w,3]=1
    if len(got)!=len(shells):raise ValueError("missing light fields")
    (out/"light.bin").write_bytes(atlas.tobytes())
    # Two rows of RGBA32F: center.xyz,radius then cos(yaw),sin(yaw),unused.
    meta=np.zeros((2,len(shells),4),dtype="<f4")
    for i,s in enumerate(shells):
        meta[0,i,:3]=np.asarray(s["center"])-world_center;meta[0,i,3]=s["radius_m"]
        meta[1,i,:2]=[np.cos(s["yaw"]),np.sin(s["yaw"])]
    (out/"shells.bin").write_bytes(meta.tobytes())
    info=dict(schema="NRU028-webgl-point-v1",points=count,point_stride_floats=13,facets=len(seen),shells=len(got),probes=len(got)*6,
        source_samples=source_samples,sample_step=step,center_world=world_center.tolist(),radius=float(extent),
        atlas_width=cols*w,atlas_height=rows*h,probe_width=w,probe_height=h,atlas_columns=cols,
        source_master="NRU027 six orthographic maps per physical facet",source_lighting="NRU026 six HDR probes per facet",
        min_points_per_facet=min(per_asset.values()),max_points_per_facet=max(per_asset.values()),
        scope="free-camera point splat prototype; approximate diffuse/specular lookup; no authored mesh at playback")
    (out/"manifest.json").write_text(json.dumps(info,indent=2))
    shutil.copyfile(viewer,out/"index.html")
    print("NRU028",json.dumps(info),flush=True)

if __name__=="__main__":
    p=argparse.ArgumentParser()
    for k in ("bank","plan","lights","out","viewer"):p.add_argument("--"+k,type=Path,required=True)
    p.add_argument("--step",type=int,default=4);p.add_argument("--probe-side",type=int,default=64)
    a=p.parse_args();export(a.bank,a.plan,a.lights,a.out,a.viewer,a.step,a.probe_side)
