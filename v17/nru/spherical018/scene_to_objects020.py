"""Offline scene partitioner for RayLearn. Surface clipping preserves UVs, no artificial caps.
Exports a WARP-compatible acquisition scene and a separate placement catalogue.
All source triangles are offline only. A single asset is learned once.
"""
import argparse,hashlib,json,math,sys
from pathlib import Path
from collections import defaultdict,Counter
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'ray360'))
from scene import triangles

def read(path):
    doc=json.loads(path.read_text(encoding='utf-8-sig'));root=path.parent.resolve();tables={}
    for k,field in [('geometry','meshes'),('instances','instances'),('materials','materials'),('pbr','sets')]:
        table={}
        for rel in dict.fromkeys(p for s in doc['sectors'] for p in s.get(k,[])):
            p=(root/rel).resolve()
            if not p.is_relative_to(root):raise ValueError('unsafe path')
            for item in json.loads(p.read_text(encoding='utf-8-sig'))[field]:table[item['id']]=item
        tables[k]=table
    return doc,tables

def box_data(size,unique):
    x,y,z=np.asarray(size)*.5
    faces=[[(-x,-y,z),(x,-y,z),(x,y,z),(-x,y,z)],[(x,-y,-z),(-x,-y,-z),(-x,y,-z),(x,y,-z)],[(x,-y,z),(x,-y,-z),(x,y,-z),(x,y,z)],[(-x,-y,-z),(-x,-y,z),(-x,y,z),(-x,y,-z)],[(-x,y,z),(x,y,z),(x,y,-z),(-x,y,-z)],[(-x,-y,-z),(x,-y,-z),(x,-y,z),(-x,-y,z)]]
    result=[]
    for k,face in enumerate(faces):
        u=1. if unique else (size[0] if k<2 or k>=4 else size[2])*.5
        v=1. if unique else (size[1] if k<4 else size[2])*.5
        corners=np.column_stack((face,[(0,0),(u,0),(u,v),(0,v)]))
        result.extend((corners[[0,1,2]],corners[[0,2,3]]))
    return np.asarray(result)

def mesh_data(mesh,size,unique):
    if mesh['type']=='box':return box_data(size,unique)
    if mesh['type']=='triangle_mesh':
        v=np.asarray(mesh['vertices'],float);f=np.asarray(mesh['faces'],int)
        if v.ndim!=2 or v.shape[1]!=3 or f.ndim!=2 or f.shape[1]!=3 or np.any(f<0) or np.any(f>=len(v)):raise ValueError('invalid mesh')
        uv=np.asarray(mesh.get('uv') or np.zeros((len(v),2)),float)
        if uv.shape!=(len(v),2):raise ValueError('invalid UV')
        return np.column_stack((v*np.asarray(size),uv))[f]
    if mesh['type']=='uv_sphere':
        v=np.asarray(list(triangles(mesh)),float)*np.asarray(size)
        q=v/np.asarray(size)
        u=np.arctan2(q[...,0],q[...,2])/(2*math.pi)%1
        u=np.where((np.ptp(u,axis=1)>.5)[:,None]&(u<.5),u+1,u)
        w=np.arcsin(np.clip(q[...,1]*2,-1,1))/math.pi+.5
        return np.concatenate((v,np.stack((u,w),axis=-1)),axis=-1)
    raise ValueError('unsupported geometry: '+mesh['type'])

def clip(poly,axis,limit,keep_positive):
    if len(poly)==0:return poly
    result=[]
    for a,b in zip(poly,np.roll(poly,-1,axis=0)):
        da=(a[axis]-limit)*(1 if keep_positive else -1)
        db=(b[axis]-limit)*(1 if keep_positive else -1)
        if da>=0:result.append(a)
        if (da>=0)!=(db>=0):
            q=a+(b-a)*da/(da-db);q[axis]=limit;result.append(q)
    return np.asarray(result)

def area(tri):
    return float(np.linalg.norm(np.cross(tri[1,:3]-tri[0,:3],tri[2,:3]-tri[0,:3]))*.5)

