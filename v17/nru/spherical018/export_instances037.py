"""NRU037 mesh-free master/instance packet. Reads EXR masters and the instance catalogue.
Never reads source geometry; no duplication of master samples per placement.
Local light-shell IDs are preserved but lighting is not yet acquired by this pilot.
"""
import argparse,json,math,hashlib,shutil
from collections import defaultdict
from pathlib import Path
import numpy as np

def scalar(ch,name):
    values=[v for k,v in ch.items() if name in k.split(".")]
    if len(values)!=1:raise ValueError("ambiguous channel "+name)
    return values[0]

def extract(path,step):
    from compose_shell026 import channels,get
    m=json.loads(path.read_text())
    if not m["complete"]:raise ValueError("incomplete master "+m["asset"])
    rows=[]
    for t in m["views"]:
        file=path.parent/t["file"]
        with file.open("rb") as f:
            if hashlib.file_digest(f,"sha256").hexdigest()!=t["sha256"]:raise ValueError("master integrity")
        ch=channels(file)
        A=get(ch,["Combined"],"A");P=get(ch,["Position"],"XYZ");N=get(ch,["Normal"],"XYZ")
        B=get(ch,["NRUBase"],"RGB"); R=scalar(ch,"NRURough");M=scalar(ch,"NRUMetal")
        d=np.asarray(t["view_axis"]);axis=int(np.argmax(np.abs(d)))
        valid=(A>.99)&np.isfinite(P).all(axis=-1)&np.isfinite(N).all(axis=-1)&np.isfinite(B).all(axis=-1)&np.isfinite(R)&np.isfinite(M)
        valid&=(np.linalg.norm(N,axis=-1)>.5)&(np.argmax(np.abs(N),axis=-1)==axis)
        y,x=np.nonzero(valid)
        choose=((x+t["x"])%step==step//2)&((y+t["y"])%step==step//2)
        y,x=y[choose],x[choose]
        if not len(x):continue
        p=P[y,x];n=N[y,x];n/=np.linalg.norm(n,axis=-1,keepdims=True)
        n=np.where((n@d<0)[:,None],-n,n)
        pitch=step*float(t["ortho_scale"])/m["face_side"]
        # P,N,base,roughness,metallic,local radius
        rows.append(np.column_stack((p,n,np.maximum(B[y,x],0),np.clip(R[y,x],0,1),np.clip(M[y,x],0,1),.84*pitch/np.maximum(np.abs(n@d),.5))).astype("<f4"))
    if not rows:raise ValueError("empty master "+m["asset"])
    return m,np.concatenate(rows)

def export(catalogue,bank,out,step,viewer):
    if step not in (1,2,4,8,16):raise ValueError("unsupported sampling factor")
    masters={m["master"]:m for m in json.loads((catalogue/"masters.json").read_text())}
    groups=defaultdict(list)
    instances=json.loads((catalogue/"instances.json").read_text())
    prefab_path=catalogue/"prefabs"
    prefab_expansion=prefab_path.is_dir()
    if prefab_expansion:
        from prefabs037 import instantiate_prefabs
        instances=instantiate_prefabs(prefab_path,instances)
    for i in instances:groups[i["master"]].append(i)
    paths=sorted(bank.rglob("manifest.json"));available={}
    for path in paths:
        m=json.loads(path.read_text());ident=m["asset"]
        if ident not in masters or ident in available:raise ValueError("unexpected/duplicate master "+ident)
        available[ident]=path
    if not available:raise ValueError("empty bank")
    chosen=[i for k in available for i in groups[k]]
    centers=np.asarray([i["sphere_center_m"] for i in chosen]);radii=np.asarray([i["sphere_radius_m"] for i in chosen])
    origin=(np.min(centers-radii[:,None],axis=0)+np.max(centers+radii[:,None],axis=0))*.5
    radius=float(np.max(np.linalg.norm(centers-origin,axis=1)+radii))
    out.mkdir(parents=True,exist_ok=False)
    batches=[];index=[];point_count=0;instance_count=0;expanded=0;max_bound_excess=0.
    with (out/"masters.bin").open("wb") as samples,(out/"instances.bin").open("wb") as transforms:
        for ident,path in sorted(available.items()):
            m,rows=extract(path,step);start=instance_count
            if len(groups[ident])!=masters[ident]["instances"]:raise ValueError("wrong instance count")
            for i in groups[ident]:
                T=np.asarray(i["transform_3x3"],dtype=float);t=np.asarray(i["translation_m"],dtype=float);N=np.asarray(i["normal_3x3"],dtype=float)
                if np.linalg.det(T)<=0 or not np.allclose(T.T@N,np.eye(3),atol=1e-8):raise ValueError("invalid instance transform")
                # Check every sampled world position against its actual physical shell.
                world=rows[:,:3].astype(float)@T.T+t
                excess=float(np.max(np.linalg.norm(world-np.asarray(i["sphere_center_m"]),axis=1))-i["sphere_radius_m"])
                max_bound_excess=max(max_bound_excess,excess)
                if excess>2e-5:raise ValueError("master outside physical shell "+i["instance"])
                # Column-major matrices for WebGL vertex attributes; world origin is subtracted for float precision.
                max_scale=float(np.linalg.svd(T,compute_uv=False).max())
                packet=np.concatenate((T.T.ravel(),t-origin,N.T.ravel(),[max_scale])).astype("<f4")
                transforms.write(packet.tobytes());index.append(dict(instance=i["instance"],object=i["object"],master=ident,light_shell_id=i["light_shell_id"],
                    center_m=i["sphere_center_m"],radius_m=i["sphere_radius_m"]));instance_count+=1
            samples.write(rows.tobytes())
            batches.append(dict(master=ident,point_start=point_count,points=len(rows),instance_start=start,instances=instance_count-start,source_face_side=m["face_side"]))
            point_count+=len(rows);expanded+=len(rows)*(instance_count-start)
    point_bytes=(out/"masters.bin").stat().st_size;transform_bytes=(out/"instances.bin").stat().st_size
    assert point_bytes==point_count*48 and transform_bytes==instance_count*88
    manifest=dict(schema="NRU037-instance-packet-v1",batches=batches,masters=len(batches),instances=instance_count,
        unique_points=point_count,expanded_equivalent_points=expanded,sample_step=step,point_stride_floats=12,instance_stride_floats=22,
        master_bytes=point_bytes,instance_bytes=transform_bytes,world_origin=origin.tolist(),radius_m=radius,max_bound_excess_m=max_bound_excess,
        missing_masters=len(masters)-len(batches),prefab_expansion=prefab_expansion,scope="intrinsic material pilot, independent lighting pending, no source triangles at playback")
    (out/"manifest.json").write_text(json.dumps(manifest,indent=2))
    (out/"instance-index.json").write_text(json.dumps(index,separators=(",",":")))
    shutil.copyfile(viewer,out/"index.html")
    print("NRU037 packet",json.dumps(manifest),flush=True)

if __name__=="__main__":
    p=argparse.ArgumentParser()
    for k in ("catalogue","bank","out","viewer"):p.add_argument("--"+k,type=Path,required=True)
    p.add_argument("--step",type=int,default=4);a=p.parse_args();export(a.catalogue,a.bank,a.out,a.step,a.viewer)
