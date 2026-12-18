"""NRU037: deduplicate physical spherical masters without changing authored surfaces.
The NRU020 catalogue is immutable. A logical object owns multiple physical sphere instances;
a surface master may be reused across arbitrary placements. No source triangles at playback.
"""
import argparse,json,math,hashlib,re
from collections import Counter,defaultdict
from pathlib import Path
import numpy as np

EPS_Q=1e-8
WORLD_TOL=2e-6
UNIQUE_UV={"cse_energetik_fresco","cse_personnage_facade"}
ROTATIONS=[np.array([[1,0,0],[0,1,0],[0,0,1]],float),np.array([[0,0,1],[0,1,0],[-1,0,0]],float),np.array([[-1,0,0],[0,1,0],[0,0,-1]],float),np.array([[0,0,-1],[0,1,0],[1,0,0]],float)]

def object_id(parent):
    # Explicit known authored assemblies only. Never merge unrelated objects spatially.
    if parent.startswith("v650_zorb_"):return "assembly:v650_zorb"
    for pattern in (r"^(v600_garden_tree_\d+)_(?:bark|foliage)$",r"^(plaza_luminaire_\d+)_(?:bezel|globe|led_\d+)$",r"^(v601_indoor_plant_\d+)_.+$",r"^(rev_(?:flower|groundcover|bedgrass)\d+)_\d+$",r"^(v640_(?:butte_plant|fleur_dense)_\d+)_\d+$",r"^(rev_fosse_\d+)_rev_fosse_.+$",r"^(v\d+_(?:ceiling|entry_luminaire|lift_luminaire)_\d+)_(?:diffuser|housing)$"):
        m=re.match(pattern,parent)
        if m:return "assembly:"+m.group(1)
    return "parent:"+parent

def policy(mat,materials,pbr):
    spec=materials[mat];desc=pbr.get(spec.get("textureSet"),{})
    # Preserve material ID. A solid color with no texture files has no UV response.
    solid=desc.get("pattern")=="solid" and not any(desc.get(k) for k in ("imageFile","normalFile","roughnessFile"))
    uv_sensitive=not solid or mat in UNIQUE_UV
    periodic=uv_sensitive and mat not in UNIQUE_UV and desc.get("pattern")!="image"
    # Uniform resizing is safe for baked normals; affine resizing only when no normal-map channel exists.
    normal_tex=bool(desc.get("normalFile")) or "normal" in desc.get("channels",[])
    affine=not normal_tex and bool(desc)
    return uv_sensitive,periodic,affine

def triangle_data(asset):
    v=np.asarray(asset["vertices"],np.float64);uv=np.asarray(asset["uv"],np.float64);f=np.asarray(asset["faces"],np.int64)
    if v.ndim!=2 or v.shape[1]!=3 or uv.shape!=(len(v),2) or f.ndim!=2 or f.shape[1]!=3 or not len(f) or np.any(f<0) or np.any(f>=len(v)):raise ValueError("invalid source asset")
    arr=np.column_stack((v,uv))[f]
    if not np.isfinite(arr).all():raise ValueError("nonfinite source asset")
    return arr

def ordered_triangles(q,values):
    # A cyclic rotation preserves front/back winding. Order of triangles is not geometry.
    n=len(q);rows=np.arange(n)
    choose=np.zeros(n,np.int64)
    for k in (1,2):
        a=q[rows,k];b=q[rows,choose];less=np.zeros(n,bool);equal=np.ones(n,bool)
        for col in range(q.shape[-1]):
            less|=equal&(a[:,col]<b[:,col]);equal&=a[:,col]==b[:,col]
        choose=np.where(less,k,choose)
    order=(choose[:,None]+np.arange(3)[None,:])%3
    qq=q[rows[:,None],order].reshape(n,-1)
    vv=values[rows[:,None],order].reshape(n,-1)
    ix=np.lexsort(tuple(qq[:,i] for i in range(qq.shape[1]-1,-1,-1)))
    return qq[ix],vv[ix]