def partition(data,maximum=4.):
    if maximum<=0 or not np.isfinite(data).all():raise ValueError('bad input')
    lo=data[...,:3].min(axis=(0,1));hi=data[...,:3].max(axis=(0,1))
    count=np.maximum(1,np.ceil((hi-lo)/maximum).astype(int))
    # Use one shared set of boundaries, with exact endpoints. A flat axis
    # must enclose its source plane rather than round it out of the cell.
    edges=[np.linspace(lo[ax],hi[ax],count[ax]+1) if hi[ax]>lo[ax] else np.array([lo[ax]-maximum/2,hi[ax]+maximum/2]) for ax in range(3)]
    buckets=defaultdict(list)
    for tri in data:
        if area(tri)<=1e-14:continue
        mn=np.array([np.clip(np.searchsorted(edges[ax],tri[:,ax].min(),side='right')-1,0,count[ax]-1) for ax in range(3)])
        mx=np.array([np.clip(np.searchsorted(edges[ax],tri[:,ax].max(),side='right')-1,0,count[ax]-1) for ax in range(3)])
        for i in range(mn[0],mx[0]+1):
            for j in range(mn[1],mx[1]+1):
                for k in range(mn[2],mx[2]+1):
                    index=(i,j,k);p=tri
                    for ax,t in enumerate(index):
                        p=clip(p,ax,edges[ax][t],True)
                        p=clip(p,ax,edges[ax][t+1],False)
                        if len(p)<3:break
                    for t in range(1,len(p)-1):
                        q=p[[0,t,t+1]]
                        if area(q)>1e-14:buckets[index].append(q)
    result=[]
    for index,parts in sorted(buckets.items()):
        arr=np.asarray(parts);mn=arr[...,:3].min(axis=(0,1));mx=arr[...,:3].max(axis=(0,1))
        center=(mn+mx)/2;arr[...,:3]-=center
        if max(mx-mn)>maximum+1e-8:raise AssertionError('oversize pattern')
        result.append((index,center,arr,mx-mn))
    return result

def key_for(arr,material,unique):
    q=arr.copy()
    # Integer UV translations are equivalent only for repeating images.
    if not unique:q[...,3:]-=np.floor(q[...,3:].min(axis=(0,1)))
    q=np.round(q,10);q[q==0]=0
    return hashlib.sha256(material.encode()+q.astype('<f8').tobytes()).hexdigest()

def main():
    p=argparse.ArgumentParser();p.add_argument('scene',type=Path);p.add_argument('out',type=Path);p.add_argument('--max-size',type=float,default=4.)
    a=p.parse_args();doc,t=read(a.scene);out=a.out.resolve();out.mkdir(parents=True,exist_ok=True)
    assets={};placements=[];skipped=Counter();split=0;worst=0.;source_area=0.;output_area=0.;cache={}
    for inst in t['instances'].values():
        mesh=t['geometry'][inst['geometry']];mat=inst['material']
        dims=np.asarray(inst.get('size',mesh.get('size',[1,1,1])),float)
        if np.any(dims<=0):raise ValueError('invalid dimensions')
        unique=mat in ('cse_energetik_fresco','cse_personnage_facade')
        gkey=(inst['geometry'],tuple(dims),unique)
        if gkey not in cache:
            try:arr=mesh_data(mesh,dims,unique)
            except ValueError:
                if mesh['type'] not in ('box','triangle_mesh','uv_sphere'):skipped[mesh['type']]+=1;continue
                raise
            if not len(arr):raise ValueError('empty geometry')
            parts=partition(arr,a.max_size)
            original=sum(map(area,arr));reconstructed=sum(sum(map(area,x[2])) for x in parts)
            if not math.isclose(original,reconstructed,rel_tol=1e-8,abs_tol=1e-8):raise ValueError(f'partition surface area mismatch: geometry={inst["geometry"]} instance={inst["id"]} dimensions={dims.tolist()} source={original:.17g} output={reconstructed:.17g} delta={reconstructed-original:.17g}')
            cache[gkey]=(parts,original,reconstructed)
        parts,original,reconstructed=cache[gkey]
        source_area+=original;output_area+=reconstructed;split+=len(parts)>1
        yaw=math.radians(float(inst.get('rotationY',0)));c,s=math.cos(yaw),math.sin(yaw)
        rot=np.array([[c,0,s],[0,1,0],[-s,0,c]])
        for index,center,arr,extent in parts:
            key=key_for(arr,mat,unique);worst=max(worst,float(max(extent)))
            if key not in assets:
                v=arr.reshape(-1,5)
                assets[key]=dict(id=key,type='triangle_mesh',vertices=v[:,:3].tolist(),uv=v[:,3:].tolist(),faces=np.arange(len(v)).reshape(-1,3).tolist(),material=mat,extent=extent.tolist(),profile='master')
            placements.append(dict(asset=key,parent=inst['id'],cell=list(index),center=(np.asarray(inst.get('position',[0,0,0]))+rot@center).tolist(),yaw=yaw,extent=extent.tolist()))
    # Keep texture paths relative to original root; acquisition scene is written there only in a staging copy.
    (out/'assets.json').write_text(json.dumps(list(assets.values()),separators=(',',':')))
    (out/'placements.json').write_text(json.dumps(placements,separators=(',',':')))
    report=dict(source_instances=len(t['instances']),split_instances=split,assets=len(assets),placements=len(placements),max_dimension=worst,max_allowed=a.max_size,source_area=source_area,output_area=output_area,unsupported=dict(skipped),master_profile='1024px / 4096 samples / 32 bounces / 1088 views',source_root=str(a.scene.parent.resolve()))
    (out/'report.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
    (out/'materials.json').write_text(json.dumps(t['materials']))
    (out/'pbr.json').write_text(json.dumps(t['pbr']))
if __name__=='__main__':main()
