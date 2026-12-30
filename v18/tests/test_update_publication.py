import hashlib
import importlib.util
import json
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch
from types import SimpleNamespace


SCRIPT = Path(__file__).resolve().parents[2] / ".github/scripts/publish_warp_update.py"
spec = importlib.util.spec_from_file_location("publish_warp_update", SCRIPT)
publisher = importlib.util.module_from_spec(spec)
spec.loader.exec_module(publisher)


class PublicationTests(unittest.TestCase):
    branch = "codex/v18-backend-adaptation"
    commit = "a" * 40

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.base = Path(self.temp.name)
        self.root = self.base / "input" / "portable"
        self.root.mkdir(parents=True)
        (self.root / "CSE_WARP.exe").write_bytes(b"test executable")
        (self.root / "BUILD_INFO.json").write_text(json.dumps({
            "branch": self.branch, "commit": self.commit,
            "product": "V18.043",
        }), encoding="utf-8-sig")
        (self.root / "backends").mkdir()
        (self.root / "backends" / "dx11_raster.dll").write_bytes(b"backend")

    def prepare(self):
        return publisher.prepare_package(self.base / "input", self.base / "output", self.branch, self.commit)

    def test_contract_and_reproducibility(self):
        tag, archive, notes, manifest = self.prepare()
        prefix = hashlib.sha256(self.branch.encode()).hexdigest()[:12]
        self.assertEqual(tag, f"warp-v18-{prefix}-{self.commit}")
        self.assertEqual(manifest["version"], "V18.043")
        self.assertEqual(manifest["sha256"], hashlib.sha256(archive.read_bytes()).hexdigest())
        self.assertEqual(json.loads(notes.read_text()), manifest)
        with zipfile.ZipFile(archive) as package:
            self.assertEqual(set(package.namelist()), {
                "BUILD_INFO.json", "CSE_WARP.exe", "backends/dx11_raster.dll",
            })
        self.assertEqual(self.prepare()[3], manifest)

    def test_rejects_wrong_identity_and_output_inside_package(self):
        with self.assertRaises(ValueError):
            publisher.prepare_package(self.base / "input", self.base / "output", "main", self.commit)
        with self.assertRaises(ValueError):
            publisher.prepare_package(self.base / "input", self.root / "output", self.branch, self.commit)
        with self.assertRaises(ValueError):
            publisher.release_tag("../bad branch", self.commit)

    def test_manual_archive_contains_version_folder(self):
        _, archive, _, manifest = self.prepare()
        portable = self.base / "output" / publisher.portable_asset(manifest["version"])
        publisher.versioned_portable_archive(archive, portable, manifest["version"])
        with zipfile.ZipFile(archive) as updater, zipfile.ZipFile(portable) as manual:
            prefix = "CSE-WARP-V18.043/"
            self.assertEqual(set(manual.namelist()), {prefix + name for name in updater.namelist()})
            for name in updater.namelist():
                self.assertEqual(updater.read(name), manual.read(prefix + name))
        with self.assertRaises(ValueError):
            publisher.portable_asset("../bad")

    def test_rejects_changed_existing_release(self):
        _, archive, _, manifest = self.prepare()
        release = {"body": json.dumps(manifest), "isDraft": False,
                   "assets": [{"name": publisher.ASSET, "size": archive.stat().st_size}]}
        publisher.verify_release(release, manifest, archive.stat().st_size)
        release["body"] = "{}"
        with self.assertRaises(ValueError):
            publisher.verify_release(release, manifest, archive.stat().st_size)

    def test_module_archive_must_match_full_package(self):
        _, archive, _, manifest = self.prepare()
        modules = self.base / publisher.MODULE_ASSET
        with zipfile.ZipFile(modules, "w") as delta:
            for name in ("BUILD_INFO.json", "CSE_WARP.exe"):
                delta.write(self.root / name, name)
        publisher.add_module_manifest(archive, modules, "b" * 40, manifest)
        self.assertEqual(manifest["modules"]["base_commit"], "b" * 40)
        self.assertEqual(manifest["modules"]["sha256"], publisher.file_hash(modules))
        with zipfile.ZipFile(modules, "w") as delta:
            delta.writestr("BUILD_INFO.json", b"wrong")
            delta.write(self.root / "CSE_WARP.exe", "CSE_WARP.exe")
        with self.assertRaises(ValueError):
            publisher.add_module_manifest(archive, modules, "b" * 40, manifest)
        with zipfile.ZipFile(modules, "w") as delta:
            delta.writestr("../CSE_WARP.exe", b"bad")
        with self.assertRaises(ValueError):
            publisher.add_module_manifest(archive, modules, "b" * 40, manifest)

    def test_never_overwrites_a_mismatched_tag(self):
        tag, archive, notes, manifest = self.prepare()
        with patch.object(publisher, "gh", return_value=SimpleNamespace(
            returncode=0, stdout="b" * 40, stderr=""
        )) as gh:
            with self.assertRaises(ValueError):
                publisher.publish(tag, archive, notes, manifest, "owner/repo")
            self.assertEqual(gh.call_count, 1)


if __name__ == "__main__":
    unittest.main()
