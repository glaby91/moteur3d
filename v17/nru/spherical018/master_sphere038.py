"""NRU038 one-master immutable intrinsic bank with per-tile checkpoints.
Blender is the offline teacher. No studio radiance is required by playback.
Logical cubemap cross width=4*face_side, height=3*face_side. High resolution is
captured as independently cropped native pixels, never upscaled.
Six views are a coverage pilot for these thin facets, not a proof for arbitrary concavities.
"""
import argparse,json,math,sys,hashlib,time,os
from pathlib import Path
import numpy as np

VIEWS=[("px",(1,0,0),(2,1)),("nx",(-1,0,0),(0,1)),
       ("py",(0,1,0),(1,0)),("ny",(0,-1,0),(1,2)),
       ("pz",(0,0,1),(1,1)),("nz",(0,0,-1),(3,1))]

def tiles(n,side):
    if n<16 or side<16 or n>16384 or side>n:raise ValueError("invalid tile geometry")
    return [(x,y,min(n,x+side),min(n,y+side)) for y in range(0,n,side) for x in range(0,n,side)]

def sha(path):
    with path.open("rb") as f:return hashlib.file_digest(f,"sha256").hexdigest()

def atomic_json(path,doc):
    temp=path.with_name(path.name+".tmp")
    with temp.open("w") as f:
        json.dump(doc,f,indent=2);f.flush();os.fsync(f.fileno())
    temp.replace(path)

