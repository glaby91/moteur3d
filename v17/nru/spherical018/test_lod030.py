"""NRU030 image-based LOD comparison on real angular master viewer."""
import argparse,json,threading,functools
from http.server import ThreadingHTTPServer,SimpleHTTPRequestHandler
from pathlib import Path
import numpy as np
from PIL import Image
from playwright.sync_api import sync_playwright

def run(root,out):
    out.mkdir(parents=True,exist_ok=False)
    m=json.loads((root/"lod/lod.json").read_text());levels=m["levels"]
    server=ThreadingHTTPServer(("127.0.0.1",0),functools.partial(SimpleHTTPRequestHandler,directory=str(root.resolve())))
    threading.Thread(target=server.serve_forever,daemon=True).start()
    try:
        with sync_playwright() as pw:
            browser=pw.chromium.launch(headless=True,args=["--no-sandbox","--disable-dev-shm-usage","--use-gl=angle","--use-angle=swiftshader","--enable-unsafe-swiftshader"])
            page=browser.new_page(viewport={"width":960,"height":540},device_scale_factor=1)
            errors=[];page.on("pageerror",lambda e:errors.append(str(e)))
            page.goto(f"http://127.0.0.1:{server.server_port}/index.html",timeout=120000)
            page.wait_for_function("window.NRU !== undefined",timeout=240000)
            if not page.evaluate("window.NRU.ready"):raise RuntimeError(page.evaluate("window.NRU.error"))
            page.evaluate("document.querySelector('#hud').style.display='none'")
            report=[]
            for j,pose in enumerate([(0,.12,2.4),(1.05,.42,1.7),(1.57,.12,3.8)]):
                page.evaluate("v=>window.NRU.setCamera(...v)",pose)
                base=None
                for level in levels:
                    f=level["factor"];count=page.evaluate("f=>window.NRU.setLod(f)",f)
                    if count!=level["count"]:raise ValueError("wrong active point count")
                    path=out/f"view-{j}-factor-{f}.png";page.screenshot(path=str(path),timeout=120000)
                    if page.evaluate("window.NRU.gl.getError()"):raise RuntimeError("GL error")
                    rgb=np.asarray(Image.open(path).convert("RGB"),np.int16)
                    mask=np.max(np.abs(rgb-rgb[0,0]),axis=-1)>5
                    if f==16:base=(rgb,mask)
                    ref,refmask=base;union=mask|refmask;intersection=mask&refmask
                    if union.sum()<100 or mask.sum()<100:raise ValueError("empty silhouette")
                    row=dict(camera=j,pose=pose,factor=f,points=count,silhouette_iou=float(intersection.sum()/union.sum()),mean_rgb_error=float(np.mean(np.abs(rgb[union]-ref[union]))))
                    report.append(row);print("NRU030 LOD",json.dumps(row),flush=True)
            page.evaluate("()=>window.NRU.setLod('auto')");page.evaluate("()=>window.NRU.setCamera(0,.12,5)")
            auto=page.evaluate("window.NRU.getLod()")
            if auto["factor"] not in [l["factor"] for l in levels] or errors:raise RuntimeError("LOD auto or page error "+str(errors))
            browser.close()
        (out/"report.json").write_text(json.dumps(dict(results=report,auto_far=auto,scope="image differences relative to native NRU028 sampled geometry; not a measured FPS gain or absolute visual approval"),indent=2))
    finally:server.shutdown()

if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--root",type=Path,required=True);p.add_argument("--out",type=Path,required=True);a=p.parse_args();run(a.root,a.out)
