"""Fetch only the immutable V17.639 pool/place reference; fail on any mismatch."""
import hashlib
import json
import pathlib
import sys
import time
import urllib.request
import zipfile

root = pathlib.Path(sys.argv[1]).resolve()
root.mkdir(parents=True, exist_ok=True)
base = "https://github.com/glaby91/moteur3d-scene/releases/download/scene-reflect-V17.639/"
for name, digest in {
    "V17-scene.zip": "bcf40f5927276f3182692bade4c590a2ecf4c85d4bdfbde0179f1f09e5527c99",
    "SCENE_VERSION.json": "a6b398a13a25ca0bdd6604a5137ba39254892d98c5497087c9523698792054a3",
}.items():
    destination = root / name
    for attempt in range(3):
        try:
            with urllib.request.urlopen(base + name, timeout=120) as response:
                with destination.open("wb") as out:
                    while chunk := response.read(1024 * 1024):
                        out.write(chunk)
            break
        except OSError:
            if attempt == 2:
                raise
            time.sleep(2 ** attempt)
    if hashlib.sha256(destination.read_bytes()).hexdigest() != digest:
        raise RuntimeError(f"Digest mismatch: {name}")
scene_root = root / "scene"
with zipfile.ZipFile(root / "V17-scene.zip") as archive:
    for member in archive.infolist():
        target = (scene_root / member.filename).resolve()
        if not target.is_relative_to(scene_root.resolve()):
            raise RuntimeError("Unsafe scene archive member")
    archive.extractall(scene_root)
assert (root / "SCENE_VERSION.json").read_bytes() == (scene_root / "SCENE_VERSION.json").read_bytes()
meta = json.loads((root / "SCENE_VERSION.json").read_text())
scene = json.loads((scene_root / "benchmark-civic/scene.json").read_text())
assert meta["revision"] == scene["revision"] == "V17.639"
assert meta["sourceCommit"] == "230f27ce09a48b6601011986bfb4776b590f8ca5"
print("Verified exact V17.639 pool/place scene")