def acquire(a):
    import bpy
    from mathutils import Vector,Matrix
    sys.path.insert(0,str(Path(__file__).resolve().parent))
    from raylearn020 import material,basis
    cat=a.catalogue;assets={x["id"]:x for x in json.loads((cat/"assets.json").read_text())}
    plan=json.loads(a.plan.read_text());ids=sorted(x["asset"] for x in plan["masters"])
    if a.asset:ids=[k for k in ids if k==a.asset]
    if a.pilot:ids=sorted(ids,key=lambda k:(-float(np.linalg.norm(np.asarray(assets[k]["vertices"]),axis=-1).max()),k))[:1]
    if not 0<=a.shard<a.shards:raise ValueError("shard")
    ids=ids[a.shard::a.shards]
    if len(ids)!=1:raise ValueError("NRU038 requires exactly one intrinsic master per run")
    if a.direction or a.tile_index is not None:raise ValueError("single master run covers all six faces")
    if a.face%a.tile:raise ValueError("tile must divide face")
    a.out.mkdir(parents=True,exist_ok=True)
    spec=json.loads((cat/"materials.json").read_text());pbr=json.loads((cat/"pbr.json").read_text())
    bpy.ops.wm.read_factory_settings(use_empty=True);sc=bpy.context.scene
    sc.render.engine="CYCLES";sc.cycles.device="CPU";sc.cycles.samples=a.samples
    sc.cycles.use_denoising=False;sc.cycles.max_bounces=4
    sc.render.resolution_x=a.face;sc.render.resolution_y=a.face;sc.render.resolution_percentage=100
    sc.render.film_transparent=True
    fmt=sc.render.image_settings
    if hasattr(fmt,"media_type"):fmt.media_type="MULTI_LAYER_IMAGE"
    fmt.file_format="OPEN_EXR_MULTILAYER";fmt.color_depth="32";fmt.exr_codec="ZIP"
    sc.view_settings.view_transform="Standard"
    vl=bpy.context.view_layer;vl.use_pass_z=True;vl.use_pass_normal=True;vl.use_pass_position=True
    for name,kind in [("NRUBase","COLOR"),("NRURough","VALUE"),("NRUMetal","VALUE")]:
        av=vl.aovs.add();av.name=name;av.type=kind
    sc.world=bpy.data.worlds.new("Neutral acquisition");sc.world.use_nodes=True
    sc.world.node_tree.nodes.get("Background").inputs["Strength"].default_value=.5
    cd=bpy.data.cameras.new("Local orthographic capture");cd.type="ORTHO"
    cam=bpy.data.objects.new("Local orthographic capture",cd);sc.collection.objects.link(cam);sc.camera=cam
    ts=tiles(a.face,a.tile)
    for idx,ident in enumerate(ids):
        item=assets[ident];v=np.asarray(item["vertices"],float)
        radius=float(np.linalg.norm(v,axis=-1).max())
        if radius<=0 or not np.isfinite(radius):raise ValueError("invalid radius")
        dest=a.out/ident;dest.mkdir(exist_ok=True)
        desc=pbr.get(spec[item["material"]].get("textureSet"),{})
        texture_hashes={}
        for field in ("imageFile","roughnessFile","normalFile"):
            if desc.get(field):
                path=(a.texture_root/desc[field]).resolve()
                if not path.is_relative_to(a.texture_root.resolve()) or not path.is_file():raise ValueError("missing/unsafe texture "+str(path))
                texture_hashes[field]=sha(path)
        asset_sha=hashlib.sha256(json.dumps(item,sort_keys=True,separators=(",",":")).encode()).hexdigest()
        settings=dict(asset=ident,source_asset_sha256=asset_sha,material=spec[item["material"]],descriptor=desc,textures=texture_hashes,
            face_side=a.face,tile_side=a.tile,samples=a.samples,blender=bpy.app.version_string,engine="NRU038-cycles-intrinsic-v1")
        fingerprint=hashlib.sha256(json.dumps(settings,sort_keys=True,separators=(",",":")).encode()).hexdigest()
        checkpoint_path=dest/"checkpoint.json";final_path=dest/"manifest.json"
        if final_path.exists():
            final=json.loads(final_path.read_text())
            if final.get("fingerprint")!=fingerprint or not final.get("complete"):raise ValueError("immutable master settings mismatch")
            if len(final["views"])!=6*len(ts) or any(sha(dest/r["file"])!=r["sha256"] for r in final["views"]):raise ValueError("immutable master integrity failure")
            print("NRU038 existing complete master reused",ident,flush=True);return
        previous={}
        if checkpoint_path.exists():
            check=json.loads(checkpoint_path.read_text())
            if check.get("fingerprint")!=fingerprint:raise ValueError("checkpoint belongs to different acquisition settings")
            previous={r["file"]:r for r in check["views"]}
        else:
            if any(dest.glob("*.exr")):raise ValueError("untracked EXR files in master destination")
            atomic_json(checkpoint_path,dict(fingerprint=fingerprint,settings=settings,views=[]))

        me=bpy.data.meshes.new("source facet");me.from_pydata(v.tolist(),[],item["faces"]);me.update()
        obj=bpy.data.objects.new("source facet",me);sc.collection.objects.link(obj)
        uv=me.uv_layers.new(name="Authored UV")
        for loop in me.loops:uv.data[loop.index].uv=item["uv"][loop.vertex_index]
        m=material(spec[item["material"]],pbr.get(spec[item["material"]].get("textureSet"),{}),a.texture_root.resolve())
        me.materials.append(m);nodes=m.node_tree.nodes;links=m.node_tree.links;bsdf=nodes.get("Principled BSDF")
        for name,socket,kind in [("NRUBase","Base Color","Color"),("NRURough","Roughness","Value"),("NRUMetal","Metallic","Value")]:
            node=nodes.new("ShaderNodeOutputAOV");node.name=name
            if hasattr(node,"aov_name"):node.aov_name=name
            src=bsdf.inputs[socket]
            if src.is_linked:links.new(src.links[0].from_socket,node.inputs[kind])
            else:node.inputs[kind].default_value=src.default_value
        # The sphere encloses the physical asset, not the whole geode.
        cd.ortho_scale=2*radius*1.02;cd.clip_start=max(1e-6,radius*.001);cd.clip_end=8*radius
        records=[];start=time.perf_counter()
        for face,d,cell in VIEWS:
            if a.direction and face!=a.direction:continue
            direction=Vector(d);x,y,z=basis(-direction)
            cam.location=direction*(3*radius)
            rot=Matrix((tuple(-x),tuple(y),tuple(-z))).transposed()
            cam.rotation_euler=rot.to_euler()
            for ti,(x0,y0,x1,y1) in enumerate(ts):
                if a.tile_index is not None and ti!=a.tile_index:continue
                sc.render.use_border=True;sc.render.use_crop_to_border=True
                # y=0 is bottom in Blender; manifest stores image top-left.
                sc.render.border_min_x=(x0+.25)/a.face if x0 else 0
                sc.render.border_max_x=min(1.,(x1+.25)/a.face)
                sc.render.border_min_y=(y0+.25)/a.face if y0 else 0
                sc.render.border_max_y=min(1.,(y1+.25)/a.face)
                file=f"{face}-{ti:04d}.exr";target=dest/file
                old=previous.get(file)
                if old and target.is_file() and sha(target)==old["sha256"] and old["bytes"]==target.stat().st_size:
                    records.append(old)
                    print("NRU038 cached",file,flush=True)
                    continue
                # Render into a separate file. A crash never replaces a committed tile with incomplete data.
                staging=dest/(file+".part.exr")
                staging.unlink(missing_ok=True)
                sc.render.filepath=str(staging.resolve());sc.cycles.seed=2700
                bpy.ops.render.render(write_still=True)
                if not staging.is_file() or staging.stat().st_size<128:raise RuntimeError("missing/short EXR "+file)
                staging.replace(target)
                record=dict(direction=face,view_axis=list(d),cube_cell=list(cell),file=file,
                    x=x0,y=a.face-y1,width=x1-x0,height=y1-y0,sha256=sha(target),bytes=target.stat().st_size,
                    camera_to_local=np.asarray(rot).tolist(),camera_local=list(cam.location),ortho_scale=cd.ortho_scale)
                records.append(record);previous[file]=record
                atomic_json(checkpoint_path,dict(fingerprint=fingerprint,settings=settings,views=list(previous.values())))
                print("NRU038 tile",len(records),"/",6*len(ts),file,flush=True)
        complete=len(records)==6*len(ts)
        manifest=dict(schema="NRU027-intrinsic-v1",asset=ident,face_side=a.face,atlas_extent=[4*a.face,3*a.face],
             tile_side=a.tile,local_radius_m=radius,complete=complete,views=records,samples=a.samples,
             source_asset_sha256=asset_sha,fingerprint=fingerprint,settings=settings,
             seconds=time.perf_counter()-start,scope="six axis orthographic intrinsic HDR views; no light baked into NRUBase/NRURough/NRUMetal")
        if not complete:raise ValueError("incomplete master")
        atomic_json(final_path,manifest)
        checkpoint_path.unlink(missing_ok=True)
        bpy.data.objects.remove(obj,do_unlink=True);bpy.data.meshes.remove(me);bpy.data.materials.remove(m)
        print("NRU038 acquired",idx+1,len(ids),ident,len(records),"tiles",flush=True)

