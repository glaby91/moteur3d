"""Compare non-anchor camera views against held-out Cycles references.
Render baseline NRU029 and stronger angular-confidence candidate without adding held-out images to viewer.
"""
import argparse,json,threading,functools,shutil
from http.server import ThreadingHTTPServer,SimpleHTTPRequestHandler
from pathlib import Path
import numpy as np
from PIL import Image
from playwright.sync_api import sync_playwright
from compose_shell026 import channels,get
from pack_angular029 import srgb
from test_freecam029 import compare

def run(root,masters,out,candidate):
    out.mkdir(parents=True,exist_ok=False)
    m=json.loads((root/"angular/manifest.json").read_text())
    if len(m["views"])!=26:raise ValueError("not full runtime angular bank")
    paths=sorted(masters.glob("*/manifest.json"));refs=[]
    if len(paths)!=3:raise ValueError("missing held-out references")
    for p in paths:
        v=json.loads(p.read_text());i=v["view"]
        ch=channels(p.parent/"radiance.exr")
        rgb=get(ch,["Combined"],"RGB")[2::4,2::4];alpha=get(ch,["Combined"],"A")[2::4,2::4]
        png=np.dstack((srgb(rgb),np.rint(np.clip(alpha,0,1)*255).astype(np.uint8)))
        ref=out/f"reference-{i}.png";Image.fromarray(png).save(ref);refs.append((i,[v["yaw"],v["pitch"],v["distance"]],ref))
    shutil.copyfile(candidate,root/"candidate.html")
    server=ThreadingHTTPServer(("127.0.0.1",0),functools.partial(SimpleHTTPRequestHandler,directory=str(root.resolve())))
    threading.Thread(target=server.serve_forever,daemon=True).start()
    try:
        results={}
        with sync_playwright() as pw:
            browser=pw.chromium.launch(headless=True,args=["--no-sandbox","--disable-dev-shm-usage","--use-gl=angle","--use-angle=swiftshader","--enable-unsafe-swiftshader"])
            for label,file in [("baseline","index.html"),("candidate","candidate.html")]:
                page=browser.new_page(viewport={"width":960,"height":540},device_scale_factor=1)
                errors=[];page.on("pageerror",lambda e:errors.append(str(e)))
                page.goto(f"http://127.0.0.1:{server.server_port}/{file}",timeout=120000)
                page.wait_for_function("window.NRU !== undefined",timeout=240000)
                if not page.evaluate("window.NRU.ready"):raise RuntimeError(page.evaluate("window.NRU.error"))
                page.evaluate("document.querySelector('#hud').style.display='none'")
                values=[]
                for i,pose,ref in refs:
                    page.evaluate("v=>window.NRU.setCamera(...v)",pose)
                    path=out/f"{label}-{i}.png";page.screenshot(path=str(path),timeout=120000)
                    if page.evaluate("window.NRU.gl.getError()"):raise RuntimeError("GL error")
                    mae=compare(path,ref);values.append(dict(view=i,pose=pose,mean_abs_rgb_error=mae))
                    print("NRU032 heldout",label,i,mae,flush=True)
                if errors:raise RuntimeError(str(errors))
                results[label]=values;page.close()
            browser.close()
        averages={k:float(np.mean([x["mean_abs_rgb_error"] for x in v])) for k,v in results.items()}
        selected=min(averages,key=averages.get)
        (out/"report.json").write_text(json.dumps(dict(heldout=True,results=results,averages=averages,selected=selected,scope="three independent non-anchor Cycles references; selection based on mean RGB error, manual visual review still required"),indent=2))
        print("NRU032 held-out results",json.dumps(averages),selected,flush=True)
    finally:server.shutdown()

if __name__=="__main__":
    p=argparse.ArgumentParser()
    for name in ("root","masters","out","candidate"):p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args();run(a.root,a.masters,a.out,a.candidate)
