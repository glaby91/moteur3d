import contextlib
import json
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parents[2] / ".github/scripts"
sys.path.insert(0, str(SCRIPTS))
import warp_selective_build as selective


class SelectiveBuildTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.addCleanup(self.leave)
        self.previous = Path.cwd()
        import os
        os.chdir(self.temp.name)
        self.git("init", "-q")
        self.git("config", "user.name", "Test")
        self.git("config", "user.email", "test@example.invalid")
        self.write("v18/cmake/Dx11Viewer.cmake", 'v18/app/scenario_runner.cpp\n')
        self.write("v18/app/scenario_runner.cpp", "initial")
        self.write("v17/moteur3d_v17_render_compute.cpp", "initial")
        self.write("v18/version.json", json.dumps({"engine": {"major": 18, "build": 1}, "renderModules": "manifest"}))
        self.base = self.commit()

    def leave(self):
        import os
        os.chdir(self.previous)

    def git(self, *args):
        return subprocess.check_output(["git", *args], text=True).strip()

    def write(self, name, data):
        path = Path(name)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(data, encoding="utf-8")

    def commit(self):
        self.git("add", ".")
        self.git("commit", "-qm", "test")
        return self.git("rev-parse", "HEAD")

    def test_selects_only_changed_backend_and_viewer(self):
        self.write("v17/moteur3d_v17_render_compute.cpp", "changed")
        self.write("v18/app/scenario_runner.cpp", "changed")
        head = self.commit()
        plan = selective.plan_build(self.base, head, "test-branch")
        self.assertEqual(plan["targets"], ["warp_viewer", "warp_v18_backend_dx11_compute"])

    def test_viewer_benchmark_interfaces_remain_selective(self):
        for path in ("v18/app/render_worker.h", "v18/app/benchmark_window.h",
                     "v18/app/scene_physics_runner.h"):
            self.write(path, "old")
        base = self.commit()
        for path in ("v18/app/render_worker.h", "v18/app/benchmark_window.h",
                     "v18/app/scene_physics_runner.h"):
            self.write(path, "new")
        plan = selective.plan_build(base, self.commit(), "test-branch")
        self.assertEqual(plan["targets"], ["warp_viewer"])

    def test_vulkan_mesh_and_regression_test_are_selective(self):
        self.write("v17/vulkan/m3d_vulkan_mesh.h", "old")
        self.write("v18/CMakeLists.txt", "original\n")
        base = self.commit()
        self.write("v17/vulkan/m3d_vulkan_mesh.h", "new")
        self.write("v18/CMakeLists.txt", "original\n" + selective.VULKAN_MESH_TEST_CMAKE)
        plan = selective.plan_build(base, self.commit(), "test-branch")
        self.assertEqual(plan["targets"], ["warp_viewer", "warp_v18_backend_vulkan"])
        self.write("v18/CMakeLists.txt", "changed runtime\n" + selective.VULKAN_MESH_TEST_CMAKE)
        with self.assertRaises(ValueError):
            selective.plan_build(base, self.commit(), "test-branch")

    def test_rejects_shared_header_and_removal(self):
        self.write("experiments/2026-10-30-cote-ete-gt/native_v14/m3d_engine.h", "changed ABI")
        head = self.commit()
        with self.assertRaises(ValueError):
            selective.plan_build(self.base, head, "test-branch")

    def test_shadow_and_motion_select_affected_backends(self):
        self.write(selective.SHADOW_ATLAS_HEADER, "old")
        base = self.commit()
        self.write(selective.SHADOW_ATLAS_HEADER, "new")
        self.write(selective.MOTION_LAYOUT_HEADER, "new")
        head = self.commit()
        plan = selective.plan_build(base, head, "test-branch")
        self.assertEqual(plan["targets"], ["warp_viewer"] +
                         ["warp_v18_backend_" + name for name in selective.BACKENDS])

    def test_only_known_test_registrations_are_selective(self):
        self.write("v18/CMakeLists.txt", "original\n")
        base = self.commit()
        self.write("v18/CMakeLists.txt", "original\n" + selective.OPTIMIZATION_TEST_CMAKE)
        head = self.commit()
        self.assertEqual(selective.plan_build(base, head, "test-branch")["targets"], ["warp_viewer"])
        self.write("v18/CMakeLists.txt", "original\nchanged runtime\n" + selective.OPTIMIZATION_TEST_CMAKE)
        bad = self.commit()
        with self.assertRaises(ValueError):
            selective.plan_build(base, bad, "test-branch")

    def test_motion_header_registration_is_allowlisted(self):
        module = {"id": "d3d11_raster", "revision": "046", "sources": ["old.h"]}
        self.write("engine/render_modules.json", json.dumps({"modules": [module]}))
        base = self.commit()
        module["revision"] = "047"
        module["sources"].append(selective.MOTION_LAYOUT_HEADER)
        self.write("engine/render_modules.json", json.dumps({"modules": [module]}))
        head = self.commit()
        self.assertIn("warp_v18_backend_lumatrace", selective.plan_build(base, head, "test-branch")["targets"])
        module["sources"].append("unknown.h")
        self.write("engine/render_modules.json", json.dumps({"modules": [module]}))
        bad = self.commit()
        with self.assertRaises(ValueError):
            selective.plan_build(base, bad, "test-branch")

    def test_scene_journal_and_planar_headers_are_selective(self):
        modules = [
            {"id": "object_scene_runtime", "revision": "010", "sources": ["runtime.h"]},
            {"id": "shadow_regions_v18", "revision": "014", "sources": ["shadow.h"]},
        ]
        self.write("engine/render_modules.json", json.dumps({"modules": modules}))
        self.write("v18/CMakeLists.txt", "original\n")
        base = self.commit()
        modules[0]["revision"] = "011"
        modules[0]["sources"].append(selective.DRAW_JOURNAL_HEADER)
        modules[1]["revision"] = "015"
        modules[1]["sources"].append(selective.PLANAR_SHADOW_HEADER)
        self.write("engine/render_modules.json", json.dumps({"modules": modules}))
        self.write(selective.DRAW_JOURNAL_HEADER, "journal")
        self.write(selective.PLANAR_SHADOW_HEADER, "footprint")
        self.write("v18/CMakeLists.txt", "original\n" + selective.SCENE_GEOMETRY_TEST_CMAKE)
        plan = selective.plan_build(base, self.commit(), "test-branch")
        self.assertEqual(plan["targets"], ["warp_viewer"] +
                         ["warp_v18_backend_" + name for name in selective.BACKENDS])
        modules[0]["sources"].append("unrecognized.h")
        self.write("engine/render_modules.json", json.dumps({"modules": modules}))
        with self.assertRaises(ValueError):
            selective.plan_build(base, self.commit(), "test-branch")

    def test_ssr_shader_selects_dx11_and_lumatrace(self):
        path = selective.NATIVE + "m3d_ssr_shader.h"
        self.write(path, "old")
        self.write("engine/render_modules.json", json.dumps({"modules": [
            {"id": "ssr_d3d11", "revision": "005", "sources": [path]}]}))
        base = self.commit()
        self.write(path, "new")
        self.write("engine/render_modules.json", json.dumps({"modules": [
            {"id": "ssr_d3d11", "revision": "006", "sources": [path]}]}))
        plan = selective.plan_build(base, self.commit(), "test-branch")
        self.assertEqual(plan["targets"], ["warp_viewer", "warp_v18_backend_dx11_raster",
                                           "warp_v18_backend_lumatrace"])

    def test_temporal_tools_and_shadow_rows_select_required_backends(self):
        shadow = {"id": "shadow_regions_v18", "revision": "012", "sources": ["old.h"]}
        prepare = {"id": "lt2_async_prepare", "revision": "002", "sources": ["prepare.h"]}
        self.write("engine/render_modules.json", json.dumps({"modules": [shadow, prepare]}))
        base = self.commit()
        shadow["revision"] = "013"
        shadow["sources"].insert(0, selective.SHADOW_ROWS_HEADER)
        prepare["revision"] = "003"
        prepare["dependencies"] = ["lt3_temporal_tools_v18"]
        modules = [shadow, prepare, selective.TEMPORAL_MODULE]
        self.write("engine/render_modules.json", json.dumps({"modules": modules}))
        self.write("engine/render/temporal_contract.h", "new")
        self.write(selective.SHADOW_ROWS_HEADER, "new")
        head = self.commit()
        self.assertEqual(selective.plan_build(base, head, "test-branch")["targets"],
                         ["warp_viewer"] + ["warp_v18_backend_" + name for name in selective.BACKENDS])
        modules[-1] = dict(selective.TEMPORAL_MODULE, revision="999")
        self.write("engine/render_modules.json", json.dumps({"modules": modules}))
        with self.assertRaises(ValueError):
            selective.plan_build(base, self.commit(), "test-branch")

    def test_temporal_tools_revision_upgrade(self):
        previous = dict(selective.TEMPORAL_MODULE, revision="001",
                        sources=selective.TEMPORAL_MODULE["sources"][:3],
                        description="Shared temporal validity and visibility memo")
        self.write("engine/render_modules.json", json.dumps({"modules": [previous]}))
        base = self.commit()
        self.write("engine/render_modules.json", json.dumps({"modules": [selective.TEMPORAL_MODULE]}))
        plan = selective.plan_build(base, self.commit(), "test-branch")
        self.assertEqual(plan["targets"], ["warp_viewer", "warp_v18_backend_lumatrace"])

    def test_rejects_unsafe_archive(self):
        archive = Path("bad.zip")
        with zipfile.ZipFile(archive, "w") as out:
            out.writestr("../escape", b"bad")
        with self.assertRaises(ValueError):
            selective.extract_verified(archive, "unpacked")

    def test_core_abi_checks_only_retained_imports(self):
        with patch.object(selective, "exported_names", side_effect=[{"removed", "kept"}, {"kept"}]), \
             patch.object(selective, "run", side_effect=["moteur3d_v16_core.dll\n", "moteur3d_v16_core.dll\n kept\n"]):
            selective.verify_core_abi("old", "new", ["retained.dll"])
        with patch.object(selective, "exported_names", side_effect=[{"removed"}, set()]), \
             patch.object(selective, "run", side_effect=["moteur3d_v16_core.dll\n", "moteur3d_v16_core.dll\n removed\n"]):
            with self.assertRaises(ValueError):
                selective.verify_core_abi("old", "new", ["retained.dll"])
        with patch.object(selective, "exported_names", side_effect=[{"removed"}, set()]), \
             patch.object(selective, "run", side_effect=["moteur3d_v16_core.dll\n", "moteur3d_v16_core.dll\n ordinal 5\n"]):
            with self.assertRaises(ValueError):
                selective.verify_core_abi("old", "new", ["retained.dll"])


if __name__ == "__main__":
    unittest.main()
