"""NRU031: native tiled very-high-resolution directional radiance master from Cycles.
All facets are visible together, all contextual meshes still contribute secondary rays.
Only offline acquisition imports mesh geometry. The runtime projects sampled surface points.
"""
import argparse,json,math,sys,time
from pathlib import Path
import numpy as np

def poses():
    # 12 equatorial, 6 above, 6 below, 2 near-polar. Uniform azimuth, staggered rings.
    return [(2*math.pi*i/12,.12) for i in range(12)]+[(2*math.pi*(i+.5)/6,p) for p in (.76,-.60) for i in range(6)]+[(0,1.43),(0,-1.43)]

def acquire(a):
    import bpy
    from mathutils import Matrix,Vector
    sys.path.insert(0,str(Path(__file__).resolve().parent))
    from scene_to_objects020 import read,mesh_data
    from raylearn020 import material
    doc,tables=read(a.scene);root=a.scene.resolve().parent
    plan=json.loads(a.plan.read_text());shells=plan['shells'];assert len(shells)==620
    center=np.mean([s['center'] for s in shells],axis=0);radius=max(np.linalg.norm(np.asarray(s['center'])-center)+s['radius_m'] for s in shells)
    pose=poses()[a.view];yaw,pitch=pose
    direction=np.array([math.sin(yaw)*math.cos(pitch),math.sin(pitch),math.cos(yaw)*math.cos(pitch)])
    eye=center+direction*radius*2.4
    if a.out.exists():raise FileExistsError(a.out)
    a.out.mkdir(parents=True)
    bpy.ops.wm.read_factory_settings(use_empty=True);sc=bpy.context.scene
    sc.render.engine="CYCLES";sc.cycles.device="CPU";sc.cycles.samples=a.samples
    sc.cycles.max_bounces=12;sc.cycles.use_denoising=True
    sc.render.resolution_x=a.width;sc.render.resolution_y=a.height;sc.render.resolution_percentage=100
    sc.render.film_transparent=True
    fmt=sc.render.image_settings
    if hasattr(fmt,"media_type"):fmt.media_type="MULTI_LAYER_IMAGE"
    fmt.file_format="OPEN_EXR_MULTILAYER";fmt.color_depth="32";fmt.exr_codec="ZIP"
    sc.view_settings.view_transform="Standard";bpy.context.view_layer.use_pass_z=True; bpy.context.view_layer.use_pass_normal=True
    bpy.context.view_layer.use_pass_position=True
    world=bpy.data.worlds.new("NRU local scene");world.use_nodes=True;sc.world=world
    bg=world.node_tree.nodes.get("Background")
    if a.environment:
        n=world.node_tree.nodes.new("ShaderNodeTexEnvironment");n.image=bpy.data.images.load(str(a.environment.resolve()))
        world.node_tree.links.new(n.outputs["Color"],bg.inputs["Color"])
    else:bg.inputs["Color"].default_value=(.35,.48,.68,1);bg.inputs["Strength"].default_value=.7
    objects={};meshes={};materials={};unsupported=[]
    for inst in tables["instances"].values():
        src=tables["geometry"][inst["geometry"]];mid=inst["material"]
        dims=tuple(inst.get("size",src.get("size",[1,1,1])))
        unique=mid in ("cse_energetik_fresco","cse_personnage_facade")
        key=(inst["geometry"],dims,mid,unique)
        if key not in meshes:
            if src["type"] not in ("box","triangle_mesh","uv_sphere"):unsupported.append(inst["id"]);continue
            arr=mesh_data(src,dims,unique).reshape(-1,5)
            if not len(arr):continue
            mesh=bpy.data.meshes.new(inst["geometry"]);mesh.from_pydata(arr[:,:3].tolist(),[],np.arange(len(arr)).reshape(-1,3).tolist());mesh.update()
            uv=mesh.uv_layers.new(name="Source UV")
            for loop in mesh.loops:uv.data[loop.index].uv=arr[loop.vertex_index,3:]
            if mid not in materials:
                spec=tables["materials"][mid];materials[mid]=material(spec,tables["pbr"].get(spec.get("textureSet"),{}),root)
            mesh.materials.append(materials[mid]);meshes[key]=mesh
        obj=bpy.data.objects.new(inst["id"],meshes[key]);sc.collection.objects.link(obj)
        obj.location=inst.get("position",[0,0,0]);obj.rotation_euler[1]=math.radians(float(inst.get("rotationY",0)))
        obj.visible_camera=False;objects[inst["id"]]=obj
    ids=sorted(k for k in tables["instances"] if k.startswith(a.prefix))
    if not ids or any(k not in objects for k in ids):raise ValueError("missing authored facets")
    cd=bpy.data.cameras.new("Fixed authored camera");cd.type="PERSP";cd.sensor_fit="HORIZONTAL";cd.angle=math.radians(60);cd.clip_start=.001;cd.clip_end=10000
    cam=bpy.data.objects.new("Fixed authored camera",cd);sc.collection.objects.link(cam);sc.camera=cam
    cam.location=eye.tolist();forward=(Vector(center.tolist())-cam.location).normalized();right=forward.cross(Vector((0,1,0))).normalized();up=right.cross(forward).normalized()
    cam.rotation_euler=Matrix((tuple(right),tuple(up),tuple(-forward))).transposed().to_euler()
    bpy.context.view_layer.update()

    for k in ids:objects[k].visible_camera=True
    if len(ids)!=620:raise ValueError("unexpected facet count")
    # Each tile is a true native-resolution camera border, not an upscaled image.
    side=a.width;tile=a.tile;grid=side//tile
    if side not in (16384,32768,65536) or side%tile or a.tile_index>=grid*grid or a.tile_index<0:raise ValueError("invalid native tile grid")
    x=(a.tile_index%grid)*tile;y=(a.tile_index//grid)*tile
    x0=max(0,x-a.halo);y0=max(0,y-a.halo);x1=min(side,x+tile+a.halo);y1=min(side,y+tile+a.halo)
    sc.render.use_border=True;sc.render.use_crop_to_border=True
    sc.render.border_min_x=(x0+.25)/side if x0 else 0.
    sc.render.border_max_x=min(1.,(x1+.25)/side)
    sc.render.border_min_y=(side-y1+.25)/side if y1<side else 0.
    sc.render.border_max_y=min(1.,(side-y0+.25)/side)
    sc.render.filepath=str((a.out/"radiance.exr").resolve());sc.cycles.seed=2900+a.view
    bpy.ops.render.render(write_still=True)
    if not (a.out/"radiance.exr").is_file():raise RuntimeError("no radiance capture")
    data=dict(view=a.view,yaw=yaw,pitch=pitch,distance=2.4,eye=(eye-center).tolist(),forward=list(forward),right=list(right),up=list(up),
        center_world=center.tolist(),radius=float(radius),fov=60.,width=x1-x0,height=y1-y0,samples=a.samples,logical_side=side,tile_index=a.tile_index,core_x=x,core_y=y,core_size=tile,render_x=x0,render_y=y0,halo=a.halo,
        facets=len(ids),scope="Cycles outgoing contextual radiance; default sky; scene lights not imported",unsupported_objects=unsupported)
    (a.out/"manifest.json").write_text(json.dumps(data,indent=2));print("NRU031 native tile",json.dumps(data),flush=True)

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("--scene",type=Path,required=True);p.add_argument("--plan",type=Path,required=True);p.add_argument("--out",type=Path,required=True)
    p.add_argument("--view",type=int,choices=range(26),required=True);p.add_argument("--width",type=int,default=4096);p.add_argument("--height",type=int,default=4096)
    p.add_argument("--tile",type=int,default=4096);p.add_argument("--tile-index",type=int,required=True);p.add_argument("--halo",type=int,default=32);p.add_argument("--samples",type=int,default=32);p.add_argument("--prefix",default="v650_zorb_facet_");p.add_argument("--environment",type=Path)
    a=p.parse_args(sys.argv[sys.argv.index("--")+1:]);assert a.width==a.height;acquire(a)