def canonical(asset,materials,pbr,pinned=False):
    arr=triangle_data(asset);xyz=arr[...,:3];uv=arr[...,3:]
    lo=xyz.min(axis=(0,1));hi=xyz.max(axis=(0,1));center=(lo+hi)*.5;extent=hi-lo
    longest=float(extent.max())
    if longest<=0:raise ValueError("empty physical master")
    uv_sensitive,periodic,affine=policy(asset["material"],materials,pbr)
    if pinned:
        return dict(signature="pinned:"+asset["id"],center=center,scale=np.ones(3),rotation=ROTATIONS[0],radius=float(np.linalg.norm(xyz,axis=-1).max()),values=None,uv_sensitive=True,affine=False)
    scale=np.where(extent>longest*1e-9,extent,longest) if affine else np.full(3,longest)
    local=(xyz-center)/scale
    if uv_sensitive:
        uv0=uv-np.floor(uv.min(axis=(0,1))) if periodic else uv
    else:uv0=np.zeros_like(uv)
    best=None
    for rot in ROTATIONS:
        vals=np.concatenate((local@rot.T,uv0),axis=-1)
        q=np.rint(vals/EPS_Q).astype("<i8")
        qq,vv=ordered_triangles(q,vals)
        h=hashlib.sha256(asset["material"].encode()+qq.tobytes()).hexdigest()
        if best is None or h<best[0]:best=(h,rot,vv)
    return dict(signature=best[0],center=center,scale=scale,rotation=best[1],radius=float(np.linalg.norm(xyz,axis=-1).max()),values=best[2],uv_sensitive=uv_sensitive,affine=affine)

def transform(source,master):
    # canonical = R * inv(S) * (p-c), so p_source = A*p_master+b
    A=np.diag(source["scale"])@source["rotation"].T@master["rotation"]@np.diag(1/master["scale"])
    b=source["center"]-A@master["center"]
    return A,b

def verify_pair(source,master):
    if source["values"] is None or master["values"] is None:return (0.,0.)
    sv=source["values"].reshape(-1,5);mv=master["values"].reshape(-1,5)
    if sv.shape!=mv.shape:return (math.inf,math.inf)
    d=(sv[:,:3]-mv[:,:3])@source["rotation"]*source["scale"]
    err=float(np.linalg.norm(d,axis=1).max())
    uv=float(np.max(np.abs(sv[:,3:]-mv[:,3:]))) if source["uv_sensitive"] else 0.
    return err,uv

def yaw_matrix(yaw):
    c,s=math.cos(yaw),math.sin(yaw)
    return np.array([[c,0,s],[0,1,0],[-s,0,c]])

