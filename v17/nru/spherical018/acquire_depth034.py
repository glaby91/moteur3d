"""NRU034: sharded six-anchor HDR + first-hit world position and depth acquisition.
Reads original scene geometry for acquisition only. Runtime never sees triangles.
External HDRI optional; authored point/spot/area lights are not imported yet.
"""
import argparse,json,math,sys
from pathlib import Path
import bpy
import numpy as np
from mathutils import Matrix,Vector
sys.path.insert(0,str(Path(__file__).resolve().parent))
from raylearn020 import material
from scene_to_objects020 import read,mesh_data

def calibrate(sc,cam,out):
    # Independent direction-coded emission sphere, not part of the authored scene.
    bpy.ops.mesh.primitive_uv_sphere_add(segments=64,ring_count=32,radius=2,location=(0,0,0))
    sphere=bpy.context.object
    mat=bpy.data.materials.new("Direction calibration");mat.use_nodes=True
    n=mat.node_tree.nodes;l=mat.node_tree.links;n.clear()
    g=n.new("ShaderNodeNewGeometry");norm=n.new("ShaderNodeVectorMath");norm.operation="NORMALIZE"
    scale=n.new("ShaderNodeVectorMath");scale.operation="SCALE";scale.inputs["Scale"].default_value=.5
    add=n.new("ShaderNodeVectorMath");add.operation="ADD";add.inputs[1].default_value=(.5,.5,.5)
    em=n.new("ShaderNodeEmission");dest=n.new("ShaderNodeOutputMaterial")
    l.new(g.outputs["Position"],norm.inputs[0]);l.new(norm.outputs["Vector"],scale.inputs[0])
    l.new(scale.outputs["Vector"],add.inputs[0]);l.new(add.outputs["Vector"],em.inputs["Color"]);l.new(em.outputs[0],dest.inputs["Surface"])
    sphere.data.materials.append(mat);cam.location=(0,0,0)
    old=(sc.render.resolution_x,sc.render.resolution_y,sc.cycles.samples)
    sc.render.resolution_x=128;sc.render.resolution_y=64;sc.cycles.samples=8
    sc.render.filepath=str(out/"direction-calibration.exr");bpy.ops.render.render(write_still=True)
    if not (out/"direction-calibration.exr").is_file():raise RuntimeError("calibration missing")
    bpy.data.objects.remove(sphere,do_unlink=True)
    sc.render.resolution_x,sc.render.resolution_y,sc.cycles.samples=old

