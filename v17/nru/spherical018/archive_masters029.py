"""Preserve original successful Actions artifacts in an unpublished draft release.
No source recomputation, no publicly published release, no replacement of existing bytes.
"""
import argparse,hashlib,json,subprocess,tempfile,zipfile
from pathlib import Path

REPO="glaby91/moteur3d"
TAG="nru-master-bank-027-029-v1"

def gh(*args):
    return subprocess.check_output(["gh",*args],text=True)

def archive(run, prefix, expected):
    listing=json.loads(gh("api",f"repos/{REPO}/actions/runs/{run}/artifacts?per_page=100"))
    selected=[a for a in listing["artifacts"] if any(a["name"].startswith(p) for p in prefix)]
    if len(selected)!=expected or any(a["expired"] for a in selected):raise ValueError(f"source artifacts incomplete: {len(selected)}/{expected} for {run}")
    release=json.loads(gh("release","view",TAG,"--repo",REPO,"--json","isDraft,assets"))
    if not release["isDraft"]:raise RuntimeError("refusing to alter a published release")
    existing={a["name"] for a in release["assets"]};report=[]
    with tempfile.TemporaryDirectory() as d:
        for a in sorted(selected,key=lambda a:a["name"]):
            name=f'{run}-{a["name"]}.zip';p=Path(d)/name
            with p.open("wb") as fd:
                subprocess.run(["gh","api",f'repos/{REPO}/actions/artifacts/{a["id"]}/zip'],stdout=fd,check=True)
            if not zipfile.is_zipfile(p):raise ValueError("not a ZIP: "+name)
            with p.open("rb") as f:sha=hashlib.file_digest(f,"sha256").hexdigest()
            digest=a.get("digest")
            if digest and digest!=f"sha256:{sha}":raise ValueError("artifact SHA256 mismatch "+name)
            if name in existing:
                # Don't overwrite: confirm the previously archived bytes are identical.
                old=Path(d)/"old";old.mkdir(exist_ok=True)
                subprocess.run(["gh","release","download",TAG,"--repo",REPO,"--pattern",name,"--dir",str(old),"--clobber"],check=True)
                with (old/name).open("rb") as f:oldsha=hashlib.file_digest(f,"sha256").hexdigest()
                (old/name).unlink()
                if oldsha!=sha:raise ValueError("existing archived master differs "+name)
            else:subprocess.run(["gh","release","upload",TAG,str(p),"--repo",REPO],check=True)
            report.append(dict(run=run,source_id=a["id"],name=name,sha256=sha,bytes=p.stat().st_size))
            p.unlink();print("ARCHIVE verified",name,sha,flush=True)
        index=Path(d)/f"manifest-{run}.json";index.write_text(json.dumps(report,indent=2))
        if index.name not in existing:subprocess.run(["gh","release","upload",TAG,str(index),"--repo",REPO],check=True)

if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--run",type=int,required=True);p.add_argument("--prefix",action="append",required=True);p.add_argument("--expected",type=int,required=True);a=p.parse_args()
    archive(a.run,a.prefix,a.expected)
