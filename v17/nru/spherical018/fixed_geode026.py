"""NRU026 sharded fixed-camera master: independent Cycles facet patches -> HDR compositor.
This is a fixed-camera derivative, NOT the complete angular master bank.
No Blender or WARP required to compose. Only the offline acquisition reads geometry.
"""
import argparse,json,math,sys,time
from pathlib import Path
import numpy as np

def acquire(a):
    import bpy
    from mathutils import Matrix,Vector
    from bpy_extras.object_utils import world_to_camera_view
    sys.path.insert(0,str(Path(__file__).resolve().parent))
    from scene_to_objects020 import read,mesh_data
    from raylearn020 import material,configure_passes
    doc,tables=read(a.scene);root=a.scene.resolve().parent
    cameras={}
    for rel in dict.fromkeys(p for s in doc["sectors"] for p in s.get("cameras",[])):
        for x in json.loads((root/rel).read_text(encoding="utf-8-sig"))["cameras"]:cameras[x["id"]]=x
    pose=cameras[a.camera]
    if a.out.exists():raise FileExistsError(a.out)
    a.out.mkdir(parents=True)
    bpy.ops.wm.read_factory_settings(use_empty=True);sc=bpy.context.scene
    sc.render.engine="CYCLES";sc.cycles.device="CPU";sc.cycles.samples=a.samples
    sc.cycles.max_bounces=12;sc.cycles.use_denoising=False
    sc.render.resolution_x=a.width;sc.render.resolution_y=a.height;sc.render.resolution_percentage=100
    sc.render.film_transparent=True
    fmt=sc.render.image_settings
    if hasattr(fmt,"media_type"):fmt.media_type="MULTI_LAYER_IMAGE"
    fmt.file_format="OPEN_EXR_MULTILAYER";fmt.color_depth="32";fmt.exr_codec="ZIP"
    sc.view_settings.view_transform="Standard";configure_passes(bpy.context.view_layer)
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
    cd=bpy.data.cameras.new("Fixed authored camera");cd.type="PERSP";cd.sensor_fit="HORIZONTAL";cd.angle=math.radians(float(pose.get("fovDegrees",70)));cd.clip_start=.001;cd.clip_end=10000
    cam=bpy.data.objects.new("Fixed authored camera",cd);sc.collection.objects.link(cam);sc.camera=cam
    cam.location=pose["position"];forward=(Vector(pose["target"])-cam.location).normalized();right=forward.cross(Vector((0,1,0))).normalized();up=right.cross(forward).normalized()
    cam.rotation_euler=Matrix((tuple(right),tuple(up),tuple(-forward))).transposed().to_euler()
    bpy.context.view_layer.update()
    entries=[];invisible=[];start=time.perf_counter()
    if not 0<=a.shard<a.shards:raise ValueError("shard")
    for idx,k in enumerate(ids):
        if idx%a.shards!=a.shard:continue
        obj=objects[k]
        projected=[world_to_camera_view(sc,cam,obj.matrix_world@Vector(v)) for v in obj.bound_box]
        if max(v.z for v in projected)<=0:invisible.append(k);continue
        if min(v.z for v in projected)<=cd.clip_start:
            x0,y0,x1,y1=0,0,a.width,a.height
        else:
            x0=max(0,math.floor(min(v.x for v in projected)*a.width)-3);x1=min(a.width,math.ceil(max(v.x for v in projected)*a.width)+3)
            y0=max(0,math.floor(min(v.y for v in projected)*a.height)-3);y1=min(a.height,math.ceil(max(v.y for v in projected)*a.height)+3)
        if x1<=x0 or y1<=y0:invisible.append(k);continue
        # The selected facet is the only camera-visible object. Other meshes
        # remain visible to non-camera rays, including glossy reflection rays.
        obj.visible_camera=True
        sc.render.use_border=True;sc.render.use_crop_to_border=True
        # Bias normalized float bounds by a fraction of a pixel to avoid truncation drift.
        sc.render.border_min_x=(x0+.25)/a.width if x0 else 0.;sc.render.border_max_x=min(1.,(x1+.25)/a.width)
        sc.render.border_min_y=(y0+.25)/a.height if y0 else 0.;sc.render.border_max_y=min(1.,(y1+.25)/a.height)
        name=f"facet-{idx:05d}.exr";sc.render.filepath=str((a.out/name).resolve());sc.cycles.seed=2500
        try:bpy.ops.render.render(write_still=True)
        finally:obj.visible_camera=False
        if not (a.out/name).is_file():raise RuntimeError("missing facet patch")
        spec=tables["materials"][tables["instances"][k]["material"]]
        entries.append(dict(id=k,file=name,x=x0,y=a.height-y1,width=x1-x0,height=y1-y0,roughness=float(spec.get("roughness",.5)),metallic=float(spec.get("metallic",0))))
        if a.limit and len(entries)>=a.limit:break
    if not entries:raise ValueError("no facet in camera")
    manifest=dict(camera=pose,width=a.width,height=a.height,source_facets=len(ids),shard=a.shard,shards=a.shards,patches=entries,outside_camera=invisible,limited=bool(a.limit),seconds=time.perf_counter()-start,unsupported_objects=unsupported,
        scope="fixed camera independent facet patches, HDR linear, contextual geometry, default sky or supplied HDRI; authored scene lights not imported")
    (a.out/"manifest.json").write_text(json.dumps(manifest,indent=2))

