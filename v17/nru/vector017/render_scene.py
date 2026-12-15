"""First real-scene NRU bridge: box charts, authored material images, explicit omissions."""
import argparse,json,math,collections,time
from pathlib import Path
from PIL import Image,ImageOps
from canonical import Atlas,Region
from clip_project import chart
from project import box_faces
from tiled import Session
from light import encode
from mesh_charts import compile_mesh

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
    learned={}
    start=time.perf_counter()
    for obj in tables['instances'].values():
        mesh=tables['geometry'][obj['geometry']];kind=mesh['type']
        counts['total '+kind]+=1
        if kind not in ('box','triangle_mesh'):counts['unsupported '+kind]+=1;continue
        dims=obj.get('size',mesh.get('size',[1,1,1]));pos=obj.get('position',[0,0,0]);theta=math.radians(float(obj.get('rotationY',0)))
        c,s=math.cos(theta),math.sin(theta)
        def world(p):
            x,y,z=p;return (pos[0]+c*x+s*z,pos[1]+y,pos[2]-s*x+c*z)
        key=obj.get('material');key=key if key in regions else '__default__'
        before=len(surfaces)
        if kind=='triangle_mesh':
            family=(obj['geometry'],tuple(dims))
            if family not in learned:
                vertices=[tuple(x*d for x,d in zip(v,dims)) for v in mesh['vertices']]
                learned[family]=compile_mesh(vertices,mesh['faces'])
            for origin,U,V,outline,normal,merged in learned[family]:
                p=view(world(origin))
                q=view(world(tuple(x+y for x,y in zip(origin,U))))
                r=view(world(tuple(x+y for x,y in zip(origin,V))))
                surf=chart(key,p,tuple(x/n for x in sub(q,p)),tuple(x/n for x in sub(r,p)),(n,n),size,float(cam.get('fovDegrees',70)),.05,len(surfaces),2,[(x*n,y*n) for x,y in outline])
                if surf:
                    lighting[len(surfaces)]=(.45+.55*abs(dot((c*normal[0]+s*normal[2],normal[1],-s*normal[0]+c*normal[2]),unit((.4,.8,-.3)))),(0,0,0))
                    surfaces.append(surf)
            if len(surfaces)>before:counts['visible triangle_mesh']+=1
            continue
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
    session=Session(atlas);start=time.perf_counter();image,stats=session.compose(size,surfaces,16,lighting);elapsed=time.perf_counter()-start
    bg=Image.new('RGBA',size,(130,165,190,255));bg.alpha_composite(image);bg.convert('RGB').save(a.out/'nru_scene.png')
    im.save(a.out/'atlas.png')
    report=dict(revision=doc['revision'],camera=cam['id'],size=size,counts=dict(counts),warnings=dict(warnings),surfaces=len(surfaces),materials=len(tiles),learned_mesh_families=len(learned),preparation_s=prep,composition_s=elapsed,**stats,limitations='Box and authored mesh planar charts; curved mesh facets remain separate; approximate material mapping and light; no spheres, native reflections, exact UV, texture repeat or reference parity.')
    (a.out/'report.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2),flush=True)
    assert surfaces and image.getbbox(), 'empty render'
if __name__=='__main__':main()
