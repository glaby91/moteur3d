"""Pack the independently acquired angular HDR masters as point-selected playback layers.
No triangle data; the alpha channel holds linear camera-axis depth, 0 means no valid surface.
The native 32-bit EXR masters remain immutable.
"""
import argparse,json,math,shutil
from pathlib import Path
import numpy as np
from PIL import Image
from compose_shell026 import channels,get

def srgb(rgb):
    rgb=np.maximum(rgb,0);rgb=rgb/(1+rgb)
    return np.rint(np.clip(np.where(rgb<=.0031308,12.92*rgb,1.055*rgb**(1/2.4)-.055),0,1)*255).astype(np.uint8)

def pack(root,base,output,refs,step,pilot=False):
    if step not in (2,4,8):raise ValueError("supported pixel strides 2/4/8")
    if output.exists():raise FileExistsError(output)
    shutil.copytree(base,output)
    layers=output/"angular";layers.mkdir();refs.mkdir(parents=True,exist_ok=False)
    m=json.loads((base/"manifest.json").read_text());center=np.asarray(m["center_world"]);views=[]
    paths=sorted(root.glob("*/manifest.json"))
    if len(paths)!=(4 if pilot else 26):raise ValueError("incomplete angular master bank "+str(len(paths)))
    seen=set()
    for path in paths:
        v=json.loads(path.read_text());i=v["view"]
        if i in seen or v["facets"]!=620 or not np.allclose(v["center_world"],center) or not math.isclose(v["radius"],m["radius"],rel_tol=1e-6):raise ValueError("inconsistent angular capture "+str(i))
        seen.add(i);w,h=v["width"],v["height"]
        if w!=h or w%step or w!=4096:raise ValueError("not a native 4K master")
        ch=channels(path.parent/"radiance.exr")
        rgb=get(ch,["Combined"],"RGB")[step//2::step,step//2::step]
        alpha=get(ch,["Combined"],"A")[step//2::step,step//2::step]
        pos=get(ch,["Position"],"XYZ")[step//2::step,step//2::step]
        z=(pos-center-np.asarray(v["eye"]))@np.asarray(v["forward"])
        valid=(alpha>.99)&np.isfinite(z)&(z>.025)&(z<65504)&np.isfinite(rgb).all(axis=-1)
        if valid.mean()<.05:raise ValueError("empty angular radiance")
        buf=np.zeros((h//step,w//step,4),dtype="<f2")
        buf[valid,:3]=np.clip(rgb[valid],0,65504).astype(np.float16);buf[valid,3]=z[valid].astype(np.float16)
        name=f"view-{i:02d}.bin";buf.tofile(layers/name)
        png=np.dstack((srgb(buf[...,:3].astype(np.float32)),np.where(valid,255,0).astype(np.uint8)))
        Image.fromarray(png).save(refs/f"reference-{i:02d}.png")
        views.append(dict(view=i,file=name,yaw=v["yaw"],pitch=v["pitch"],distance=v["distance"],eye=v["eye"],forward=v["forward"],right=v["right"],up=v["up"],coverage=float(valid.mean())))
        print("NRU029 layer",i,"valid",int(valid.sum()),flush=True)
    if seen!=(set((0,4,7,9)) if pilot else set(range(26))):raise ValueError("missing angular capture")
    (layers/"manifest.json").write_text(json.dumps(dict(schema="NRU029-radiance-v1",side=4096//step,master_side=4096,sample_factor=step*step,views=sorted(views,key=lambda v:v["view"]),pilot=pilot,format="RGBA16F; radiance RGB, camera depth A"),indent=2))
if __name__=="__main__":
    p=argparse.ArgumentParser()
    for name in ("root","base","output","refs"):p.add_argument("--"+name,type=Path,required=True)
    p.add_argument("--step",type=int,default=4);p.add_argument("--pilot",action="store_true");a=p.parse_args();pack(a.root,a.base,a.output,a.refs,a.step,a.pilot)
