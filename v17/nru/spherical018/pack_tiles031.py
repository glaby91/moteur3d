"""Validate native tiled directional EXR layers and compose point-selected derivative.
The index plus unchanged tile EXRs constitutes the logical 16K/32K/64K master.
"""
import argparse,json,hashlib
from pathlib import Path
import numpy as np
from PIL import Image
from compose_shell026 import channels,get
from pack_angular029 import srgb

def run(root,out,step):
    paths=sorted(root.glob("*/manifest.json"));out.mkdir(parents=True,exist_ok=False)
    m=json.loads(paths[0].read_text());side=m["logical_side"];tile=m["core_size"];grid=side//tile
    if len(paths)!=grid*grid or tile%step:raise ValueError("incomplete tile grid")
    image=np.zeros((side//step,side//step,4),np.uint8);seen=set();index=[];opaque=0
    for p in paths:
        t=json.loads(p.read_text());i=t["tile_index"];x=t["core_x"];y=t["core_y"]
        if i in seen or x!=(i%grid)*tile or y!=(i//grid)*tile or any(t[k]!=m[k] for k in ("logical_side","core_size","view","eye","center_world","radius","samples")):raise ValueError("inconsistent native tile")
        seen.add(i);ch=channels(p.parent/"radiance.exr")
        rgb=get(ch,["Combined"],"RGB");a=get(ch,["Combined"],"A")
        if a.shape!=(t["height"],t["width"]):raise ValueError("rendered border differs from declared native dimensions")
        dx=x-t["render_x"];dy=y-t["render_y"]
        rgb=rgb[dy+step//2:dy+tile:step,dx+step//2:dx+tile:step]
        a=a[dy+step//2:dy+tile:step,dx+step//2:dx+tile:step]
        if a.shape!=(tile//step,tile//step):raise ValueError("native tile core dimension")
        q=image[y//step:(y+tile)//step,x//step:(x+tile)//step]
        q[...,:3]=srgb(rgb);q[...,3]=np.rint(np.clip(a,0,1)*255).astype(np.uint8);opaque+=int((a>.99).sum())
        with (p.parent/"radiance.exr").open("rb") as f:sha=hashlib.file_digest(f,"sha256").hexdigest()
        index.append(dict(tile=i,core=[x,y,tile,tile],render=[t["render_x"],t["render_y"],t["width"],t["height"]],sha256=sha,artifact=f"nru031-native-tile-{i}"))
    if seen!=set(range(grid*grid)) or opaque<100:raise ValueError("empty/incomplete native master")
    Image.fromarray(image).save(out/"derived.png")
    result=dict(schema="NRU031-native-angular-tiled-v1",logical_side=side,tiles=grid*grid,tile_core=tile,view=m["view"],samples=m["samples"],derived_side=side//step,derived_sampling_factor=step*step,opaque_samples=opaque,tiles_index=sorted(index,key=lambda v:v["tile"]))
    (out/"index.json").write_text(json.dumps(result,indent=2));print("NRU031 native master",json.dumps({k:v for k,v in result.items() if k!="tiles_index"}))
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--root",type=Path,required=True);p.add_argument("--out",type=Path,required=True);p.add_argument("--step",type=int,default=4);a=p.parse_args();run(a.root,a.out,a.step)
