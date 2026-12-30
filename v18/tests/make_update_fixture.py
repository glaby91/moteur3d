"""Make a disposable update using the same archive contract as publication."""
import importlib.util
import json
import shutil
import sys
from pathlib import Path

root = Path(sys.argv[1])
repo = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location(
    "publish_warp_update", repo / ".github/scripts/publish_warp_update.py"
)
publisher = importlib.util.module_from_spec(spec)
spec.loader.exec_module(publisher)
branch = "codex/v18-053-hybrid-optics-effects"
old, new = "a" * 40, "b" * 40
install, stage, package = root / "installed WARP", root / "update stage", root / "input/package"
for folder in (install / "scene", stage, package / "backends", package / "scene"):
    folder.mkdir(parents=True, exist_ok=True)
(install / "CSE_WARP.exe").write_bytes(b"old executable")
(install / "scene/keep.txt").write_text("local scene", encoding="utf-8")
(install / "BUILD_INFO.json").write_text(json.dumps({"branch": branch, "commit": old}), encoding="utf-8")
(package / "CSE_WARP.exe").write_bytes(b"new executable")
(package / "backends/test.dll").write_bytes(b"new backend")
(package / "scene/keep.txt").write_text("packaged scene", encoding="utf-8")
(package / "BUILD_INFO.json").write_text(json.dumps({
    "branch": branch, "commit": new, "product": "V18.055",
}), encoding="utf-8")
_, archive, _, manifest = publisher.prepare_package(root / "input", root / "output", branch, new)
shutil.copyfile(archive, stage / "package.zip")
(stage / "staged.json").write_text(json.dumps({
    "state": "ready", "branch": branch, "installed": old,
    "commit": new, "sha256": manifest["sha256"],
}), encoding="utf-8")
(stage / "status.json").write_text('{"state":"ready"}', encoding="utf-8")
