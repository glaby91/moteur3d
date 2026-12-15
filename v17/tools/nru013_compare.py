import json,sys,pathlib
from PIL import Image,ImageChops
root,bank=map(pathlib.Path,sys.argv[1:])
report={"frames":[],"banks":[{"file":p.name,"bytes":p.stat().st_size} for p in bank.glob("*.nri3")]}
for i in range(3):
    with Image.open(root/"original"/f"dx11-{i}.png") as a:
        for mode in ("learn","reuse"):
            with Image.open(root/mode/f"dx11-{i}.png") as b:
                diff=ImageChops.difference(a.convert("RGB"),b.convert("RGB"))
                report["frames"].append(dict(frame=i,mode=mode,identical=diff.getbbox() is None))
report["identity"]=all(x["identical"] for x in report["frames"])
report["learn_log"]=(root/"learn"/"stderr.log").read_text(errors="replace")
report["reuse_log"]=(root/"reuse"/"stderr.log").read_text(errors="replace")
(root/"summary.json").write_text(json.dumps(report,indent=2))
print(json.dumps(report,indent=2))
assert report["identity"],"learned DX11 output differs from original"
if report["banks"]:
    assert "NRU013 reused" in report["reuse_log"],"persistent cache reuse not observed"