def verify(root,expected=None):
    sys.path.insert(0,str(Path(__file__).resolve().parent))
    from master_sphere027 import verify as verify027
    return verify027(root,expected)

if __name__=="__main__":
    p=argparse.ArgumentParser();sub=p.add_subparsers(dest="cmd",required=True)
    q=sub.add_parser("acquire");q.add_argument("--catalogue",type=Path,required=True);q.add_argument("--plan",type=Path,required=True);q.add_argument("--texture-root",type=Path,required=True);q.add_argument("--out",type=Path,required=True);q.add_argument("--face",type=int,default=512);q.add_argument("--tile",type=int,default=512);q.add_argument("--samples",type=int,default=8);q.add_argument("--shard",type=int,default=0);q.add_argument("--shards",type=int,default=1);q.add_argument("--asset");q.add_argument("--pilot",action="store_true");q.add_argument("--direction",choices=[x[0] for x in VIEWS]);q.add_argument("--tile-index",type=int)
    q=sub.add_parser("verify");q.add_argument("root",type=Path);q.add_argument("--expected",type=int)
    argv=sys.argv[sys.argv.index("--")+1:] if "--" in sys.argv else sys.argv[1:];a=p.parse_args(argv)
    if a.cmd=="acquire":acquire(a)
    else:verify(a.root,a.expected)

