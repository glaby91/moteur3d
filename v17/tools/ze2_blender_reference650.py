"""Independent Blender reference of the authored V17.650 geometry.
No WARP traversal or reflection code. Materials are base-color approximations."""
import bpy, math, json, sys, collections
from pathlib import Path
from mathutils import Vector, Matrix
root=Path(sys.argv[sys.argv.index('--')+1]).resolve()
out=Path(sys.argv[sys.argv.index('--')+2]).resolve();out.mkdir(parents=True,exist_ok=True)
def read(p): return json.loads((root/p).read_text(encoding='utf-8-sig'))
doc=read('scene.json')
def rows(k,n):
    for p in dict.fromkeys(p for s in doc['sectors'] for p in s.get(k,[])):
        yield from read(p)[n]
meshes={m['id']:m for m in rows('geometry','meshes')}
instances=list(rows('instances','instances'))
mats={m['id']:m for m in rows('materials','materials')}
bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
sc=bpy.context.scene
materials={}
for k,m in mats.items():
    mat=bpy.data.materials.new(k);mat.use_nodes=True
    p=mat.node_tree.nodes.get('Principled BSDF')
    p.inputs['Base Color'].default_value=(*m.get('baseColor',[.7,.7,.7]),1)
    p.inputs['Metallic'].default_value=m.get('metallic',0)
    p.inputs['Roughness'].default_value=m.get('roughness',.72)
    p.inputs['IOR'].default_value=m.get('ior',1.5)
    p.inputs.get('Transmission Weight',p.inputs.get('Transmission')).default_value=m.get('transmission',0)
    materials[k]=mat
def geometry(m):
    typ=m['type']
    if typ=='triangle_mesh': return m['vertices'],m['faces']
    if typ=='box':
        v=[(a,b,c) for a in (-.5,.5) for b in (-.5,.5) for c in (-.5,.5)]
        f=[]
        for a,b,c,d in [(0,1,3,2),(4,6,7,5),(0,4,5,1),(2,3,7,6),(0,2,6,4),(1,5,7,3)]:f.extend([(a,b,c),(a,c,d)])
        return v,f
    if typ not in ('uv_sphere','foliage_canopy'):raise ValueError(typ)
    canopy=typ=='foliage_canopy';S,R=(18,9) if canopy else (12,8)
    v=[];f=[]
    for i in range(R+1):
        a=i*math.pi/R
        for j in range(S):
            b=j*math.tau/S
            r=1+.075*math.sin(5*b+2*a)+.055*math.cos(9*b-3*a)+.04*math.sin(7*b+4*a) if canopy else 1
            v.append((.5*r*math.sin(a)*math.cos(b),.5*math.cos(a),.5*r*math.sin(a)*math.sin(b)))
    for i in range(R):
        for j in range(S):
            a=i*S+j;b=(i+1)*S+j;c=(i+1)*S+(j+1)%S;d=i*S+(j+1)%S
            if i:f.append((a,d,b))
            if i<R-1:f.append((b,d,c))
    return v,f
cache={}; counts=collections.Counter()
for inst in instances:
    gid=inst['geometry'];mid=inst['material'];key=(gid,mid)
    if key not in cache:
        v,f=geometry(meshes[gid])
        mesh=bpy.data.meshes.new(gid);mesh.from_pydata(v,[],f);mesh.update()
        mesh.materials.append(materials[mid]);cache[key]=mesh
    mesh=cache[key];obj=bpy.data.objects.new(inst['id'],mesh);sc.collection.objects.link(obj)
    obj.location=inst.get('position',[0,0,0]);obj.scale=inst.get('size',[1,1,1])
    if meshes[gid]['type'] in ('box','triangle_mesh'):obj.rotation_euler.y=math.radians(inst.get('rotationY',0))
    obj['material_id']=mid;counts[meshes[gid]['type']]+=1
eye=Vector((44.055,4.7,8.133));yaw,pitch=map(math.radians,(180.3,.9))
forward=Vector((math.sin(yaw)*math.cos(pitch),math.sin(pitch),-math.cos(yaw)*math.cos(pitch))).normalized()
right=forward.cross(Vector((0,1,0))).normalized();up=right.cross(forward).normalized()
cd=bpy.data.cameras.new('HUD exact rounded pose');cam=bpy.data.objects.new('Camera',cd);sc.collection.objects.link(cam);sc.camera=cam
cam.location=eye;cam.rotation_euler=Matrix((right,up,-forward)).transposed().to_euler()
cd.sensor_fit='HORIZONTAL';cd.lens_unit='FOV';cd.angle=math.radians(61)
sc.render.resolution_x=1000;sc.render.resolution_y=680;sc.render.resolution_percentage=100
sc.world=bpy.data.worlds.new('Approximate sky');sc.world.use_nodes=True
sc.world.node_tree.nodes['Background'].inputs[0].default_value=(.35,.55,.8,1)
sc.world.node_tree.nodes['Background'].inputs[1].default_value=.8
sun=bpy.data.lights.new('Approximate daylight','SUN');sun.energy=2
light=bpy.data.objects.new('Sun',sun);sc.collection.objects.link(light);light.rotation_euler=Vector((.4,-.8,.4)).to_track_quat('-Z','Y').to_euler()
bpy.context.view_layer.update()
deps=bpy.context.evaluated_depsgraph_get()
from array import array
w,h=1000,680;tan=math.tan(math.radians(61)/2);pixels=array('f',[0])*(w*h*4)
hits=collections.Counter();panels=collections.Counter()
import hashlib
def color(name):return tuple((v+32)/287 for v in hashlib.sha256(name.encode()).digest()[:3])
# Exact mirror direction using independent Blender geometric normal and scene intersection.
for y in range(h):
    for x in range(w):
        d=(forward+right*((2*(x+.5)/w-1)*tan)+up*((2*(y+.5)/h-1)*tan*h/w)).normalized()
        ok,p,n,idx,obj,matrix=sc.ray_cast(deps,eye,d)
        if not ok or obj.get('material_id')!='v650_zorb_mirror':continue
        panels[obj.name]+=1
        r=d-2*d.dot(n)*n
        hit,q,nn,ii,target,mm=sc.ray_cast(deps,p+r*.0005,r)
        name=target.name if hit else 'SKY'
        hits[name]+=1
        i=(y*w+x)*4;pixels[i:i+4]=array('f',(*color(name),1))
im=bpy.data.images.new('Independent reflection object IDs',width=w,height=h,alpha=True)
im.pixels.foreach_set(pixels);im.filepath_raw=str(out/'reflection_ids.png');im.file_format='PNG';im.save()
report=dict(camera=[44.055,4.7,8.133,180.3,.9,61],instances=len(instances),geometry_types=dict(counts),visible_mirror_panels=len(panels),mirror_pixels=sum(panels.values()),hit_objects=dict(hits),panel_pixels=dict(panels),limitations=['base color materials only; no procedural or imported textures','approximate lighting','foliage canopy base surface without sparse leaf facets','authored geometry before WARP instance extensions'])
(out/'report.json').write_text(json.dumps(report,indent=2));print(json.dumps(report))
sc.render.engine='CYCLES';sc.cycles.device='CPU';sc.cycles.samples=16;sc.cycles.max_bounces=4
sc.render.filepath=str(out/'cycles.png');bpy.ops.wm.save_as_mainfile(filepath=str(out/'reference.blend'));bpy.ops.render.render(write_still=True)
