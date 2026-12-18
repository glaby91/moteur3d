"""NRU037 reusable object assemblies. Keep per-placement lighting separate.
Exact rigid yaw/translation matching of multi-sphere assemblies; singleton objects
already use the reusable spherical master directly. No shape substitutions.
"""
import argparse,json,math,hashlib
from collections import Counter,defaultdict
from pathlib import Path
import numpy as np
from scene_instances037 import yaw_matrix

def canonical(children):
    # Deterministic reference: prefer a least-frequent shared master, then test its occurrences.
    counts=Counter(c["master"] for c in children)
    key=min(counts,key=lambda k:(counts[k],k))
    best=None
    t=np.asarray([c["translation_m"] for c in children]);centers=np.asarray([c["sphere_center_m"] for c in children])
    matrices=np.asarray([c["transform_3x3"] for c in children]);radii=np.asarray([c["sphere_radius_m"] for c in children])
    # A matrix column points along the physically transformed X axis (positive scale).
    for j,c in enumerate(children):
        if c["master"]!=key:continue
        origin=centers[j];yaw=math.atan2(-matrices[j,2,0],matrices[j,0,0]);R=yaw_matrix(yaw)
        local=np.column_stack(((centers-origin)@R,(t-origin)@R,(R.T@matrices).reshape(-1,9),radii))
        q=np.rint(local*1e6).astype(np.int64)
        ids=sorted(range(len(children)),key=lambda i:(children[i]["master"],*q[i].tolist()))
        h=hashlib.sha256()
        for i in ids:
            h.update(children[i]["master"].encode());h.update(q[i].astype("<i8").tobytes())
        sig=h.hexdigest()
        if best is None or sig<best[0]:best=(sig,origin,yaw,local[ids],ids)
    return best

def instantiate_prefabs(root,source_instances):
    """Expand only compact pose records from object templates, never master samples."""
    templates={t["prefab"]:t for t in json.loads((root/"prefabs.json").read_text())}
    objects=json.loads((root/"object-placements.json").read_text())
    source={i["instance"]:i for i in source_instances};output=[];seen=set()
    for o in objects:
        if "prefab" not in o:
            row=source[o["instance"]]
            if row["master"]!=o["master"]:raise ValueError("singleton master mismatch")
            output.append(row);seen.add(row["instance"]);continue
        R=yaw_matrix(o["yaw"]);origin=np.asarray(o["origin_m"]);children=templates[o["prefab"]]["children"]
        if len(children)!=len(o["instance_ids"]):raise ValueError("prefab child identity count")
        for c,iid in zip(children,o["instance_ids"]):
            s=source[iid]
            if c["master"]!=s["master"] or iid in seen:raise ValueError("prefab duplicate or wrong master")
            row=dict(s,transform_3x3=(R@np.asarray(c["transform_3x3"])).tolist(),
                translation_m=(R@np.asarray(c["translation_local_m"])+origin).tolist(),
                normal_3x3=(R@np.asarray(c["normal_3x3"])).tolist(),
                sphere_center_m=(R@np.asarray(c["center_local_m"])+origin).tolist(),sphere_radius_m=c["radius_m"])
            for k in ("transform_3x3","translation_m","normal_3x3","sphere_center_m","sphere_radius_m"):
                if not np.allclose(row[k],s[k],rtol=0,atol=2e-6):raise ValueError("prefab runtime mismatch "+iid)
            output.append(row);seen.add(iid)
    if len(output)!=len(source) or seen!=set(source):raise ValueError("prefab runtime omitted placements")
    return output

def build(root,out):
    instances=json.loads((root/"instances.json").read_text())
    objects=json.loads((root/"objects.json").read_text())
    source={i["instance"]:i for i in instances}
    # Prefab definitions contain only reusable master references and local transforms.
    # The original instance table stays authoritative and can be verified losslessly to tolerance.
    templates={};placements=[];candidates=defaultdict(list);max_delta=0.;tree_reuses=[]
    multi=0;single=0;total_slots=0;prefab_slots=0;template_members=defaultdict(list)
    for o in objects:
        children=[source[i] for i in o["instances"]]
        total_slots+=len(children)
        if len(children)==1:
            single+=1;c=children[0]
            placements.append(dict(object=o["object"],master=c["master"],instance=c["instance"]))
            continue
        multi+=1;sig,origin,yaw,values,ids=canonical(children)
        tid=None
        for proposal,reference in candidates[sig]:
            delta=float(np.max(np.abs(values-reference)))
            if delta<=2e-6:tid=proposal;max_delta=max(max_delta,delta);break
        if tid is None:
            tid=sig+":"+str(len(candidates[sig]));candidates[sig].append((tid,values))
            rows=[]
            for j,i in enumerate(ids):
                v=values[j];T=v[6:15].reshape(3,3)
                rows.append(dict(master=children[i]["master"],center_local_m=v[:3].tolist(),translation_local_m=v[3:6].tolist(),
                    transform_3x3=T.tolist(),normal_3x3=np.linalg.inv(T).T.tolist(),radius_m=float(v[15])))
            templates[tid]=dict(prefab=tid,children=rows);prefab_slots+=len(rows)
        template_members[tid].append(o["object"])
        # Instance IDs, and thus lighting probes, stay individually addressable.
        placements.append(dict(object=o["object"],prefab=tid,origin_m=origin.tolist(),yaw=yaw,
            instance_ids=[children[i]["instance"] for i in ids]))
    for p in placements:
        if "prefab" not in p:continue
        R=yaw_matrix(p["yaw"]);origin=np.asarray(p["origin_m"])
        for c,iid in zip(templates[p["prefab"]]["children"],p["instance_ids"]):
            s=source[iid]
            if c["master"]!=s["master"]:raise ValueError("master mismatch")
            for actual,expected in [(R@np.asarray(c["center_local_m"])+origin,s["sphere_center_m"]),
                (R@np.asarray(c["translation_local_m"])+origin,s["translation_m"]),(R@np.asarray(c["transform_3x3"]),s["transform_3x3"]),
                (R@np.asarray(c["normal_3x3"]),s["normal_3x3"]),(c["radius_m"],s["sphere_radius_m"])]:
                error=float(np.max(np.abs(np.asarray(actual)-np.asarray(expected))))
                if error>2e-6:raise ValueError("prefab reconstruction error "+iid)
                max_delta=max(max_delta,error)
    for tid,objects in template_members.items():
        if len(objects)>1 and any("garden_tree" in o for o in objects):
            tree_reuses.append(dict(prefab=tid,objects=objects,spheres=len(templates[tid]["children"])))
    out.mkdir(parents=True,exist_ok=False)
    report=dict(single_sphere_objects=single,multi_sphere_objects=multi,unique_multi_sphere_prefabs=len(templates),
        reused_multi_sphere_prefabs=sum(len(v)>1 for v in template_members.values()),reused_multi_sphere_placements=multi-len(templates),
        original_child_slots=total_slots-single,unique_prefab_child_slots=prefab_slots,
        saved_child_slots=total_slots-single-prefab_slots,max_reconstruction_error=max_delta,tree_reuses=tree_reuses)
    (out/"prefabs.json").write_text(json.dumps(list(templates.values()),separators=(",",":")))
    (out/"object-placements.json").write_text(json.dumps(placements,separators=(",",":")))
    (out/"report.json").write_text(json.dumps(report,indent=2))
    print("NRU037 prefabs",json.dumps(report),flush=True)

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("--catalogue",type=Path,required=True);p.add_argument("--out",type=Path,required=True);a=p.parse_args();build(a.catalogue,a.out)
