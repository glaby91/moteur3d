"""NRU029 quality regression. Anchor references are genuine Cycles captures in real mode.
Synthetic mode verifies texture projection/depth and shaders only.
"""
import argparse,json,threading,hashlib,functools,shutil,math,os
from http.server import ThreadingHTTPServer,SimpleHTTPRequestHandler
from pathlib import Path
import numpy as np
from PIL import Image
from playwright.sync_api import sync_playwright
from test_freecam028 import fixture

def synthetic(root,refs,viewer):
    fixture(root,viewer);refs.mkdir(parents=True)
    angular=root/"angular";angular.mkdir();side=128;views=[]
    y,x=np.mgrid[0:side,0:side];u=(x+.5)/side*2-1;v=1-(y+.5)/side*2
    for i,yaw in enumerate([0,math.pi/2,math.pi,3*math.pi/2]):
        pitch=.12;d=np.array([math.sin(yaw)*math.cos(pitch),math.sin(pitch),math.cos(yaw)*math.cos(pitch)])
        eye=d*1.8*2.4;f=-d;r=np.cross(f,[0,1,0]);r/=np.linalg.norm(r);up=np.cross(r,f)
        ray=f+u[...,None]*r/math.sqrt(3)+v[...,None]*up/math.sqrt(3)
        with np.errstate(divide="ignore",invalid="ignore"):
            ts=np.sort(np.stack(((-1-eye)/ray,(1-eye)/ray)),axis=0)
        near=np.max(ts[0],axis=-1);far=np.min(ts[1],axis=-1);valid=(far>=near)&(near>0)
        buf=np.zeros((side,side,4),"<f2");c=np.array([1.2,.12,.02]);buf[valid,:3]=c;buf[valid,3]=near[valid]
        file=f"view-{i:02d}.bin";buf.tofile(angular/file)
        rgb=c/(1+c);rgb=np.rint((1.055*rgb**(1/2.4)-.055)*255).astype(np.uint8)
        png=np.zeros((side,side,4),np.uint8);png[valid,:3]=rgb;png[valid,3]=255
        Image.fromarray(png).save(refs/f"reference-{i:02d}.png")
        views.append(dict(view=i,file=file,yaw=yaw,pitch=pitch,distance=2.4,eye=eye.tolist(),forward=f.tolist(),right=r.tolist(),up=up.tolist()))
    (angular/"manifest.json").write_text(json.dumps(dict(schema="NRU029-radiance-v1",side=side,views=views)))