def build(catalogue,plan,out):
    assets=json.loads((catalogue/"assets.json").read_text())
    placements=json.loads((catalogue/"placements.json").read_text())
    mats=json.loads((catalogue/"materials.json").read_text());pbr=json.loads((catalogue/"pbr.json").read_text())
    shells=json.loads(plan.read_text())["shells"];pinned={s["asset"] for s in shells}
    if len(pinned)!=620:raise ValueError("expected complete immutable geode bank")
    specs={a["id"]:a for a in assets};canon={};groups=defaultdict(list)
    for a in assets:
        c=canonical(a,mats,pbr,a["id"] in pinned);canon[a["id"]]=c;groups[c["signature"]].append(a["id"])
    lookup={};masters={};max_error=0.;max_uv=0.;rejected=0
    for sig,members in sorted(groups.items()):
        # Largest original local sphere becomes the teacher; preserve existing full geode masters.
        candidates=[]
        for ident in sorted(members,key=lambda i:(-canon[i]["radius"],i)):
            c=canon[ident];chosen=None
            for ref in candidates:
                e,u=verify_pair(c,canon[ref])
                if e<=WORLD_TOL and u<=EPS_Q*2:chosen=ref;max_error=max(max_error,e);max_uv=max(max_uv,u);break
            if chosen is None:
                if candidates:rejected+=1
                chosen=ident;candidates.append(ident)
                masters[ident]=dict(master=ident,material=specs[ident]["material"],radius_m=c["radius"],existing_intrinsic_master=ident in pinned,source_assets=[],instances=0,max_instance_radius_m=0.)
            A,b=transform(c,canon[chosen])
            lookup[ident]=(chosen,A,b)
            masters[chosen]["source_assets"].append(ident)
    output=[];logical=defaultdict(list);placed=set();old_seen=set()
    for p in placements:
        ident=p["asset"];key=(p["parent"],tuple(p["cell"]))
        if key in placed:raise ValueError("duplicate physical placement")
        placed.add(key);old_seen.add(ident)
        mid,A,b=lookup[ident];rot=yaw_matrix(p["yaw"]);T=rot@A;origin=np.asarray(p["center"],float)+rot@b
        # The original sphere remains exact/conservative. Its center is the source object's local origin.
        radius=canon[ident]["radius"]*1.02
        # Verify normal transform is nonsingular and preserve front-face orientation.
        if np.linalg.det(T)<=0:raise ValueError("invalid transform")
        N=np.linalg.inv(T).T
        oid=object_id(p["parent"]);iid=p["parent"]+":"+":".join(map(str,p["cell"]))
        row=dict(instance=iid,object=oid,parent=p["parent"],cell=p["cell"],source_asset=ident,master=mid,
            transform_3x3=T.tolist(),translation_m=origin.tolist(),normal_3x3=N.tolist(),sphere_center_m=p["center"],sphere_radius_m=radius,light_shell_id=iid)
        output.append(row);logical[oid].append(row)
        m=masters[mid];m["instances"]+=1;m["max_instance_radius_m"]=max(m["max_instance_radius_m"],radius)
    if old_seen!=set(specs) or not pinned<=set(masters):raise ValueError("lost referenced or archived master")
    if len(output)!=len(placements):raise ValueError("lost physical placement")
    per_parent=len({p["parent"] for p in placements})
    objects=[]
    for oid,children in sorted(logical.items()):
        centers=np.asarray([r["sphere_center_m"] for r in children])
        radii=np.asarray([r["sphere_radius_m"] for r in children])
        bounds_lo=np.min(centers-radii[:,None],axis=0);bounds_hi=np.max(centers+radii[:,None],axis=0)
        anchor=(bounds_lo+bounds_hi)*.5
        # Coarse object sphere is for visibility/selection ONLY, never a lighting shell.
        radius=float(np.max(np.linalg.norm(centers-anchor,axis=1)+radii))
        objects.append(dict(object=oid,parents=sorted({r["parent"] for r in children}),
            instances=[r["instance"] for r in children],center_m=anchor.tolist(),bounds_radius_m=radius,
            physical_spheres=len(children),unique_masters=len({r["master"] for r in children})))
    # Two distinct structures: reusable sphere master and authored logical object.
    report=dict(schema="NRU037-instance-catalogue-v1",source_instances=per_parent,logical_objects=len(logical),physical_sphere_instances=len(output),
        original_unique_masters=len(specs),reusable_masters=len(masters),saved_acquisitions=len(specs)-len(masters),existing_masters_preserved=len(pinned),
        new_masters_to_acquire=len(masters)-len(pinned),max_vertex_error_m=max_error,max_uv_error=max_uv,rejected_collision_groups=rejected,
        reused_master_count=sum(m["instances"]>1 for m in masters.values()),max_instances_one_master=max(m["instances"] for m in masters.values()),
        multi_sphere_objects=sum(o["physical_spheres"]>1 for o in objects),max_light_sphere_radius_m=max(r["sphere_radius_m"] for r in output),
        scope="catalogue only; exact geometry/UV transform validation, no render or GPU speed claim")
    out.mkdir(parents=True,exist_ok=False)
    (out/"report.json").write_text(json.dumps(report,indent=2))
    (out/"masters.json").write_text(json.dumps(list(masters.values()),separators=(",",":")))
    (out/"instances.json").write_text(json.dumps(output,separators=(",",":")))
    (out/"objects.json").write_text(json.dumps(objects,separators=(",",":")))
    # Same acquisition interface as NRU027; archived masters excluded from fresh work.
    queue=[dict(asset=m["master"],instances=m["instances"],radius_m=m["radius_m"],max_instance_radius_m=m["max_instance_radius_m"])
           for m in masters.values() if not m["existing_intrinsic_master"]]
    queue.sort(key=lambda m:(-m["instances"],m["asset"]))
    (out/"acquisition-plan.json").write_text(json.dumps(dict(schema="NRU037-intrinsic-queue-v1",masters=queue),separators=(",",":")))
    print("NRU037",json.dumps(report),flush=True)

if __name__=="__main__":
    p=argparse.ArgumentParser()
    for k in ("catalogue","plan","out"):p.add_argument("--"+k,type=Path,required=True)
    a=p.parse_args();build(a.catalogue,a.plan,a.out)

