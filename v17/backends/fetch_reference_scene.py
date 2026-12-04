"""Fetch only the immutable V17.648 pool/place reference; fail on any mismatch."""
import hashlib
import json
import pathlib
import sys
import time
import urllib.request
import zipfile

root = pathlib.Path(sys.argv[1]).resolve()
root.mkdir(parents=True, exist_ok=True)
base = "https://github.com/glaby91/moteur3d-scene/releases/download/scene-reflect-V17.648/"
for name, digest in {
    "V17-scene.zip": "dd550759da6994f075e84a8fd277742bebb7a1eafe0dea75acc6dd2efae7d8b7",
    "SCENE_VERSION.json": "3b466ae24a4c8abc4c4343a96283198a2ded672f8731151190e5084f585888b2",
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
assert meta["revision"] == scene["revision"] == "V17.648"
assert meta["repository"] == "glaby91/moteur3d-scene"
assert meta["tag"] == "scene-reflect-V17.648"
print("Verified exact V17.639 pool/place scene")
