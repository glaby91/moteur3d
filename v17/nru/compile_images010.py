#!/usr/bin/env python3
"""Learn exact shared 8x8 RGB image patches from authored imageFile assets.
This is image albedo on analytic box faces only, not the native procedural PBR.
No fabricated textures and no replacement of unsupported meshes.
"""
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
    mats={};sets={}
    for sector in manifest["sectors"]:
        for kind,field,target in (("materials","materials",mats),("pbr","sets",sets)):
            for rel in sector.get(kind,[]):
                path=(root/rel).resolve();assert path.is_relative_to(root)
                for x in json.loads(path.read_text(encoding="utf-8-sig")).get(field,[]):
                    k=x["id"];assert k not in target or target[k]==x
                    target[k]=x
    patches=[];patch_ids={};image_ids={};images=[];mapping=[];unsupported=[]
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
        if rel and kind=="box":mapping.append(learn(rel))
        else:
            mapping.append(0)
            if rel:unsupported.append(o["id"])
    dst=a.compiled/"image010.nri"
    with dst.open("wb") as f:
        f.write(struct.pack("<4sIII",b"NRI0",len(mapping),len(images),len(patches)))
        for x in patches:f.write(x)
        for levels in images:
            for size,ids in levels:f.write(struct.pack("<I",size));f.write(struct.pack("<"+"I"*len(ids),*ids))
        f.write(struct.pack("<"+"I"*len(mapping),*mapping))
    report=dict(revision=manifest["revision"],textured_box_instances=sum(bool(x) for x in mapping),unique_images=len(images),unique_patches=len(patches),patch_references=sum(len(ids) for levels in images for _,ids in levels),bytes=dst.stat().st_size,unsupported_image_meshes=unsupported,scope="Authored imageFile RGB, full image per analytic box face; not procedural PBR or native lighting.")
    (a.compiled/"image010.json").write_text(json.dumps(report,indent=2))
    print(json.dumps(report,indent=2))
if __name__=="__main__":main()
