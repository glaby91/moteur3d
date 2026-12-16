"""Offline WARP asset acquisition. Bake orthographic color/depth observations.
Only the baker reads triangles. Runtime consumes the separate instance manifest.
First reference uses authored base colors, no lighting or texture UV yet.
"""
import argparse,json,hashlib,math,time,sys
from pathlib import Path
import numpy as np
from runtime import basis
from asset import write_asset
from spatial import blocks
from materials import load_texture,sample,signature,sample_uv,box_uv,acquisition_resolution
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'ray360'))
from scene import triangles

def read_scene(path):
    doc=json.loads(path.read_text(encoding='utf-8-sig'));root=path.resolve().parent
    tables={}
    for k,field in [('geometry','meshes'),('instances','instances'),('materials','materials'),('pbr','sets'),('cameras','cameras')]:
        table={}
        for rel in dict.fromkeys(p for s in doc['sectors'] for p in s.get(k,[])):
            p=(root/rel).resolve()
            if not p.is_relative_to(root):raise ValueError('unsafe path')
            for item in json.loads(p.read_text(encoding='utf-8-sig'))[field]:table[item['id']]=item
        tables[k]=table
    return doc['revision'],tables

def bake(verts,color,n,e,a,texture=None,offset=None,radius=1.,period=1.,vector_layers=False,face_uv=None,parent_size=None,unique=False):
    rgba=np.zeros((e,a,n,n,4),np.uint8);depth=np.zeros((e,a,n,n),np.float32)
    normals=np.zeros((e,a,n,n,3),np.int8) if vector_layers else None
    for j in range(e):
        pitch=math.pi*(j/(e-1)-.5)
        for i in range(a):
            yaw=i*math.tau/a;d=(math.sin(yaw)*math.cos(pitch),math.sin(pitch),math.cos(yaw)*math.cos(pitch))
            right,up,z=basis(-np.array(d))
            projected=np.stack(((verts@right+1)*n/2,(1-verts@up)*n/2,verts@z),axis=-1)
            best=np.full((n,n),np.inf)
            for index,p in enumerate(projected):
                lo=np.maximum(0,np.floor(p[:,:2].min(axis=0)).astype(int))
                hi=np.minimum(n,np.ceil(p[:,:2].max(axis=0)).astype(int))
                if np.any(hi<=lo):continue
                x,y=np.meshgrid(np.arange(lo[0],hi[0])+.5,np.arange(lo[1],hi[1])+.5)
                u=p[1]-p[0];v=p[2]-p[0];det=u[0]*v[1]-u[1]*v[0]
                if abs(det)<1e-12:continue
                dx=x-p[0,0];dy=y-p[0,1]
                b=(dx*v[1]-dy*v[0])/det;c=(u[0]*dy-u[1]*dx)/det
                zz=p[0,2]+b*u[2]+c*v[2]
                patch=best[lo[1]:hi[1],lo[0]:hi[0]]
                hit=(b>=-1e-9)&(c>=-1e-9)&(b+c<=1+1e-9)&(zz<patch)
                patch[hit]=zz[hit]
                if (texture is not None or vector_layers) and np.any(hit):
                    tri=verts[index];normal=np.cross(tri[1]-tri[0],tri[2]-tri[0])
                    if vector_layers:
                        nn=normal/max(np.linalg.norm(normal),1e-20)
                        # Source winding is not guaranteed. Orient toward acquired observer.
                        if nn@z>0:nn=-nn
                        normals[j,i,lo[1]:hi[1],lo[0]:hi[0]][hit]=np.rint(nn*127).astype(np.int8)
                if texture is not None and np.any(hit):
                    points=(tri[0]+b[hit,None]*(tri[1]-tri[0])+c[hit,None]*(tri[2]-tri[0]))*radius+offset
                    if face_uv is not None:
                        uv=face_uv[index];coords=uv[0]+b[hit,None]*(uv[1]-uv[0])+c[hit,None]*(uv[2]-uv[0])
                        value=sample_uv(texture,coords)
                    elif parent_size is not None:
                        # The visible side determines outward orientation, not inconsistent source winding.
                        outward=normal if normal@z<=0 else -normal
                        value=sample_uv(texture,box_uv(points,outward,parent_size,unique),clamp=unique)
                    else:value=sample(texture,points,normal,period)
                    rgba[j,i,lo[1]:hi[1],lo[0]:hi[0],:3][hit]=value
            hit=np.isfinite(best)
            if texture is None:rgba[j,i][hit]=color
            else:rgba[j,i,:,:,3][hit]=color[3]
            depth[j,i][hit]=np.clip(best[hit],-1,1)
    return (rgba,depth,{'normal':normals}) if vector_layers else (rgba,depth)

