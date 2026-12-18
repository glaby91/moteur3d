"""NRU038 local production archive: validate one master, preserve native EXR data.
No publication or scene simulation is performed here. The zip is immutable.
"""
import argparse,contextlib,io,json,zipfile
from pathlib import Path
from master_sphere038 import verify
from master_queue038 import read,digest

def archive(bank,job,out,report_path):
    j=read(job);p=j["profile"];m=read(bank/j["asset"]/"manifest.json")
    if len(list(bank.rglob("manifest.json")))!=1:raise ValueError("archive requires one master only")
    if m["asset"]!=j["asset"] or m["source_asset_sha256"]!=j["asset_source_sha256"] or not m["complete"]:raise ValueError("wrong or incomplete source master")
    if (m["face_side"],m["tile_side"],m["samples"],len(m["views"]))!=(p["face_side"],p["tile_side"],p["samples"],p["expected_tiles"]):raise ValueError("profile mismatch")
    if out.exists() or report_path.exists():raise FileExistsError("immutable archive/report already exists")
    # Reuse the verifier's count rather than decode the HDR layers twice.
    capture=io.StringIO()
    with contextlib.redirect_stdout(capture):verify(bank,1)
    result=capture.getvalue().strip()
    print(result,flush=True)
    stats=json.loads(result.split("NRU027 intrinsic validation ",1)[1])
    opaque=stats["opaque_samples"]
    if stats["assets"]!=1 or stats["tiles"]!=p["expected_tiles"] or opaque<=0:raise ValueError("coverage verification failed")
    desc=m["settings"]["descriptor"]
    files=m["settings"]["textures"]
    warning=None
    if not files and desc.get("pattern") not in (None,"solid"):
        warning="Source PBR has a procedural recipe but no image files; current Blender material importer preserves base color/roughness/metallic, not the procedural microtexture."
    report=dict(j,verified=True,validation_opaque_samples=opaque,tiles=len(m["views"]),
        native_hdr_bytes=sum(v["bytes"] for v in m["views"]),elapsed_acquisition_s=m["seconds"],
        fingerprint=m["fingerprint"],source_scene_sha256="2f5f2990efca10afc66e685f12ac6be2ae5aaaddc6988ac754087f671bd78162",
        execution="local Blender "+m["settings"]["blender"]+"; verified with OpenEXR",
        material_limitation=warning)
    out.parent.mkdir(parents=True,exist_ok=True)
    tmp=out.with_suffix(".tmp.zip")
    try:
        with zipfile.ZipFile(tmp,"w",compression=zipfile.ZIP_STORED,allowZip64=True) as z:
            for path in sorted(bank.rglob("*")):
                if path.is_file():z.write(path,path.relative_to(bank))
            z.writestr("acquisition-report.json",json.dumps(report,indent=2))
        with zipfile.ZipFile(tmp) as z:
            if z.testzip() is not None:raise ValueError("ZIP CRC mismatch")
        tmp.replace(out)
    finally:
        tmp.unlink(missing_ok=True)
    report.update(archive_sha256=digest(out),archive_bytes=out.stat().st_size)
    report_path.write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))

if __name__=="__main__":
    p=argparse.ArgumentParser()
    for k in ("bank","job","out","report"):p.add_argument("--"+k,type=Path,required=True)
    a=p.parse_args();archive(a.bank,a.job,a.out,a.report)
