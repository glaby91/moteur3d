"""Create a disposable staged update for the Windows shutdown integration test."""
import importlib.util
import json
import shutil
import sys
from pathlib import Path

install, stage, work = map(Path, sys.argv[1:4])
repo = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location(
    "publish_warp_update", repo / ".github/scripts/publish_warp_update.py"
)
publisher = importlib.util.module_from_spec(spec)
spec.loader.exec_module(publisher)
old = json.loads((install / "BUILD_INFO.json").read_text(encoding="utf-8-sig"))
commit = "b" * 40 if old["commit"] != "b" * 40 else "a" * 40
payload = work / "input/package"
payload.mkdir(parents=True, exist_ok=True)
stage.mkdir(parents=True, exist_ok=True)
shutil.copy2(install / "CSE_WARP.exe", payload / "CSE_WARP.exe")
(payload / "BUILD_INFO.json").write_text(
    json.dumps({**old, "commit": commit}), encoding="utf-8"
)
(payload / "update-test-marker.txt").write_text("installed", encoding="utf-8")
_, archive, _, manifest = publisher.prepare_package(
    work / "input", work / "output", old["branch"], commit
)
shutil.copyfile(archive, stage / "package.zip")
(stage / "staged.json").write_text(json.dumps({
    "state": "ready", "branch": old["branch"], "installed": old["commit"],
    "commit": commit, "sha256": manifest["sha256"],
}), encoding="utf-8")