def compare(path,ref):
    rendered=np.asarray(Image.open(path).convert("RGB"),dtype=np.int16);h,w=rendered.shape[:2]
    ref=np.asarray(Image.open(ref).convert("RGBA").resize((h,h),Image.Resampling.NEAREST))
    # Square capture occupies the central h x h pixels in the horizontal viewport.
    rgb=rendered[:,(w-h)//2:(w-h)//2+h,:]
    mask=ref[...,3]==255
    for dy,dx in ((1,0),(-1,0),(0,1),(0,-1),(2,0),(-2,0),(0,2),(0,-2)):
        mask &= np.roll(ref[...,3]==255,(dy,dx),(0,1))
    if mask.sum()<100:raise ValueError("empty reference")
    return float(np.mean(np.abs(rgb[mask]-ref[...,:3][mask].astype(np.int16))))

def check(root,refs,out,synthetic_mode,pilot=False):
    out.mkdir(parents=True,exist_ok=False)
    m=json.loads((root/"manifest.json").read_text());a=json.loads((root/"angular/manifest.json").read_text())
    if not synthetic_mode and (m["facets"]!=620 or m["probes"]!=3720 or len(a["views"])!=(4 if pilot else 26)):raise ValueError("not complete authored data")
    server=ThreadingHTTPServer(("127.0.0.1",0),functools.partial(SimpleHTTPRequestHandler,directory=str(root.resolve())))
    threading.Thread(target=server.serve_forever,daemon=True).start()
    try:
        with sync_playwright() as pw:
            extra={"executable_path":os.environ["NRU_BROWSER"]} if "NRU_BROWSER" in os.environ else {}
            browser=pw.chromium.launch(headless=True,args=["--no-sandbox","--disable-dev-shm-usage","--use-gl=angle","--use-angle=swiftshader","--enable-unsafe-swiftshader"],**extra)
            page=browser.new_page(viewport={"width":960,"height":540},device_scale_factor=1)
            errors=[];page.on("pageerror",lambda e:errors.append(str(e)))
            page.goto(f"http://127.0.0.1:{server.server_port}/index.html",timeout=120000)
            page.wait_for_function("window.NRU !== undefined",timeout=240000)
            if not page.evaluate("window.NRU.ready"):raise RuntimeError(page.evaluate("window.NRU.error"))
            page.evaluate("document.querySelector('#hud').style.display='none'")
            report=[]
            for index in ([0,1] if synthetic_mode or pilot else [0,3,6,12,18]):
                v=a["views"][index];idx=v["view"];pose=[v["yaw"],v["pitch"],v["distance"]]
                page.evaluate("v=>window.NRU.setCamera(...v)",pose)
                row={"anchor":idx,"pose":pose,"loaded":page.evaluate("window.NRU.activeLayers()")}
                if idx not in row["loaded"]:raise RuntimeError("nearest capture not loaded")
                for mode,label in [(3,"hybrid"),(0,"shell"),(4,"radiance")]:
                    page.evaluate("mode=>{document.querySelector('#mode').value=String(mode);window.NRU.render();window.NRU.gl.finish()}",mode)
                    path=out/f"{label}-{idx:02d}.png";page.screenshot(path=str(path),timeout=120000)
                    if page.evaluate("window.NRU.gl.getError()"):raise RuntimeError("GL error")
                    row[label+"_mae"]=compare(path,refs/f"reference-{idx:02d}.png")
                report.append(row);print("NRU029 quality",json.dumps(row),flush=True)
            page.evaluate("document.querySelector('#mode').value='3'")
            for i,pose in enumerate([(0.26,.12,2.4),(1.05,.42,1.7),(-1.35,-.3,3.3)]):
                page.evaluate("v=>window.NRU.setCamera(...v)",pose)
                path=out/f"intermediate-{i}.png";page.screenshot(path=str(path),timeout=120000)
                im=np.asarray(Image.open(path).convert("RGB"));coverage=float(np.mean(np.max(np.abs(im.astype(int)-im[0,0].astype(int)),axis=-1)>5))
                if coverage<.01 or coverage>.98:raise ValueError("invalid intermediate view")
                if page.evaluate("window.NRU.gl.getError()"):raise RuntimeError("GL error")
            if errors:raise RuntimeError(str(errors))
            browser.close()
        (out/"report.json").write_text(json.dumps(dict(synthetic=synthetic_mode,pilot=pilot,anchors=report,mean_shell_mae=float(np.mean([r["shell_mae"] for r in report])),mean_hybrid_mae=float(np.mean([r["hybrid_mae"] for r in report])),scope="anchor RGB error against reduced reference, not validation of arbitrary intermediate reflections"),indent=2))
        if synthetic_mode and not report[0]["hybrid_mae"]<report[0]["shell_mae"]:raise ValueError("synthetic projection did not improve anchor")
    finally:server.shutdown()

if __name__=="__main__":
    p=argparse.ArgumentParser()
    for name in ("root","refs","out"):p.add_argument("--"+name,type=Path,required=True)
    p.add_argument("--viewer",type=Path);p.add_argument("--synthetic",action="store_true");p.add_argument("--pilot",action="store_true");a=p.parse_args()
    if a.synthetic:synthetic(a.root,a.refs,a.viewer)
    check(a.root,a.refs,a.out,a.synthetic,a.pilot)
