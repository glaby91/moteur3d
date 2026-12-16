"""Offline Cycles pattern acquisition for a selected WARP instance.
Native floating-point multilayer EXR masters; no geometry needed by playback.
Run inside Blender: blender -b --python-exit-code 1 --python raylearn020.py -- ...
"""
import argparse,hashlib,json,math,sys,time
from pathlib import Path
import bpy
import numpy as np
from mathutils import Vector,Matrix
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'ray360'))
from scene import triangles

def read_scene(path):
    doc=json.loads(path.read_text(encoding='utf-8-sig'));root=path.parent.resolve();tables={}
    for k,field in [('geometry','meshes'),('instances','instances'),('materials','materials'),('pbr','sets')]:
        table={}
        for rel in dict.fromkeys(p for s in doc['sectors'] for p in s.get(k,[])):
            p=(root/rel).resolve()
            if not p.is_relative_to(root):raise ValueError('unsafe path')
            for item in json.loads(p.read_text(encoding='utf-8-sig'))[field]:table[item['id']]=item
        tables[k]=table
    return tables

def basis(d):
    z=Vector(d).normalized();up=Vector((0,1,0))
    if abs(z.dot(up))>.999:up=Vector((0,0,1))
    x=up.cross(z).normalized();return x,z.cross(x),z

def configure_passes(layer):
    required=('combined','z','normal','diffuse_color','diffuse_direct','diffuse_indirect','glossy_color','glossy_direct','glossy_indirect','transmission_color','transmission_direct','transmission_indirect','emit','environment','ambient_occlusion')
    enabled={};missing=[]
    for name in required:
        options=['use_pass_'+name]
        if name=='ambient_occlusion':options.append('use_pass_ao')
        found=False
        for owner in (layer,getattr(layer,'cycles',None)):
            for prop in options:
                if owner is not None and hasattr(owner,prop):
                    setattr(owner,prop,True)
                    enabled[name]=prop;found=True;break
            if found:break
        if not found:missing.append(name)
    if missing:raise RuntimeError('Required optical passes unavailable: '+str(missing))
    print('RAYLEARN_PASS_API',json.dumps(enabled),flush=True)
    return enabled

def material(spec,desc,root):
    m=bpy.data.materials.new('RayLearn material');m.use_nodes=True
    nodes=m.node_tree.nodes;links=m.node_tree.links;b=nodes.get('Principled BSDF')
    b.inputs['Base Color'].default_value=(*spec.get('baseColor',[.6,.6,.6])[:3],1.)
    for source,dest,default in [('roughness','Roughness',.5),('metallic','Metallic',0.),('transmission','Transmission Weight',0.),('ior','IOR',1.5)]:
        socket=b.inputs.get(dest)
        if socket is None and source=='transmission':socket=b.inputs.get('Transmission')
        if socket is None:raise RuntimeError('Missing Principled socket '+dest)
        socket.default_value=float(spec.get(source,default))
    for field,dest,noncolor in [('imageFile','Base Color',False),('roughnessFile','Roughness',True),('normalFile','Normal',True)]:
        if not desc.get(field):continue
        p=(root/desc[field]).resolve()
        if not p.is_relative_to(root) or not p.is_file():raise ValueError('missing/unsafe texture '+str(p))
        tex=nodes.new('ShaderNodeTexImage');tex.image=bpy.data.images.load(str(p),check_existing=False)
        if noncolor:tex.image.colorspace_settings.name='Non-Color'
        if dest=='Normal':
            normal=nodes.new('ShaderNodeNormalMap');links.new(tex.outputs['Color'],normal.inputs['Color']);links.new(normal.outputs['Normal'],b.inputs[dest])
        else:links.new(tex.outputs['Color'],b.inputs[dest])
    return m

