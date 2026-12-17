"""Headless viewer validation. Synthetic fixture is only a shader/camera smoke;
real mode requires the authored 620-facet bank and never substitutes the fixture.
"""
import argparse,json,threading,hashlib,functools,shutil
from http.server import ThreadingHTTPServer,SimpleHTTPRequestHandler
from pathlib import Path
import numpy as np
from PIL import Image
from playwright.sync_api import sync_playwright

def fixture(root,viewer):
    root.mkdir(parents=True,exist_ok=False)
    grid=np.linspace(-.9,.9,45)
    u,v=np.meshgrid(grid,grid)
    rows=[]
    for axis in range(3):
        for sign in (-1,1):
            p=np.empty((u.size,3));n=np.zeros_like(p)
            p[:,axis]=sign;n[:,axis]=sign
            p[:,(axis+1)%3]=u.ravel();p[:,(axis+2)%3]=v.ravel()
            rows.append(np.column_stack((p,n,np.tile([.7,.45,.2],(len(p),1)),np.full(len(p),.1),np.full(len(p),.85),np.full(len(p),.035),np.zeros(len(p)))))
    pts=np.concatenate(rows).astype("<f4");pts.tofile(root/"points.bin")
    h,w=16,32;atlas=np.ones((h,6*w,4),dtype="<f2")
    for i in range(6):atlas[:,i*w:(i+1)*w,:3]=np.array([.3,.7,1.3])*(.6+i*.15)
    atlas.tofile(root/"light.bin")
    np.array([[0,0,0,1.8],[1,0,0,0]],dtype="<f4").tofile(root/"shells.bin")
    (root/"manifest.json").write_text(json.dumps(dict(schema="NRU028-webgl-point-v1",points=len(pts),facets=1,shells=1,probes=6,radius=1.8,atlas_width=6*w,atlas_height=h,probe_width=w,probe_height=h,atlas_columns=6)))
    shutil.copyfile(viewer,root/"index.html")

def check(root,out,synthetic):
    out.mkdir(parents=True,exist_ok=False)
    m=json.loads((root/"manifest.json").read_text())
    if not synthetic and (m["facets"]!=620 or m["shells"]!=620 or m["probes"]!=3720):raise ValueError("not complete authored geode")
    server=ThreadingHTTPServer(("127.0.0.1",0),functools.partial(SimpleHTTPRequestHandler,directory=str(root.resolve())))
    threading.Thread(target=server.serve_forever,daemon=True).start()
    try:
        with sync_playwright() as pw:
            browser=pw.chromium.launch(headless=True,args=["--no-sandbox","--disable-dev-shm-usage","--use-gl=angle","--use-angle=swiftshader","--enable-unsafe-swiftshader"])
            page=browser.new_page(viewport={"width":960,"height":540},device_scale_factor=1)
            errors=[];page.on("pageerror",lambda e:errors.append(str(e)))
            page.goto(f"http://127.0.0.1:{server.server_port}/index.html",timeout=120000)
            page.wait_for_function("window.NRU !== undefined",timeout=240000)
            ready=page.evaluate("window.NRU.ready")
            if not ready:raise RuntimeError(page.evaluate("window.NRU.error"))
            page.evaluate("document.querySelector('#hud').style.display='none'")
            report=[]
            for i,(yaw,pitch,distance) in enumerate([(0,.12,3.1),(1.05,.12,3.1),(2.1,.12,3.1),(3.14,.12,3.1),(-1.05,.48,2.4),(0,.12,1.7)]):
                page.evaluate("v=>window.NRU.setCamera(...v)",[yaw,pitch,distance])
                err=page.evaluate("window.NRU.gl.getError()")
                if err:raise RuntimeError("GL error "+str(err))
                path=out/f"view-{i:02d}.png";page.screenshot(path=str(path),timeout=120000)
                im=np.asarray(Image.open(path).convert("RGB"))
                bg=im[0,0].astype(int)
                coverage=float(np.mean(np.max(np.abs(im.astype(int)-bg),axis=-1)>5))
                if coverage<.01 or coverage>.98:raise ValueError("invalid view coverage "+str(coverage))
                report.append(dict(view=i,yaw=yaw,pitch=pitch,distance=distance,coverage=coverage,sha256=hashlib.sha256(im.tobytes()).hexdigest()))
            if len({r["sha256"] for r in report})<len(report) or errors:raise ValueError("camera did not change / page errors "+str(errors))
            page.evaluate("document.querySelector('#mode').value='2';window.NRU.render();window.NRU.gl.finish()")
            page.screenshot(path=str(out/"normal-view.png"),timeout=120000)
            browser.close()
        (out/"report.json").write_text(json.dumps(dict(synthetic=synthetic,points=m["points"],views=report,scope="browser software WebGL; no performance or artistic certification"),indent=2))
        print("NRU028 VIEW TEST",json.dumps(report),flush=True)
    finally:server.shutdown()

if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--root",type=Path,required=True);p.add_argument("--out",type=Path,required=True);p.add_argument("--viewer",type=Path);p.add_argument("--synthetic",action="store_true");a=p.parse_args()
    if a.synthetic:fixture(a.root,a.viewer)
    check(a.root,a.out,a.synthetic)