def main():
    p=argparse.ArgumentParser();p.add_argument('scene',type=Path);p.add_argument('output',type=Path)
    p.add_argument('--size',type=int,default=32);p.add_argument('--elevations',type=int,default=5);p.add_argument('--azimuths',type=int,default=8)
    p.add_argument('--quality',action='store_true');p.add_argument('--vector-layers',action='store_true');p.add_argument('--texture-size',type=int,default=48);p.add_argument('--block-size',type=float,default=2.);p.add_argument('--max-assets',type=int,default=0);p.add_argument('--camera',default='v4_piscine');a=p.parse_args()
    rev,t=read_scene(a.scene);out=a.output;out.mkdir(parents=True,exist_ok=True);lib=out/'assets';lib.mkdir(exist_ok=True)
    records=[];spatial=[];families={};geometry={};skipped={};start=time.perf_counter();expanded=[];split_parents=0;textures={};textured_instances=0;missing_textures=set()
    for original in t['instances'].values():
        mesh=t['geometry'][original['geometry']];dims=np.asarray(original.get('size',mesh.get('size',[1,1,1])),dtype=float)
        # Only thin architectural boxes; compact objects remain intact.
        if mesh['type']=='box' and np.all(dims>0) and max(dims)>a.block_size and min(dims)<=.5 and max(dims)/min(dims)>=4:
            split_parents+=1;yaw=math.radians(float(original.get('rotationY',0)));c,s=math.cos(yaw),math.sin(yaw)
            for offset,step in blocks(dims,a.block_size):
                x,y,z=offset;pos=np.asarray(original.get('position',[0,0,0]))+np.array([c*x+s*z,y,-s*x+c*z])
                expanded.append(dict(original,size=step.tolist(),position=pos.tolist(),nru_parent_offset=offset.tolist(),nru_parent_size=dims.tolist()))
        else:expanded.append(original)
    for obj in expanded:
        mesh=t['geometry'][obj['geometry']];kind=mesh['type']
        if kind not in ('box','uv_sphere','triangle_mesh'):
            skipped[kind]=skipped.get(kind,0)+1;continue
        dims=np.asarray(obj.get('size',mesh.get('size',[1,1,1])),dtype=float)
        if np.any(dims<=0):skipped['invalid size']=skipped.get('invalid size',0)+1;continue
        gkey=(obj['geometry'],tuple(dims))
        if gkey not in geometry:
            # Box source vertices are already sized by its mesh descriptor.
            if kind=='box':
                src=dict(mesh,size=dims.tolist());v=np.asarray(list(triangles(src)),dtype=float)
            else:v=np.asarray(list(triangles(mesh)),dtype=float)*dims
            if not v.size:skipped['empty mesh']=skipped.get('empty mesh',0)+1;continue
            center=(v.min(axis=(0,1))+v.max(axis=(0,1)))/2
            radius=float(np.linalg.norm(v-center,axis=2).max())
            if radius<=1e-12:skipped['degenerate']=skipped.get('degenerate',0)+1;continue
            normalized=np.ascontiguousarray((v-center)/radius,dtype='<f8')
            geometry[gkey]=(normalized,center,radius,(v.max(axis=(0,1))-v.min(axis=(0,1)))/2)
        normalized,center,radius,half=geometry[gkey]
        mat=t['materials'].get(obj.get('material'),{})
        linear=np.clip(np.array(mat.get('baseColor',[.6,.6,.6])[:3],dtype=float),0,1)
        rgb=np.rint(np.where(linear<=.0031308,12.92*linear,1.055*linear**(1/2.4)-.055)*255).astype(int)
        alpha=round(255*(1-np.clip(float(mat.get('transmission',0) or 0),0,1)))
        color=(*rgb.tolist(),alpha)
        texid=mat.get('textureSet');desc=t['pbr'].get(texid,{})
        if texid not in textures:textures[texid]=load_texture(a.scene.resolve().parent,desc)
        texture=textures[texid]
        if desc.get('imageFile') and texture is None:missing_textures.add(str(texid))
        if texture is not None:textured_instances+=1
        texoffset=center+np.asarray(obj.get('nru_parent_offset',[0,0,0]))
        period=1.
        unique=str(obj.get('material','')) in ('cse_energetik_fresco','cse_personnage_facade') or str(mat.get('name','')) in ('cse_energetik_fresco','cse_personnage_facade')
        parent_size=np.asarray(obj.get('nru_parent_size',dims),dtype='<f8') if kind=='box' and texture is not None else None
        face_uv=None
        if kind=='triangle_mesh' and texture is not None and mesh.get('uv'):
            uv=np.asarray(mesh['uv'],dtype='<f8')
            if uv.shape!=(len(mesh['vertices']),2) or not np.isfinite(uv).all():raise ValueError('invalid authored UV')
            face_uv=np.ascontiguousarray(uv[np.asarray(mesh['faces'],dtype=int)])
        resolution=acquisition_resolution(a.size,texture is not None,a.texture_size,dims,unique and texture is not None,len(normalized),a.quality)
        mapping=(face_uv.tobytes() if face_uv is not None else b'')+(parent_size.tobytes()+np.asarray(texoffset,dtype='<f8').tobytes() if parent_size is not None else b'')
        key=hashlib.sha256(normalized.tobytes()+bytes(color)+str((resolution,a.elevations,a.azimuths,a.vector_layers,'texture-v4',unique)).encode()+signature(texture,texoffset,radius,period)+mapping).hexdigest()
        if key not in families:
            if a.max_assets and len(families)>=a.max_assets:skipped['asset limit']=skipped.get('asset limit',0)+1;continue
            families[key]=dict(triangles=normalized,color=color,texture=texture,offset=texoffset,radius=radius,period=period,resolution=resolution,face_uv=face_uv,parent_size=parent_size,unique=unique)
        yaw=math.radians(float(obj.get('rotationY',0)));c,s=math.cos(yaw),math.sin(yaw)
        offset=np.array([c*center[0]+s*center[2],center[1],-s*center[0]+c*center[2]])
        records.append(dict(asset=key,center=(np.asarray(obj.get('position',[0,0,0]))+offset).tolist(),radius=radius,yaw=yaw,box_half=half.tolist() if kind=='box' else None))
        spatial.append(dict(center=records[-1]['center'],half_extent=half.tolist(),yaw=yaw,solid=bool(obj['collidable']) if isinstance(obj.get('collidable'),bool) else bool(kind=='box' and min(dims)<=.5 and max(dims)/min(dims)>=4),collision_source='authored' if isinstance(obj.get('collidable'),bool) else 'inferred_architectural_proxy',transmission=float(1-alpha/255)))
    print('Acquisition families',len(families),'instances',len(records),flush=True)
    for i,(key,fam) in enumerate(families.items()):
        target=lib/(key+'.nru')
        if not target.exists():
            data=bake(fam['triangles'],fam['color'],fam['resolution'],a.elevations,a.azimuths,fam['texture'],fam['offset'],fam['radius'],fam['period'],a.vector_layers,fam['face_uv'],fam['parent_size'],fam['unique'])
            write_asset(target,data[0],data[1],data[2] if a.vector_layers else None)
        if i%100==0:print('Baked',i+1,len(families),flush=True)
    manifest=dict(revision=rev,instances=records,spatial=spatial,split_parents=split_parents,expanded_instances=len(expanded),cameras=t['cameras'],source_instances=len(t['instances']),unique_assets=len(families),skipped=skipped,acquisition_seconds=time.perf_counter()-start,vector_layers=a.vector_layers,textured_instances=textured_instances,missing_textures=sorted(missing_textures),quality=a.quality,resolution_histogram={str(n):sum(f['resolution']==n for f in families.values()) for n in sorted({f['resolution'] for f in families.values()})},authored_uv_assets=sum(f['face_uv'] is not None for f in families.values()),box_uv_assets=sum(f['parent_size'] is not None for f in families.values()),unique_art_assets=sum(f['unique'] and f['texture'] is not None for f in families.values()),scope='authored mesh UV and WARP box UV for image textures; dominant-axis fallback for other shapes; unlit; first-hit transparency approximation')
    (out/'scene.json').write_text(json.dumps(manifest),encoding='utf-8')
    print({k:v for k,v in manifest.items() if k not in ('instances','cameras','spatial')},flush=True)
if __name__=='__main__':main()
