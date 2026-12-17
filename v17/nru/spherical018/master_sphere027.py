"""NRU027 immutable intrinsic object bank: six orthographic directions on a local sphere.
Blender is the offline teacher. No studio radiance is required by playback.
Logical cubemap cross width=4*face_side, height=3*face_side. High resolution is
captured as independently cropped native pixels, never upscaled.
Six views are a coverage pilot for these thin facets, not a proof for arbitrary concavities.
"""
import argparse,json,math,sys,hashlib,time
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
    if not ids:raise ValueError("empty shard")
    if a.out.exists():raise FileExistsError(a.out)
    a.out.mkdir(parents=True)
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
        dest=a.out/ident;dest.mkdir()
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
                sc.render.filepath=str(target.resolve());sc.cycles.seed=2700
                bpy.ops.render.render(write_still=True)
                if not target.is_file():raise RuntimeError("missing EXR "+file)
                records.append(dict(direction=face,view_axis=list(d),cube_cell=list(cell),file=file,
                    x=x0,y=a.face-y1,width=x1-x0,height=y1-y0,sha256=sha(target),bytes=target.stat().st_size,
                    camera_to_local=np.asarray(rot).tolist(),camera_local=list(cam.location),ortho_scale=cd.ortho_scale))
        complete=len(records)==6*len(ts)
        manifest=dict(schema="NRU027-intrinsic-v1",asset=ident,face_side=a.face,atlas_extent=[4*a.face,3*a.face],
             tile_side=a.tile,local_radius_m=radius,complete=complete,views=records,samples=a.samples,
             source_asset_sha256=hashlib.sha256(json.dumps(item,sort_keys=True,separators=(",",":")).encode()).hexdigest(),
             seconds=time.perf_counter()-start,scope="six axis orthographic intrinsic HDR views; no light baked into NRUBase/NRURough/NRUMetal")
        (dest/"manifest.json").write_text(json.dumps(manifest,indent=2))
        bpy.data.objects.remove(obj,do_unlink=True);bpy.data.meshes.remove(me);bpy.data.materials.remove(m)
        print("NRU027 acquired",idx+1,len(ids),ident,len(records),"tiles",flush=True)

def verify(root,expected=None):
    from compose_shell027 import channels,get
    manifests=sorted(root.rglob("manifest.json"));seen=set();visible=0;count=0
    for path in manifests:
        m=json.loads(path.read_text());key=m["asset"]
        if key in seen:raise ValueError("duplicate intrinsic master")
        seen.add(key);n=m["face_side"];ts=tiles(n,m["tile_side"])
        expected_records={(f,x,n-y1,x1-x,y1-y) for f,_,_ in VIEWS for x,y,x1,y1 in ts}
        actual=set()
        for t in m["views"]:
            item=(t["direction"],t["x"],t["y"],t["width"],t["height"])
            if item in actual or item not in expected_records:raise ValueError("invalid tile")
            actual.add(item);p=path.parent/t["file"]
            if sha(p)!=t["sha256"]:raise ValueError("checksum")
            ch=channels(p);A=get(ch,["Combined"],"A");P=get(ch,["Position"],"XYZ");N=get(ch,["Normal"],"XYZ")
            B=get(ch,["NRUBase"],"RGB")
            def scalar(name):
                values=[v for k,v in ch.items() if name in k.split(".")]
                if len(values)!=1:raise ValueError("ambiguous scalar AOV "+name)
                return values[0]
            R=scalar("NRURough");M=scalar("NRUMetal")
            if A.shape!=(t["height"],t["width"]) or P.shape!=A.shape+(3,) or N.shape!=P.shape or B.shape!=P.shape or R.shape!=A.shape or M.shape!=A.shape:raise ValueError("invalid tile shape")
            valid=A>.99
            if not all(np.isfinite(v[valid]).all() for v in (P,N,B,R,M)):raise ValueError("nonfinite intrinsic layer")
            if np.any(np.linalg.norm(P[valid],axis=-1)>m["local_radius_m"]*1.02+1e-5):raise ValueError("world position outside physical master")
            visible+=int(valid.sum());count+=1
        if m["complete"]!=(actual==expected_records):raise ValueError("false completeness")
        if expected is not None and not m["complete"]:raise ValueError("incomplete master")
    if expected is not None and len(seen)!=expected:raise ValueError("asset count")
    if not seen or visible==0:raise ValueError("empty acquisition")
    print("NRU027 intrinsic validation",json.dumps(dict(assets=len(seen),tiles=count,opaque_samples=visible)),flush=True)

if __name__=="__main__":
    p=argparse.ArgumentParser();sub=p.add_subparsers(dest="cmd",required=True)
    q=sub.add_parser("acquire");q.add_argument("--catalogue",type=Path,required=True);q.add_argument("--plan",type=Path,required=True);q.add_argument("--texture-root",type=Path,required=True);q.add_argument("--out",type=Path,required=True);q.add_argument("--face",type=int,default=512);q.add_argument("--tile",type=int,default=512);q.add_argument("--samples",type=int,default=8);q.add_argument("--shard",type=int,default=0);q.add_argument("--shards",type=int,default=1);q.add_argument("--asset");q.add_argument("--pilot",action="store_true");q.add_argument("--direction",choices=[x[0] for x in VIEWS]);q.add_argument("--tile-index",type=int)
    q=sub.add_parser("verify");q.add_argument("root",type=Path);q.add_argument("--expected",type=int)
    argv=sys.argv[sys.argv.index("--")+1:] if "--" in sys.argv else sys.argv[1:];a=p.parse_args(argv)
    if a.cmd=="acquire":acquire(a)
    else:verify(a.root,a.expected)
