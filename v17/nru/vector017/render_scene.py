"""First real-scene NRU bridge: box charts, authored material images, explicit omissions."""
import argparse,json,math,collections,time,hashlib,gzip
from pathlib import Path
from PIL import Image,ImageOps
from canonical import Atlas,Region
from clip_project import chart
from project import box_faces
from tiled import Session
from light import encode
from mesh_charts import compile_mesh
from sphere_charts import sphere_charts

def read(root,rel):
    p=(root/rel).resolve()
    if not p.is_relative_to(root):raise ValueError('unsafe path')
    return json.loads(p.read_text(encoding='utf-8-sig'))

def unit(v):
    n=math.sqrt(sum(x*x for x in v))
    if n<1e-12:raise ValueError('zero vector')
    return tuple(x/n for x in v)
def cross(a,b):return (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])
def sub(a,b):return tuple(x-y for x,y in zip(a,b))
def dot(a,b):return sum(x*y for x,y in zip(a,b))

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('scene',type=Path);parser.add_argument('out',type=Path)
    parser.add_argument('--width',type=int,default=640)
    parser.add_argument('--camera')
    parser.add_argument('--dictionary',type=Path)
    parser.add_argument('--learn-only',action='store_true')
    parser.add_argument('--no-cull',action='store_true')
    parser.add_argument('--repeat',type=int,default=1)
    parser.add_argument('--baseline-compositor',action='store_true')

    a=parser.parse_args();a.out.mkdir(parents=True,exist_ok=True)
    root=a.scene.resolve().parent;doc=read(root,a.scene.name)
    tables={k:{} for k in ('geometry','instances','materials','pbr','cameras')}
    for sector in doc['sectors']:
        for k,field in (('geometry','meshes'),('instances','instances'),('materials','materials'),('pbr','sets'),('cameras','cameras')):
            for rel in sector.get(k,[]):
                for item in read(root,rel).get(field,[]):tables[k][item['id']]=item
    cameras=tables['cameras'];print('Cameras:',list(cameras),flush=True)
    if a.camera:cam=cameras[a.camera]
    else:
        choices=[k for k in cameras if 'pool' in k.lower() or 'piscine' in k.lower()]
        cam=cameras[choices[0] if choices else next(iter(cameras))]
    eye=cam['position'];forward=unit(sub(cam['target'],eye));right=unit(cross((0,1,0),forward));up=cross(forward,right)
    def view(p):
        q=sub(p,eye);return (dot(q,right),dot(q,up),dot(q,forward))
    size=(a.width,round(a.width*9/16));n=128
    materials=tables['materials'];tiles={};warnings=collections.Counter()
    for key,mat in materials.items():
        rgb=tuple(encode(float(x)) for x in mat.get('baseColor',[.6,.6,.6])[:3])
        alpha=round(255*(1-max(0,min(1,float(mat.get('transmission',0) or 0)))))
        tex=tables['pbr'].get(mat.get('textureSet'),{});rel=tex.get('imageFile')
        if rel:
            p=(root/rel).resolve()
            if not p.is_relative_to(root):raise ValueError('unsafe texture')
            if p.is_file():
                with Image.open(p) as src:tile=src.convert('RGBA').resize((n,n),Image.Resampling.LANCZOS)
                tile.putalpha(alpha)
            else:
                warnings['missing texture']+=1;tile=Image.new('RGBA',(n,n),rgb+(alpha,))
        else:tile=Image.new('RGBA',(n,n),rgb+(alpha,))
        tiles[key]=tile
    tiles['__default__']=Image.new('RGBA',(n,n),(180,180,180,255))
    cols=16;im=Image.new('RGBA',(cols*n,math.ceil(len(tiles)/cols)*n));regions={}
    for i,(k,tile) in enumerate(tiles.items()):
        x,y=(i%cols)*n,(i//cols)*n;im.paste(tile,(x,y));regions[k]=Region((x,y,x+n,y+n))
    atlas=Atlas(im,regions);surfaces=[];lighting={};counts=collections.Counter()
    # Persist only JSON descriptors, never executable pickle. Exact source and compiler hashes.
    signature=hashlib.sha256(json.dumps([tables['geometry'],[(o['geometry'],o.get('size')) for o in tables['instances'].values()]],sort_keys=True).encode()+Path(__file__).with_name('mesh_charts.py').read_bytes()+Path(__file__).with_name('sphere_charts.py').read_bytes()).hexdigest()
    def family_key(obj,mesh):
        return json.dumps([obj['geometry'],obj.get('size',mesh.get('size',[1,1,1]))],separators=(',',':'))
    learned={};bounds={};learn_start=time.perf_counter()
    if a.dictionary and a.dictionary.exists():
        with gzip.open(a.dictionary,'rt') as f: stored=json.load(f)
        if stored['signature']!=signature:raise ValueError('stale dictionary')
        learned=stored['families'];bounds=stored.get('bounds',{})
    else:
        for obj in tables['instances'].values():
            mesh=tables['geometry'][obj['geometry']]
            if mesh['type'] not in ('triangle_mesh','uv_sphere'):continue
            family=family_key(obj,mesh)
            if family in learned:continue
            dims=obj.get('size',mesh.get('size',[1,1,1]))
            learned[family]=(sphere_charts(dims,int(mesh.get('segments',24)),int(mesh.get('rings',12))) if mesh['type']=='uv_sphere' else compile_mesh([tuple(x*d for x,d in zip(v,dims)) for v in mesh['vertices']],mesh['faces']))
        for key,charts in learned.items():
            points=[tuple(o[i]+u[i]*x+v[i]*y for i in range(3)) for o,u,v,outline,normal,merged in charts for x,y in outline]
            if points:bounds[key]=tuple((min(p[i] for p in points),max(p[i] for p in points)) for i in range(3))
        if a.dictionary:
            a.dictionary.parent.mkdir(parents=True,exist_ok=True)
            tmp=a.dictionary.with_suffix('.tmp')
            with gzip.open(tmp,'wt',compresslevel=3) as f:json.dump(dict(signature=signature,families=learned,bounds=bounds),f,separators=(',',':'))
            tmp.replace(a.dictionary)
    learn_seconds=time.perf_counter()-learn_start
    print('Dictionary families',len(learned),'seconds',learn_seconds,flush=True)
    if a.learn_only:return
    if not bounds:
        for key,charts in learned.items():
            points=[tuple(o[i]+u[i]*x+v[i]*y for i in range(3)) for o,u,v,outline,normal,merged in charts for x,y in outline]
            if points:bounds[key]=tuple((min(p[i] for p in points),max(p[i] for p in points)) for i in range(3))
    hfov=float(cam.get('fovDegrees',70));tx=math.tan(math.radians(hfov)/2);ty=tx*size[1]/size[0]
    def outside(points):
        if a.no_cull:return False
        return any(all(v< -1e-8 for v in vals) for vals in ([z-.05 for x,y,z in points],[z*tx+x for x,y,z in points],[z*tx-x for x,y,z in points],[z*ty+y for x,y,z in points],[z*ty-y for x,y,z in points]))
    start=time.perf_counter()
    for obj in tables['instances'].values():
        mesh=tables['geometry'][obj['geometry']];kind=mesh['type']
        counts['total '+kind]+=1
        if kind not in ('box','triangle_mesh','uv_sphere'):counts['unsupported '+kind]+=1;continue
        dims=obj.get('size',mesh.get('size',[1,1,1]));pos=obj.get('position',[0,0,0]);theta=math.radians(float(obj.get('rotationY',0)))
        c,s=math.cos(theta),math.sin(theta)
        def world(p):
            x,y,z=p;return (pos[0]+c*x+s*z,pos[1]+y,pos[2]-s*x+c*z)
        key=obj.get('material');key=key if key in regions else '__default__'
        before=len(surfaces)
        if kind in ('triangle_mesh','uv_sphere'):
            family=family_key(obj,mesh)
            if family in bounds:
                X,Y,Z=bounds[family]
                if outside([view(world((x,y,z))) for x in X for y in Y for z in Z]):
                    counts['culled '+kind]+=1;continue
            for origin,U,V,outline,normal,merged in learned[family]:
                p=view(world(origin))
                q=view(world(tuple(x+y for x,y in zip(origin,U))))
                r=view(world(tuple(x+y for x,y in zip(origin,V))))
                if outside([tuple(p[i]+x*(q[i]-p[i])+y*(r[i]-p[i]) for i in range(3)) for x,y in outline]):
                    counts['culled charts']+=1;continue
                surf=chart(key,p,tuple(x/n for x in sub(q,p)),tuple(x/n for x in sub(r,p)),(n,n),size,float(cam.get('fovDegrees',70)),.05,len(surfaces),2,[(x*n,y*n) for x,y in outline])
                if surf:
                    lighting[len(surfaces)]=(.45+.55*abs(dot((c*normal[0]+s*normal[2],normal[1],-s*normal[0]+c*normal[2]),unit((.4,.8,-.3)))),(0,0,0))
                    surfaces.append(surf)
            if len(surfaces)>before:counts['visible '+kind]+=1
            continue
        if outside([view(world((x*dims[0]/2,y*dims[1]/2,z*dims[2]/2))) for x in (-1,1) for y in (-1,1) for z in (-1,1)]):
            counts['culled box']+=1;continue
        for axis,sign,face in box_faces(dims):
            # For opaque closed boxes only, discard back-facing planes.
            normal=[0.,0.,0.];normal[axis]=sign
            normal=(c*normal[0]+s*normal[2],normal[1],-s*normal[0]+c*normal[2])
            if tiles[key].getextrema()[3]==(255,255) and dot(normal,sub(eye,world(face[0])))<=0:continue
            p,q,_,r=map(lambda x:view(world(x)),face)
            U=tuple(v/n for v in sub(q,p));V=tuple(v/n for v in sub(r,p))
            surf=chart(key,p,U,V,(n,n),size,float(cam.get('fovDegrees',70)),.05,len(surfaces),2)
            if surf:
                lighting[len(surfaces)]=(.45+.55*max(0,dot(normal,unit((.4,.8,-.3)))),(0,0,0))
                surfaces.append(surf)
        if len(surfaces)>before:counts['visible box']+=1
    prep=time.perf_counter()-start
    session=Session(atlas);start=time.perf_counter();image,stats=session.compose(size,surfaces,16,lighting,optimized=not a.baseline_compositor);elapsed=time.perf_counter()-start
    repeat_times=[];repeat_hits=[]
    for _ in range(max(0,a.repeat-1)):
        start=time.perf_counter();repeat,repeat_stats=session.compose(size,surfaces,16,lighting);repeat_times.append(time.perf_counter()-start)
        repeat_hits.append(repeat_stats['cache_hits'])
        assert image.tobytes()==repeat.tobytes(), 'repeat image mismatch'
    bg=Image.new('RGBA',size,(130,165,190,255));bg.alpha_composite(image);bg.convert('RGB').save(a.out/'nru_scene.png')
    im.save(a.out/'atlas.png')
    report=dict(revision=doc['revision'],camera=cam['id'],size=size,counts=dict(counts),warnings=dict(warnings),surfaces=len(surfaces),materials=len(tiles),learned_mesh_families=len(learned),dictionary_s=learn_seconds,preparation_s=prep,composition_s=elapsed,repeat_composition_s=repeat_times,repeat_cache_hits=repeat_hits,**stats,limitations='Box and authored mesh planar charts; curved mesh facets remain separate; approximate material mapping and light; spheres use planar approximation; no native reflections, exact UV, texture repeat or reference parity.')
    (a.out/'report.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2),flush=True)
    assert surfaces and image.getbbox(), 'empty render'
if __name__=='__main__':main()
