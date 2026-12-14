#!/usr/bin/env python3
"""NRU 011: learn authored image patches and preserve exact source mesh UVs."""
import argparse,json,struct,hashlib
from pathlib import Path
from PIL import Image,ImageOps
import numpy as np

def main():
    p=argparse.ArgumentParser()
    p.add_argument("source",type=Path);p.add_argument("compiled",type=Path);a=p.parse_args()
    root=a.source.resolve().parent
    manifest=json.loads(a.source.read_text(encoding="utf-8-sig"))
    compiled=json.loads((a.compiled/"report.json").read_text())
    assert manifest["revision"]==compiled["revision"]=="V17.648"
    objects=json.loads((a.compiled/"objects.json").read_text())
    families=json.loads((a.compiled/"families.json").read_text())
    assert len(objects)==compiled["instances"]
    mats={};sets={};meshes={};instances={}
    for sector in manifest["sectors"]:
        for kind,field,target in (("materials","materials",mats),("pbr","sets",sets),("geometry","meshes",meshes),("instances","instances",instances)):
            for rel in sector.get(kind,[]):
                path=(root/rel).resolve();assert path.is_relative_to(root)
                for x in json.loads(path.read_text(encoding="utf-8-sig")).get(field,[]):
                    k=x["id"];assert k not in target or target[k]==x
                    target[k]=x
    patches=[];patch_ids={};image_ids={};images=[];mapping=[];unsupported=[];flags=[];uv_done={};uv_missing=[];box_count=mesh_count=0
    def learn(rel):
        path=(root/rel).resolve()
        assert path.is_relative_to(root) and path.is_file(),str(path)
        key=hashlib.sha256(path.read_bytes()).hexdigest()
        if key in image_ids:return image_ids[key]
        levels=[]
        with Image.open(path) as src:
            img=ImageOps.flip(src.convert("RGB").resize((512,512),Image.Resampling.LANCZOS))
        for size in (512,256,128,64):
            rgb=np.asarray(img.resize((size,size),Image.Resampling.LANCZOS),dtype=np.uint32)
            color=(rgb[:,:,0]<<16)|(rgb[:,:,1]<<8)|rgb[:,:,2]
            ids=[]
            for y in range(0,size,8):
                for x in range(0,size,8):
                    raw=color[y:y+8,x:x+8].astype("<u4").tobytes()
                    if raw not in patch_ids:patch_ids[raw]=len(patches);patches.append(raw)
                    ids.append(patch_ids[raw])
            # Verify reconstruction pixel for pixel at every learned mip.
            rebuild=np.zeros_like(color)
            for i,k in enumerate(ids):
                y,x=divmod(i,size//8);rebuild[y*8:y*8+8,x*8:x*8+8]=np.frombuffer(patches[k],dtype="<u4").reshape(8,8)
            assert np.array_equal(rebuild,color)
            levels.append((size,ids))
        images.append(levels);image_ids[key]=len(images)
        return len(images)
    for o in objects:
        mat=mats.get(o["material"],{});tex=sets.get(mat.get("textureSet"),{})
        rel=tex.get("imageFile");kind=families[o["family"]]["kind"]
        if rel and kind in ("box","triangle_mesh"):
            fid=o["family"]
            if kind=="triangle_mesh":
                src=meshes[instances[o["id"]]["geometry"]]
                if fid not in uv_done:
                    gp=a.compiled/"families"/f"{fid:05d}.geo"
                    raw=gp.read_bytes()
                    magic,nv,nf=struct.unpack_from("<4sII",raw)
                    assert magic==b"NRG4" and len(raw)==12+12*(nv+nf)
                    verts=np.asarray(src["vertices"],dtype=np.float64)
                    faces=np.asarray(src["faces"],dtype=np.uint32)
                    info=families[fid]
                    # Prove source vertex order and normalized geometry match the
                    # existing NRU family, not just its number of vertices.
                    expected=((verts*np.asarray(info["ratio"])-np.asarray(info["center"]))/info["radius"]).astype("<f4")
                    stored=np.frombuffer(raw,dtype="<f4",count=3*nv,offset=12).reshape(nv,3)
                    stored_faces=np.frombuffer(raw,dtype="<u4",count=3*nf,offset=12+12*nv).reshape(nf,3)
                    assert expected.shape==(nv,3) and np.array_equal(expected,stored) and np.array_equal(faces,stored_faces),str(gp)
                    uv=src.get("uv",[])
                    if not len(uv):
                        # Native bridge assigns (0,0) to un-authored mesh UV.
                        uv=np.zeros((nv,2),dtype=np.float32);uv_missing.append(fid)
                    uv=np.asarray(uv,dtype="<f4")
                    assert uv.shape==(nv,2) and np.isfinite(uv).all() and np.max(np.abs(uv))<=100000,str(gp)
                    path=gp.with_suffix(".uv11")
                    path.write_bytes(struct.pack("<4sI",b"NU11",nv)+uv.tobytes())
                    uv_done[fid]=src["id"]
                assert uv_done[fid]==src["id"]
                mesh_count+=1
            else:box_count+=1
            mapping.append(learn(rel))
            mode=(mat.get("textureDetail") or tex.get("textureDetail") or {}).get("mode","auto")
            unique=mat.get("id") in ("cse_energetik_fresco","cse_personnage_facade")
            flags.append((0 if mode=="preserve" else 1)|(2 if unique else 0))
        else:
            mapping.append(0);flags.append(0)
            if rel:unsupported.append(o["id"])
    dst=a.compiled/"image011.nri"
    with dst.open("wb") as f:
        f.write(struct.pack("<4sIII",b"NRI0",len(mapping),len(images),len(patches)))
        for x in patches:f.write(x)
        for levels in images:
            for size,ids in levels:f.write(struct.pack("<I",size));f.write(struct.pack("<"+"I"*len(ids),*ids))
        f.write(struct.pack("<"+"I"*len(mapping),*mapping))
    (a.compiled/"texture011.map").write_bytes(struct.pack("<4sI",b"NM11",len(flags))+bytes(flags))
    report=dict(revision=manifest["revision"],textured_box_instances=box_count,textured_mesh_instances=mesh_count,uv_families=len(uv_done),families_with_native_zero_uv=uv_missing,unique_images=len(images),unique_patches=len(patches),patch_references=sum(len(ids) for levels in images for _,ids in levels),bytes=dst.stat().st_size,unsupported_image_meshes=unsupported,scope="Authored imageFile RGB, original mesh UV and native box UV scale; not procedural PBR or native lighting.")
    (a.compiled/"image011.json").write_text(json.dumps(report,indent=2))
    print(json.dumps(report,indent=2))
if __name__=="__main__":main()