def main():
    p=argparse.ArgumentParser();p.add_argument("--scene",type=Path,required=True);p.add_argument("--plan",type=Path,required=True);p.add_argument("--out",type=Path,required=True)
    p.add_argument("--shard",type=int,default=0);p.add_argument("--shards",type=int,default=1);p.add_argument("--shell");p.add_argument("--limit",type=int,default=0);p.add_argument("--size",type=int,default=256);p.add_argument("--samples",type=int,default=32);p.add_argument("--environment",type=Path)
    a=p.parse_args(sys.argv[sys.argv.index("--")+1:]);a.out=a.out.resolve()
    if a.size<16 or a.samples<1 or a.limit<0:raise ValueError("size/samples/limit")
    data=json.loads(a.plan.read_text()); shells=[s for s in data["shells"] if not a.shell or s["id"]==a.shell]
    if not 0<=a.shard<a.shards:raise ValueError("shard")
    shells=sorted(shells,key=lambda s:s["id"])[a.shard::a.shards]
    if a.limit:shells=shells[:a.limit]
    if not shells:raise ValueError("empty selection")
    _,tables=read(a.scene); root=a.scene.resolve().parent
    bpy.ops.wm.read_factory_settings(use_empty=True);sc=bpy.context.scene
    sc.render.engine="CYCLES";sc.cycles.device="CPU";sc.cycles.samples=a.samples
    sc.cycles.max_bounces=8;sc.cycles.use_denoising=False
    sc.render.resolution_x=a.size*2;sc.render.resolution_y=a.size;sc.render.resolution_percentage=100
    sc.render.image_settings.file_format="OPEN_EXR";sc.render.image_settings.color_depth="32";sc.render.image_settings.color_mode="RGB";sc.render.image_settings.exr_codec="ZIP"
    sc.render.film_transparent=False;sc.view_settings.view_transform="Standard"
    world=bpy.data.worlds.new("NRU025 illumination");world.use_nodes=True;sc.world=world
    bg=world.node_tree.nodes.get("Background")
    if a.environment:
        n=world.node_tree.nodes.new("ShaderNodeTexEnvironment");n.image=bpy.data.images.load(str(a.environment.resolve()));world.node_tree.links.new(n.outputs["Color"],bg.inputs["Color"])
    else:bg.inputs["Color"].default_value=(.35,.48,.68,1);bg.inputs["Strength"].default_value=.7
    cd=bpy.data.cameras.new("Local HDR probe");cd.type="PANO"
    if hasattr(cd,"panorama_type"):cd.panorama_type="EQUIRECTANGULAR"
    else:cd.cycles.panorama_type="EQUIRECTANGULAR"
    cam=bpy.data.objects.new("Local HDR probe",cd);sc.collection.objects.link(cam);sc.camera=cam
    cam.rotation_euler=Matrix(((-1.,0.,0.),(0.,1.,0.),(0.,0.,-1.))).to_euler()
    cd.clip_start=.0001;cd.clip_end=10000
    a.out.mkdir(parents=True,exist_ok=True)
    calibrate(sc,cam,a.out)
    fmt=sc.render.image_settings
    if hasattr(fmt,'media_type'):fmt.media_type='MULTI_LAYER_IMAGE'
    fmt.file_format='OPEN_EXR_MULTILAYER';fmt.color_depth='32';fmt.exr_codec='ZIP'
    bpy.context.view_layer.use_pass_position=True;bpy.context.view_layer.use_pass_z=True
    # All supported authored geometry is loaded once, in world positions. No synthetic geode.
    objects={};materials={};unsupported=[];meshes={}
    for inst in tables["instances"].values():
        src=tables["geometry"][inst["geometry"]];mid=inst["material"]
        dims=tuple(inst.get("size",src.get("size",[1,1,1])))
        unique=mid in ("cse_energetik_fresco","cse_personnage_facade")
        key=(inst["geometry"],dims,mid,unique)
        if key not in meshes:
            if src["type"] not in ("box","triangle_mesh","uv_sphere"):
                unsupported.append(inst["id"]);continue
            arr=mesh_data(src,dims,unique).reshape(-1,5)
            if not len(arr):continue
            mesh=bpy.data.meshes.new(inst["geometry"]);mesh.from_pydata(arr[:,:3].tolist(),[],np.arange(len(arr)).reshape(-1,3).tolist());mesh.update()
            uv=mesh.uv_layers.new(name="Source UV")
            for loop in mesh.loops:uv.data[loop.index].uv=arr[loop.vertex_index,3:]
            if mid not in materials:
                spec=tables["materials"][mid]
                materials[mid]=material(spec,tables["pbr"].get(spec.get("textureSet"),{}),root)
            mesh.materials.append(materials[mid]);meshes[key]=mesh
        obj=bpy.data.objects.new(inst["id"],meshes[key]);sc.collection.objects.link(obj)
        obj.location=inst.get("position",[0,0,0]);obj.rotation_euler[1]=math.radians(float(inst.get("rotationY",0)))
        objects[inst["id"]]=obj
    for s in shells:
        if s["parent"] not in objects:raise ValueError("missing source parent "+s["parent"])
        target=a.out/s["id"].replace(":","_");target.mkdir(exist_ok=False)
        obj=objects[s["parent"]];old=obj.visible_camera;obj.visible_camera=False
        c,sn=math.cos(s["yaw"]),math.sin(s["yaw"]);rot=np.array([[c,0,sn],[0,1,0],[-sn,0,c]])
        anchors=np.asarray(s["center"])+np.asarray(s["anchors"])@rot.T
        files=[]
        try:
            for i,position in enumerate(anchors):
                cam.location=position.tolist();sc.render.filepath=str(target/f"{i}.exr")
                sc.cycles.seed=2500+i;bpy.ops.render.render(write_still=True)
                if not (target/f"{i}.exr").is_file():raise RuntimeError("missing EXR")
                files.append(f"{i}.exr")
        finally:obj.visible_camera=old
        (target/"manifest.json").write_text(json.dumps(dict(shell=s,anchors_world=anchors.tolist(),files=files,flip_x=False,calibration="../direction-calibration.exr",scope="Cycles HDR radiance, first-hit world position and camera depth; source parent hidden; default sky; no authored light import",unsupported_objects=unsupported),indent=2))
    print("NRU034 acquired",len(shells),"shells",len(shells)*6,"HDR probes",flush=True)
if __name__=="__main__":main()