def read_patch(path,entry):
    import OpenEXR
    with OpenEXR.File(str(path),separate_channels=True) as f:
        ch={}
        for i in range(len(f.parts)):
            ch.update({name:v.pixels for name,v in f.channels(i).items()})
        def get(s):
            matches=[v for k,v in ch.items() if k.endswith("."+s)]
            if len(matches)!=1:raise ValueError("missing or ambiguous "+s)
            return matches[0]
        rgb=np.stack([get("Combined."+c) for c in "RGB"],axis=-1)
        alpha=get("Combined.A");depth=get("Depth.Z")
        expected=(entry["height"],entry["width"])
        if alpha.shape!=expected or depth.shape!=expected:raise ValueError(f"crop mismatch {path}: {alpha.shape} != {expected}")
        # EXR combined is premultiplied. Keep HDR; first-hit depth excludes
        # samples at antialiased edges whose Z is unavailable.
        valid=(alpha>1e-6)&np.isfinite(depth)&(depth>0)&(depth<1e9)&np.isfinite(rgb).all(axis=-1)
        y,x=np.nonzero(valid)
        return dict(x=x+entry["x"],y=y+entry["y"],depth=depth[valid],rgb=rgb[valid])

def compose(a):
    from local_shell025 import compose as composite
    from PIL import Image
    import OpenEXR
    m=json.loads((a.master/"manifest.json").read_text())
    sx,sy={1:(1,1),4:(2,2),8:(4,2),16:(4,4),64:(8,8)}[a.factor]
    if m["width"]%sx or m["height"]%sy:raise ValueError("master size not divisible by factor")
    w,h=m["width"]//sx,m["height"]//sy
    if a.out.exists():raise FileExistsError(a.out)
    a.out.mkdir(parents=True)
    rgb,z,owner=composite((read_patch(a.master/p["file"],p) for p in m["patches"]),w,h,a.factor)
    OpenEXR.File({"compression":OpenEXR.ZIP_COMPRESSION},{"R":rgb[...,0].copy(),"G":rgb[...,1].copy(),"B":rgb[...,2].copy()}).write(str(a.out/"geode.exr"))
    # Display derivative only. No tone mapping is applied to the HDR master.
    c=np.clip(rgb,0,1);c=np.where(c<=.0031308,c*12.92,1.055*c**(1/2.4)-.055)
    Image.fromarray(np.rint(c*255).astype(np.uint8)).save(a.out/"geode.png")
    np.save(a.out/"owner.npy",owner)
    report=dict(source_facets=m["source_facets"],acquired_patches=len(m["patches"]),visible_patches=len(np.unique(owner[owner>=0])),pixels=int(np.count_nonzero(owner>=0)),width=w,height=h,factor=a.factor,scope="independent first-hit patches, not spherical reconstruction or artistic validation")
    (a.out/"report.json").write_text(json.dumps(report,indent=2));print(json.dumps(report))
    assert report["pixels"]>0

def main():
    p=argparse.ArgumentParser();sub=p.add_subparsers(dest="command",required=True)
    q=sub.add_parser("acquire");q.add_argument("--scene",type=Path,required=True);q.add_argument("--out",type=Path,required=True);q.add_argument("--camera",default="v650_zorb_facade");q.add_argument("--prefix",default="v650_zorb_facet_");q.add_argument("--width",type=int,default=1920);q.add_argument("--height",type=int,default=1080);q.add_argument("--samples",type=int,default=64);q.add_argument("--limit",type=int,default=0);q.add_argument("--shard",type=int,default=0);q.add_argument("--shards",type=int,default=1);q.add_argument("--environment",type=Path)
    q=sub.add_parser("compose");q.add_argument("master",type=Path);q.add_argument("out",type=Path);q.add_argument("--factor",type=int,choices=(1,4,8,16,64),default=1)
    argv=sys.argv[sys.argv.index("--")+1:] if "--" in sys.argv else sys.argv[1:];a=p.parse_args(argv)
    if a.command=="acquire":acquire(a)
    else:compose(a)
if __name__=="__main__":main()