def main():
    p=argparse.ArgumentParser();p.add_argument('--scene',type=Path);p.add_argument('--instance');p.add_argument('--catalogue',type=Path);p.add_argument('--asset');p.add_argument('--texture-root',type=Path);p.add_argument('--out',type=Path,required=True)
    p.add_argument('--profile',choices=['smoke','ultimate','master'],default='master')
    p.add_argument('--device',choices=['CPU','GPU'],default='CPU');p.add_argument('--environment',type=Path)
    p.add_argument('--view-range',help='half-open angular index range START:STOP');p.add_argument('--max-views',type=int,default=0);p.add_argument('--size',type=int);p.add_argument('--samples',type=int)
    args=p.parse_args(sys.argv[sys.argv.index('--')+1:]);out=args.out.resolve();out.mkdir(parents=True,exist_ok=True)
    if any(out.glob('*.exr')) or (out/'manifest.json').exists():raise FileExistsError('Refusing to overwrite immutable acquisition; choose a fresh output directory')
    if args.catalogue and not args.asset: p.error('--catalogue requires --asset')
    if args.scene and not args.instance: p.error('--scene requires --instance')
    if args.catalogue and args.scene:p.error('choose one acquisition source')
    n,e,a,samples,bounces={'smoke':(64,3,8,16,8),'ultimate':(512,9,32,1024,24),'master':(1024,17,64,4096,32)}[args.profile]
    n=args.size or n;samples=args.samples or samples
    if n<16 or samples<1:raise ValueError('invalid acquisition')
    bpy.ops.wm.read_factory_settings(use_empty=True);sc=bpy.context.scene
    sc.render.engine='CYCLES';sc.cycles.device=args.device
    if args.device=='GPU':
        prefs=bpy.context.preferences.addons['cycles'].preferences
        selected=False
        for backend in ('OPTIX','CUDA','HIP','ONEAPI','METAL'):
            try:
                prefs.compute_device_type=backend;prefs.refresh_devices()
                devices=[d for d in prefs.devices if d.type==backend]
                if devices:
                    for d in prefs.devices:d.use=d.type==backend
                    selected=True;break
            except (TypeError,RuntimeError,ValueError):continue
        if not selected:raise RuntimeError('GPU requested but no compatible Cycles device found')
    sc.cycles.samples=samples;sc.cycles.use_adaptive_sampling=True;sc.cycles.adaptive_threshold=.002 if args.profile!='smoke' else .05
    sc.cycles.adaptive_min_samples=min(samples,256);sc.cycles.use_denoising=False
    sc.cycles.max_bounces=bounces;sc.cycles.diffuse_bounces=bounces;sc.cycles.glossy_bounces=bounces
    sc.cycles.transmission_bounces=bounces;sc.cycles.transparent_max_bounces=bounces
    sc.cycles.volume_bounces=min(bounces,16);sc.cycles.sample_clamp_direct=0.;sc.cycles.sample_clamp_indirect=0.
    sc.render.resolution_x=n;sc.render.resolution_y=n;sc.render.resolution_percentage=100
    sc.render.film_transparent=True
    fmt=sc.render.image_settings
    if hasattr(fmt,'media_type'):fmt.media_type='MULTI_LAYER_IMAGE'
    fmt.file_format='OPEN_EXR_MULTILAYER'
    sc.render.image_settings.color_depth='32';sc.render.image_settings.exr_codec='ZIP'
    sc.view_settings.view_transform='Standard'
    layer=bpy.context.view_layer
    enabled_passes=configure_passes(layer)
    if args.catalogue:
        cat=args.catalogue.resolve();assets=json.loads((cat/'assets.json').read_text());item=next(x for x in assets if x['id']==args.asset)
        spec=json.loads((cat/'materials.json').read_text())[item['material']];desc=json.loads((cat/'pbr.json').read_text()).get(spec.get('textureSet'),{})
        root=args.texture_root.resolve() if args.texture_root else Path(json.loads((cat/'report.json').read_text())['source_root'])
        v=np.asarray(item['vertices'],float);center=np.zeros(3);radius=float(np.linalg.norm(v,axis=1).max())
        if radius<=0:raise ValueError('degenerate asset')
        m=bpy.data.meshes.new('partition');m.from_pydata(v.tolist(),[],item['faces']);m.update()
        obj=bpy.data.objects.new('partition',m);sc.collection.objects.link(obj)
        uv=m.uv_layers.new(name='Preserved source UV')
        for loop in m.loops:uv.data[loop.index].uv=item['uv'][loop.vertex_index]
        obj.data.materials.append(material(spec,desc,root))
    elif args.scene:
        tables=read_scene(args.scene);inst=tables['instances'][args.instance];mesh=tables['geometry'][inst['geometry']]
        spec=tables['materials'][inst['material']];desc=tables['pbr'].get(spec.get('textureSet'),{})
        dims=np.asarray(inst.get('size',mesh.get('size',[1,1,1])),float)
        v=np.asarray(list(triangles(dict(mesh,size=dims.tolist()) if mesh['type']=='box' else mesh)),float)
        if mesh['type']!='box':v*=dims
        center=(v.min(axis=(0,1))+v.max(axis=(0,1)))/2;radius=float(np.linalg.norm(v-center,axis=2).max())
        if radius<=0:raise ValueError('degenerate asset')
        m=bpy.data.meshes.new('source');m.from_pydata((v-center).reshape(-1,3).tolist(),[],[(i,i+1,i+2) for i in range(0,v.size//3,3)]);m.update()
        obj=bpy.data.objects.new('source',m);sc.collection.objects.link(obj)
        if mesh['type']=='triangle_mesh' and mesh.get('uv'):
            uv=np.asarray(mesh['uv'])[np.asarray(mesh['faces'],int)].reshape(-1,2)
            uv_layer=m.uv_layers.new(name='Source UV')
            for loop in m.loops:uv_layer.data[loop.index].uv=uv[loop.vertex_index]
        elif mesh['type']=='box':
            uv_layer=m.uv_layers.new(name='WARP face UV')
            unique=inst['material'] in ('cse_energetik_fresco','cse_personnage_facade')
            for poly in m.polygons:
                pts=v[poly.index];axis=int(np.argmax(np.abs(poly.normal)));sign=1 if pts[:,axis].mean()>=0 else -1
                for li in poly.loop_indices:
                    x,y,z=v.reshape(-1,3)[m.loops[li].vertex_index]
                    if axis==2:u,vl,su,sv=sign*x+dims[0]/2,y+dims[1]/2,dims[0],dims[1]
                    elif axis==0:u,vl,su,sv=-sign*z+dims[2]/2,y+dims[1]/2,dims[2],dims[1]
                    else:u,vl,su,sv=x+dims[0]/2,-sign*z+dims[2]/2,dims[0],dims[2]
                    uv_layer.data[li].uv=(u/su,vl/sv) if unique else (u*.5,vl*.5)
        obj.data.materials.append(material(spec,desc,args.scene.parent.resolve()))
    else:
        bpy.ops.mesh.primitive_uv_sphere_add(segments=128,ring_count=64,radius=1)
        obj=bpy.context.object;radius=1.;center=np.zeros(3)
        obj.data.materials.append(material({'baseColor':[.58,.22,.07],'metallic':.8,'roughness':.16},{},Path('.')))
        for poly in obj.data.polygons:poly.use_smooth=True
    world=bpy.data.worlds.new('RayLearn environment');sc.world=world;world.use_nodes=True
    nodes=world.node_tree.nodes;links=world.node_tree.links;bg=nodes.get('Background')
    if args.environment:
        env=nodes.new('ShaderNodeTexEnvironment');env.image=bpy.data.images.load(str(args.environment.resolve()));links.new(env.outputs['Color'],bg.inputs['Color'])
    else:
        bg.inputs['Color'].default_value=(.35,.48,.68,1.);bg.inputs['Strength'].default_value=.7
        for direction,power,size in [((3,4,-3),1800,3),((-3,2,2),900,2)]:
            data=bpy.data.lights.new('studio softbox','AREA');data.energy=power*radius*radius;data.shape='DISK';data.size=size*radius
            light=bpy.data.objects.new('studio softbox',data);sc.collection.objects.link(light);light.location=Vector(direction)*radius
            light.rotation_euler=(-light.location).to_track_quat('-Z','Y').to_euler()
    data=bpy.data.cameras.new('Angular capture');cam=bpy.data.objects.new('Angular capture',data);sc.collection.objects.link(cam);sc.camera=cam
    data.type='ORTHO';data.ortho_scale=2*radius;data.clip_start=max(radius*.001,1e-6);data.clip_end=8*radius
    meta=dict(acquisition_revision='raylearn020-v2',asset=args.asset,profile=args.profile,resolution=n,elevations=e,azimuths=a,samples=samples,max_bounces=bounces,radius=radius,center=center.tolist(),camera_distance=3*radius,device=args.device,blender=bpy.app.version_string,passes=enabled_passes,views=[],scope='isolated asset, studio or supplied HDRI; not scene-context reflections; linear EXR master; no runtime rays')
    if args.catalogue:
        meta['asset_spec_sha256']=hashlib.sha256(json.dumps(dict(item=item,material=spec,pbr=desc),sort_keys=True,separators=(',',':')).encode()).hexdigest()
    start=time.perf_counter()
    angles=[(j,i) for j in range(e) for i in range(a)]
    if args.view_range:
        if args.max_views:raise ValueError('choose view-range or max-views')
        first,last=map(int,args.view_range.split(':'))
        if not 0<=first<last<=len(angles):raise ValueError('invalid view range')
        angles=angles[first:last]
    if args.max_views:
        if args.max_views<0:raise ValueError('negative view limit')
        # Sample across elevations and azimuths, not just the first pole.
        angles=[angles[k] for k in np.linspace(0,len(angles)-1,min(args.max_views,len(angles)),dtype=int)]
    for j,i in angles:
            pitch=math.pi*(j/(e-1)-.5);yaw=i*math.tau/a
            d=Vector((math.sin(yaw)*math.cos(pitch),math.sin(pitch),math.cos(yaw)*math.cos(pitch)))
            # Blender camera basis must be right-handed; NRU's legacy screen X is opposite.
            # Capture physical camera then mark horizontal conversion for the packer.
            x,y,z=basis(-d);cam.location=d*(3*radius)
            cam.rotation_euler=Matrix((tuple(-x),tuple(y),tuple(-z))).transposed().to_euler()
            file=f'{j:02d}-{i:03d}.exr';sc.render.filepath=str(out/file)
            sc.cycles.seed=2020+j*a+i;bpy.ops.render.render(write_still=True)
            target=out/file
            if not target.is_file() or target.stat().st_size<100:raise RuntimeError('Missing render '+file)
            with target.open('rb') as f:
                if f.read(4)!=bytes.fromhex('762f3101'):raise RuntimeError('Invalid EXR '+file)
            with target.open('rb') as f:digest=hashlib.file_digest(f,'sha256').hexdigest()
            meta['views'].append(dict(elevation=j,azimuth=i,file=file,flip_x=True,sha256=digest,bytes=target.stat().st_size))
            (out/'manifest.json').write_text(json.dumps(meta,indent=2))
    meta['seconds']=time.perf_counter()-start;(out/'manifest.json').write_text(json.dumps(meta,indent=2))
    print('RAYLEARN020',len(meta['views']),'views',meta['seconds'],'seconds',flush=True)
if __name__=='__main__':main()
