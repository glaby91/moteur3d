#!/usr/bin/env python3
"""Stage exact V17.639 and original GLSL; no generated substitute scene."""
import argparse, hashlib, json, pathlib, shutil, subprocess, zipfile
repo = pathlib.Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("out", type=pathlib.Path)
parser.add_argument("--scene-dir", type=pathlib.Path, help="Local directory containing the exact V17-scene.zip and SCENE_VERSION.json; never downloads")
parser.add_argument("--offline", action="store_true", help="Never download; use --scene-dir or existing scene-download cache")
args = parser.parse_args()
out = args.out.resolve()
assets = out / "assets/cse"
assets.mkdir(parents=True, exist_ok=True)
release = "https://github.com/glaby91/moteur3d-scene/releases/download/scene-reflect-V17.639/"
work = args.scene_dir.resolve() if args.scene_dir else out.parent / "scene-download"
local_only = args.offline or args.scene_dir is not None
if not local_only:
    work.mkdir(parents=True, exist_ok=True)
for name, digest in [
    ("V17-scene.zip", "bcf40f5927276f3182692bade4c590a2ecf4c85d4bdfbde0179f1f09e5527c99"),
    ("SCENE_VERSION.json", "a6b398a13a25ca0bdd6604a5137ba39254892d98c5497087c9523698792054a3")]:
    dest = work / name
    if local_only:
        if not dest.is_file():
            parser.error(f"Missing offline scene file: {dest}")
    else:
        subprocess.run(["curl", "--fail", "--location", "--retry", "3", release + name, "-o", str(dest)], check=True)
    if hashlib.sha256(dest.read_bytes()).hexdigest() != digest:
        parser.error(f"Scene file SHA-256 mismatch: {dest}")
with zipfile.ZipFile(work / "V17-scene.zip") as z:
    for item in z.infolist():
        target = (assets / item.filename).resolve()
        assert target.is_relative_to(assets), item.filename
    z.extractall(assets)
assert (assets/"SCENE_VERSION.json").read_bytes() == (work/"SCENE_VERSION.json").read_bytes()
assert json.loads((assets/"benchmark-civic/scene.json").read_text())["revision"] == "V17.639"
meta = json.loads((assets/"SCENE_VERSION.json").read_text())
assert meta["revision"] == "V17.639" and meta["tag"] == "scene-reflect-V17.639"
assert meta["sourceCommit"] == "230f27ce09a48b6601011986bfb4776b590f8ca5" and meta["engineCommit"] == "63eb8d6f1c8bae95b4b48538b037b1d8b5efdd5c"
shaders = repo / "v17/vulkan/shaders"
spv = assets / "vulkan"
spv.mkdir(exist_ok=True)
for src, dest, flags in [
    *[(x, x+".spv", []) for x in ("raster.vert","raster.frag","sky.vert","sky.frag","raster_box.vert","raster_foliage.vert","atmosphere.frag")],
    ("atmosphere.frag","atmosphere_ms.frag.spv",["-DZATM_MSAA=1"]),
    ("raster.frag","raster_fast.frag.spv",["-DCSE_WARP_VK_FAST_FRAGMENT=1"])]:
    subprocess.run(["glslangValidator","-V","--target-env","vulkan1.3",*flags,str(shaders/src),"-o",str(spv/dest)],check=True)
    subprocess.run(["spirv-val","--target-env","vulkan1.3",str(spv/dest)],check=True)
(assets/"materials").mkdir(exist_ok=True)
shutil.copy2(repo/"v17/materials/zmaterial8192.json", assets/"materials/zmaterial8192.json")
shutil.copy2(repo/"engine/render_modules.json", assets/"render_modules.json")
files = sorted(p.relative_to(assets).as_posix() for p in assets.rglob("*") if p.is_file() and p.name != "index.txt")
assert all("\n" not in p and "\r" not in p for p in files)
(assets/"index.txt").write_text("\n".join(files)+"\n")
print("Staged",len(files),"files for exact scene V17.639 and Vulkan SPIR-V")
