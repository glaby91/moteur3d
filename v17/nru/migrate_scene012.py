#!/usr/bin/env python3
"""Migrate NRU011 immutable learned assets to V17.650. Exact geometry matching only.
New families use exact geometric fallback; never reuse an old family by ID alone."""
import argparse,collections,hashlib,json,math,struct,fractions
from pathlib import Path
import numpy as np
import baseline002 as base

def put(f,fmt,*v):f.write(struct.pack("<"+fmt,*v))
def mesh_bytes(v,f):return struct.pack("<4sII",b"NRG4",len(v),len(f))+np.asarray(v,dtype="<f4").tobytes()+np.asarray(f,dtype="<u4").tobytes()
def digest(b):return hashlib.sha256(b).hexdigest()
def main():
    p=argparse.ArgumentParser();p.add_argument("manifest",type=Path);p.add_argument("compiled",type=Path);a=p.parse_args()
    root=a.manifest.resolve().parent
    old=json.loads((a.compiled/"report.json").read_text())
    assert old["revision"]=="V17.648"
    rev,groups,instances,types=base.catalogue(a.manifest)
    assert rev=="V17.650"
    fam=json.loads((a.compiled/"families.json").read_text());old_count=len(fam)
    old_objs=json.loads((a.compiled/"objects.json").read_text())
    old_by_id={o["id"]:o for o in old_objs}
    index=collections.defaultdict(list)
    for r in fam:
        r["instances"]=0
        key=(r["kind"],tuple(r["ratio"]),digest((a.compiled/"families"/f'{r["id"]:05d}.geo').read_bytes()) if r["kind"]!="box" else "")
        index[key].append(r["id"])
    family_ids={};reused=0;new=0
    used=set()
    # Do not assign one family to different source mesh IDs: UVs can differ.
    for key,g in sorted(groups.items(),key=lambda x:x[0]):
        kind=g["mesh"]["type"];ratio=[float(fractions.Fraction(x)) for x in key[1]]
        v,f,center,radius=base.geometry(g["mesh"],ratio)
        raw=mesh_bytes(v,f)
        lookup=(kind,tuple(ratio),digest(raw) if kind!="box" else "")
        opts=[i for i in index[lookup] if i not in used and fam[i]["center"]==center and fam[i]["radius"]==radius]
        preferred={old_by_id[x]["family"] for x in g["ids"] if x in old_by_id}
        opts=sorted(opts,key=lambda i:(i not in preferred,i))
        if opts:
            fid=opts[0];reused+=1
        else:
            fid=len(fam);new+=1
            r=dict(id=fid,mode=0 if kind=="box" else 3,kind=kind,ratio=ratio,center=center,radius=radius,model=-1,instances=0,triangles=len(f))
            fam.append(r)
            if kind!="box":(a.compiled/"families"/f"{fid:05d}.geo").write_bytes(raw)
        used.add(fid);fam[fid]["instances"]=len(g["ids"]);family_ids[key]=fid
    mats={};cams={}
    manifest=json.loads(a.manifest.read_text(encoding="utf-8-sig"))
    files={a.manifest.name:digest(a.manifest.read_bytes())}
    for sec in manifest["sectors"]:
        for kind,rels in sec.items():
            if kind not in ("geometry","instances","materials","pbr","lighting","cameras","environment") or not isinstance(rels,list):continue
            for rel in rels:
                path=(root/rel).resolve();assert path.is_relative_to(root)
                raw=path.read_bytes();files[rel]=digest(raw);doc=json.loads(raw)
                if kind=="materials":
                    for m in doc.get("materials",[]):mats[m["id"]]=m
                elif kind=="cameras":
                    for c in doc.get("cameras",[]):cams[c["id"]]=c
                elif kind=="pbr":
                    for t in doc.get("sets",[]):
                        rel_img=t.get("imageFile")
                        if rel_img:
                            path=(root/rel_img).resolve();assert path.is_relative_to(root);files[rel_img]=digest(path.read_bytes())
    objects=[]
    with (a.compiled/"scene.nru").open("wb") as out:
        out.write(b"NRS4");put(out,"III",len(fam),len(instances),len(cams))
        for rec in fam:put(out,"Iii7f",rec["id"],rec["mode"],rec["model"],*rec["ratio"],*rec["center"],rec["radius"])
        for ident,inst in sorted(instances.items()):
            fid=family_ids[inst["family"]];rec=fam[fid];mat=mats.get(inst["material"],{})
            trans=float(mat.get("transmission",0) or 0)
            rotation=float(inst.get("rotationY",0) or 0) if rec["kind"] in ("box","triangle_mesh") else 0.
            rgb=0
            raw=mat.get("baseColor",[.6,.6,.6])
            if len(raw)!=3:raw=[.6,.6,.6]
            for x in raw:rgb=(rgb<<8)|round(255*max(0,min(1,float(x)))**(1/2.2))
            opacity=max(16,min(255,round(255*(1-max(0,min(1,trans))))))
            put(out,"I5fIB",fid,*inst["position"],inst["scale"],rotation,rgb,opacity)
            objects.append(dict(id=ident,family=fid,material=inst["material"],opacity=opacity,position=inst["position"],scale=inst["scale"],rotationY=rotation))
        for name,cam in sorted(cams.items()):
            tag=name.encode("utf-8");assert len(tag)<=255
            put(out,"B",len(tag));out.write(tag);put(out,"7f",*cam["position"],*cam["target"],float(cam.get("fovDegrees",70)))
    report=dict(revision=rev,instances=len(objects),families=len(fam),active_families=len(used),reused_families=reused,new_families=new,camera_count=len(cams),types=types,old_families=old_count)
    for name,value in (("report.json",report),("families.json",fam),("objects.json",objects),("source012.json",dict(revision=rev,files=files))):
        (a.compiled/name).write_text(json.dumps(value,indent=2))
    # Color bank uses family + image IDs. Relearn after texture index migration.
    for name in ("color011.nrc","image011.nri","texture011.map"):
        (a.compiled/name).unlink(missing_ok=True)
    print(json.dumps(report,indent=2))
if __name__=="__main__":main()
