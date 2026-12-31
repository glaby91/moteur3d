"""Plan conservative V18 target builds and assemble a verified update from a base release."""

import argparse
import hashlib
import json
import re
import shutil
import stat
import subprocess
import zipfile
from pathlib import Path, PurePosixPath

from publish_warp_update import ASSET, MODULE_ASSET, release_tag

NATIVE = "experiments/2026-10-30-cote-ete-gt/native_v14/src/"
BACKENDS = ("cpu_gi", "vulkan", "dx11_raster", "dx11_compute", "lumatrace")
CORE_FILES = {
    NATIVE + name for name in (
        "m3d_directx11.cpp", "m3d_directx11_mesh.h", "m3d_generic_instances.h",
        "m3d_ssr_d3d11.h", "m3d_ssr_shader.h",
        "m3d_lumatrace_gpu_d3d11.cpp", "m3d_lumatrace_gpu_d3d11.h",
        "m3d_lumatrace15_gpu_d3d11.inl", "m3d_lumatrace15_plan.h",
        "m3d_lumatrace_adaptive.h",
        "m3d_raster_updates.h",
    )
}
RENDERERS = {
    "v17/moteur3d_v17_render_cpu.cpp": ("cpu_gi",),
    "v17/moteur3d_v17_render_vulkan.cpp": ("vulkan",),
    "v17/moteur3d_v17_render_d3d11.cpp": ("dx11_raster",),
    "v17/moteur3d_v17_render_compute.cpp": ("dx11_compute",),
    "v17/moteur3d_v17_render_lumatrace.cpp": ("dx11_raster", "lumatrace"),
}
MOTION_LAYOUT_HEADER = NATIVE + "m3d_lumatrace_motion_layout.h"
SHADOW_ATLAS_HEADER = NATIVE + "m3d_zshadow006.h"
SHADOW_ROWS_HEADER = NATIVE + "m3d_shadow_upload_rows.h"
DRAW_JOURNAL_HEADER = "engine/scene/draw_change_journal.h"
PLANAR_SHADOW_HEADER = "v18/backends/planar_shadow_footprint.h"
TEMPORAL_FILES = {"engine/render/temporal_contract.h", "v17/temporal/temporal_core.h",
                  "v17/temporal/visibility_memo.h", "v17/lt2/camera_preparation.h",
                  "engine/render/temporal_pipeline.h", "engine/render/temporal_visibility_region.h",
                  "v17/temporal/temporal_pipeline.h", "v17/temporal/visibility_region.h"}
TEMPORAL_MODULE = {
    "id": "lt3_temporal_tools_v18", "revision": "002", "engines": ["v17", "v18"],
    "optional": True,
    "description": "Shared temporal validity, bounded exact caches, tile and surface policies, optional work budget and exact visibility memo. Experimental motion regions require validation. LT2.5 uses the memo; no LT3 backend is enabled.",
    "sources": ["engine/render/temporal_contract.h", "v17/temporal/temporal_core.h",
                "v17/temporal/visibility_memo.h", "engine/render/temporal_pipeline.h",
                "engine/render/temporal_visibility_region.h", "v17/temporal/temporal_pipeline.h",
                "v17/temporal/visibility_region.h"],
}
COMMON_BACKEND = {"v18/backends/backend_module.cpp", "v18/backends/v18_scene_adapter.cpp",
                  "v18/backends/v18_scene_adapter.h", NATIVE + "m3d_zreflect_catalog.h"}
MODULE_TARGETS = {
    "v18_viewer": (), "benchmark_catalog_v18": (),
    "d3d11_raster": ("dx11_raster", "lumatrace"),
    "d3d11_mesh": ("dx11_raster", "lumatrace"),
    "ssr_d3d11": ("dx11_raster", "lumatrace"),
    "cpu_renderer": ("cpu_gi",), "vulkan_raster": ("vulkan",), "vulkan_mesh": ("vulkan",),
    "d3d11_compute": ("dx11_compute",), "lumatrace2": ("dx11_raster", "lumatrace"),
    "lumatrace_gpu_compute": ("dx11_raster", "lumatrace"),
    "lumatrace_adaptive": ("dx11_raster", "lumatrace"),
    "zreflect_optical": BACKENDS, "object_first_visibility": BACKENDS,
    "object_scene_runtime": BACKENDS,
    "z_escargot": ("dx11_raster", "lumatrace"), "z_escargot_spirv": ("vulkan",),
    "raster_object_updates_v18": ("dx11_raster", "lumatrace"),
    "shadow_regions_v18": BACKENDS, "function_profile": BACKENDS, "backend_frame_v18": BACKENDS,
    "lt2_async_prepare": ("lumatrace",),
    "lt3_temporal_tools_v18": ("lumatrace",), "ssr_d3d11": ("dx11_raster", "lumatrace"),
}

# Only these test registrations may change without rebuilding the whole package.
MOTION_TEST_CMAKE = '''    add_executable(warp_v18_lt_motion_catalogue_test tests/lt_motion_catalogue_test.cpp)
    target_include_directories(warp_v18_lt_motion_catalogue_test PRIVATE "${V18_NATIVE_SRC}" "${V18_NATIVE_SRC}/..")
    add_test(NAME warp_v18_lt_motion_catalogue_test COMMAND warp_v18_lt_motion_catalogue_test)
    set_tests_properties(warp_v18_lt_motion_catalogue_test PROPERTIES LABELS "quick;v18;lumatrace;motion")
    add_executable(warp_v18_optical_motion_catalogue_test tests/optical_motion_catalogue_test.cpp)
    target_include_directories(warp_v18_optical_motion_catalogue_test PRIVATE "${V18_NATIVE_SRC}" "${V18_NATIVE_SRC}/..")
    target_link_libraries(warp_v18_optical_motion_catalogue_test PRIVATE Qt6::Core)
    add_test(NAME warp_v18_optical_motion_catalogue_test COMMAND warp_v18_optical_motion_catalogue_test)
    set_tests_properties(warp_v18_optical_motion_catalogue_test PROPERTIES LABELS "quick;v18;optics;motion")
'''

OPTIMIZATION_TEST_CMAKE = '''    add_executable(warp_v18_lt_motion_layout_test tests/lt_motion_layout_test.cpp)
    target_include_directories(warp_v18_lt_motion_layout_test PRIVATE "${V18_NATIVE_SRC}" "${V18_NATIVE_SRC}/..")
    add_test(NAME warp_v18_lt_motion_layout_test COMMAND warp_v18_lt_motion_layout_test)
    set_tests_properties(warp_v18_lt_motion_layout_test PROPERTIES LABELS "quick;v18;lumatrace;motion")
    add_executable(warp_v18_shadow_atlas_reuse_test tests/shadow_atlas_reuse_test.cpp)
    target_include_directories(warp_v18_shadow_atlas_reuse_test PRIVATE "${V18_NATIVE_SRC}" "${V18_NATIVE_SRC}/..")
    target_link_libraries(warp_v18_shadow_atlas_reuse_test PRIVATE Threads::Threads)
    add_test(NAME warp_v18_shadow_atlas_reuse_test COMMAND warp_v18_shadow_atlas_reuse_test)
    set_tests_properties(warp_v18_shadow_atlas_reuse_test PROPERTIES LABELS "quick;v18;shadows")
'''
MOTION_BENCH_TEST_CMAKE = '''    add_executable(warp_v18_motion_benchmark_path_test tests/motion_benchmark_path_test.cpp)
    add_test(NAME warp_v18_motion_benchmark_path_test COMMAND warp_v18_motion_benchmark_path_test)
    set_tests_properties(warp_v18_motion_benchmark_path_test PROPERTIES LABELS "quick;v18;benchmark;motion")
'''
VULKAN_MESH_TEST_CMAKE = '''    add_executable(warp_v18_vulkan_mesh_test "${V18_REPOSITORY_ROOT}/v17/vulkan/tests/mesh_smoke.cpp")
    target_include_directories(warp_v18_vulkan_mesh_test PRIVATE
        "${V18_NATIVE_SRC}" "${V18_NATIVE_SRC}/.." "${V18_REPOSITORY_ROOT}/v17/vulkan")
    add_test(NAME warp_v18_vulkan_mesh_test COMMAND warp_v18_vulkan_mesh_test)
    set_tests_properties(warp_v18_vulkan_mesh_test PROPERTIES LABELS "quick;v18;vulkan")
'''
HOTSPOT_TEST_CMAKE = '''    add_executable(warp_v18_shadow_upload_rows_test tests/shadow_upload_rows_test.cpp)
    add_test(NAME warp_v18_shadow_upload_rows_test COMMAND warp_v18_shadow_upload_rows_test)
    set_tests_properties(warp_v18_shadow_upload_rows_test PROPERTIES LABELS "quick;v18;shadows")
    add_executable(warp_v18_temporal_contract_test tests/temporal_contract_test.cpp)
    add_test(NAME warp_v18_temporal_contract_test COMMAND warp_v18_temporal_contract_test)
    set_tests_properties(warp_v18_temporal_contract_test PROPERTIES LABELS "quick;v18;temporal")
'''


CPU_PIPELINE_TEST_CMAKE = '    add_executable(warp_v18_cpu_executor_test tests/cpu_executor_test.cpp)\n    target_link_libraries(warp_v18_cpu_executor_test PRIVATE Threads::Threads)\n    add_test(NAME warp_v18_cpu_executor_test COMMAND warp_v18_cpu_executor_test)\n    set_tests_properties(warp_v18_cpu_executor_test PROPERTIES LABELS "quick;v18;cpu")\n    add_executable(warp_v18_scene_transform_parallel_test tests/scene_transform_parallel_test.cpp)\n    target_link_libraries(warp_v18_scene_transform_parallel_test PRIVATE Threads::Threads)\n    add_test(NAME warp_v18_scene_transform_parallel_test COMMAND warp_v18_scene_transform_parallel_test)\n    set_tests_properties(warp_v18_scene_transform_parallel_test PROPERTIES LABELS "quick;v18;cpu;geometry")\n'


SCENE_GEOMETRY_TEST_CMAKE = '    add_executable(warp_v18_draw_change_journal_test tests/draw_change_journal_test.cpp)\n    add_test(NAME warp_v18_draw_change_journal_test COMMAND warp_v18_draw_change_journal_test)\n    set_tests_properties(warp_v18_draw_change_journal_test PROPERTIES LABELS "quick;v18;scene")\n    add_executable(warp_v18_planar_shadow_footprint_test tests/planar_shadow_footprint_test.cpp)\n    add_test(NAME warp_v18_planar_shadow_footprint_test COMMAND warp_v18_planar_shadow_footprint_test)\n    set_tests_properties(warp_v18_planar_shadow_footprint_test PROPERTIES LABELS "quick;v18;shadows")\n'

# This test is compiled separately and adds no viewer runtime sources.
OPTICAL_SESSION_TEST_CMAKE = '''    add_executable(warp_v18_optical_session_motion_test tests/optical_session_motion_test.cpp
        "${V18_REPOSITORY_ROOT}/engine/render/optical_runtime_options.cpp")
    target_include_directories(warp_v18_optical_session_motion_test PRIVATE "${V18_NATIVE_SRC}" "${V18_NATIVE_SRC}/..")
    target_link_libraries(warp_v18_optical_session_motion_test PRIVATE Qt6::Core)
    add_test(NAME warp_v18_optical_session_motion_test COMMAND warp_v18_optical_session_motion_test)
    set_tests_properties(warp_v18_optical_session_motion_test PROPERTIES LABELS "quick;v18;optics;motion")
'''

def run(*args, binary=False):
    return subprocess.check_output(args, text=not binary, encoding=None if binary else "utf-8")


def read_json(path):
    return json.loads(Path(path).read_text(encoding="utf-8-sig"))


def write_json(path, data):
    Path(path).write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def git_json(revision, path):
    return json.loads(run("git", "show", f"{revision}:{path}"))


def require_sha(value):
    if not re.fullmatch(r"[0-9a-f]{40}", value):
        raise ValueError("A full lowercase commit SHA is required")


def plan_build(base, head, branch):
    require_sha(base)
    require_sha(head)
    release_tag(branch, base)
    if base == head:
        raise ValueError("The base and target commits are identical")
    if subprocess.run(["git", "merge-base", "--is-ancestor", base, head]).returncode:
        raise ValueError("The base must be an ancestor of the target")
    raw = run("git", "diff", "--name-status", "-z", "--no-renames", base, head, binary=True)
    fields = raw.decode("utf-8").split("\0")
    changes = list(zip(fields[0:-1:2], fields[1:-1:2]))
    if not changes:
        raise ValueError("No changes to build")
    viewer_cmake = Path("v18/cmake/Dx11Viewer.cmake").read_text(encoding="utf-8")
    viewer_files = {"v18/app/" + n for n in re.findall(r"v18/app/([A-Za-z0-9_]+\.cpp)", viewer_cmake)}
    targets = set()
    overlays = {}
    for status, path in changes:
        if status not in ("A", "M"):
            raise ValueError(f"{path}: removal or rename requires a full build")
        if path == "v18/version.json":
            old, new = git_json(base, path), git_json(head, path)
            a, b = old["engine"].pop("build"), new["engine"].pop("build")
            if old != new or not isinstance(a, int) or not isinstance(b, int) or b < a:
                raise ValueError("Engine version or contract changed; use a full build")
        elif path == "engine/render_modules.json":
            old, new = git_json(base, path), git_json(head, path)
            om, nm = old.pop("modules"), new.pop("modules")
            if len(nm) == len(om) + 1 and nm[-1] == TEMPORAL_MODULE:
                nm = nm[:-1]
                targets.update(MODULE_TARGETS[TEMPORAL_MODULE["id"]])
            if old != new or len(om) != len(nm):
                raise ValueError("Module structure changed; use a full build")
            for before, after in zip(om, nm):
                if before == after:
                    continue
                a, b = dict(before), dict(after)
                a.pop("revision", None); b.pop("revision", None)
                a.pop("description", None); b.pop("description", None)
                if a != b:
                    # A new packaged scenario may be appended to its catalog module.
                    old_sources, new_sources = a.get("sources", []), b.get("sources", [])
                    extra = new_sources[len(old_sources):]
                    motion_header = (before["id"] == "d3d11_raster" and
                                     new_sources == old_sources + [MOTION_LAYOUT_HEADER])
                    shadow_header = (before["id"] == "shadow_regions_v18" and
                                     new_sources == [SHADOW_ROWS_HEADER] + old_sources)
                    temporal_dependency = (before["id"] == "lt2_async_prepare" and
                                           "dependencies" not in a and
                                           b.get("dependencies") == ["lt3_temporal_tools_v18"])
                    temporal_sources = (before["id"] == "lt3_temporal_tools_v18" and
                                        before["revision"] == "001" and after == TEMPORAL_MODULE and
                                        old_sources == TEMPORAL_MODULE["sources"][:3])
                    cpu_sources = {
                        "object_first_visibility": ["v18/backends/scene_triangle_transform.h"],
                        "shadow_regions_v18": ["v18/backends/cpu_executor.h"],
                        "v18_viewer": ["v18/app/memory_benchmark.h", "v18/app/memory_benchmark.cpp"],
                    }
                    cpu_append = (before["id"] in cpu_sources and
                                  new_sources == old_sources + cpu_sources[before["id"]])
                    journal_append = (before["id"] == "object_scene_runtime" and
                                      new_sources == old_sources + [DRAW_JOURNAL_HEADER])
                    planar_append = (before["id"] == "shadow_regions_v18" and
                                     new_sources == old_sources + [PLANAR_SHADOW_HEADER])
                    engine_scope = (before["id"] in {"z_escargot", "z_escargot_spirv"} and
                                    a.get("engines") == ["v17"] and
                                    b.get("engines") == ["v17", "v18"])
                    if engine_scope:
                        a["engines"] = b["engines"]
                    if temporal_dependency:
                        a["dependencies"] = b["dependencies"]
                    scenario = (before["id"] == "benchmark_catalog_v18" and
                                new_sources[:len(old_sources)] == old_sources and bool(extra) and
                                all(re.fullmatch(r"v18/tools/scenarios/[A-Za-z0-9_.-]+\.ps1", x) for x in extra))
                    motion_viewer = (before["id"] == "v18_viewer" and
                                     new_sources == old_sources + ["v18/app/motion_benchmark_path.h"])
                    if not motion_header and not shadow_header and not temporal_dependency and not temporal_sources and not scenario and not motion_viewer and not cpu_append and not journal_append and not planar_append and not engine_scope:
                        raise ValueError("Module sources or dependencies changed; use a full build")
                    a["sources"] = new_sources
                    if a != b:
                        raise ValueError("Module contract changed; use a full build")
                module = before["id"]
                if module not in MODULE_TARGETS:
                    raise ValueError(f"Unknown module revision {module}; use a full build")
                targets.update(MODULE_TARGETS[module])
        elif path in {DRAW_JOURNAL_HEADER, "engine/scene/object_scene_runtime.cpp",
                      "engine/scene/object_scene_runtime.h", PLANAR_SHADOW_HEADER} and status in ("A", "M"):
            targets.update(BACKENDS)
        elif path == "engine/render/function_profile.h" and status == "M":
            targets.update(BACKENDS)
        elif path in {"v18/backends/scene_refit.h", "v18/backends/shadow_regions.h"} and status == "M":
            targets.update(BACKENDS)
        elif path == NATIVE + "m3d_ssr_shader.h" and status == "M":
            targets.update(MODULE_TARGETS["ssr_d3d11"])
        elif path == SHADOW_ROWS_HEADER and status in ("A", "M"):
            targets.update(("dx11_raster", "lumatrace", "vulkan"))
        elif path in TEMPORAL_FILES and status in ("A", "M"):
            targets.add("lumatrace")
        elif path in {"v18/backends/cpu_executor.h", "v18/backends/scene_triangle_transform.h"} and status in ("A", "M"):
            targets.update(BACKENDS)
        elif path == "v17/escargot/object_projected.h" and status == "M":
            targets.update(("dx11_raster", "lumatrace", "vulkan"))
        elif path == "v17/vulkan/escargot_spirv/plan_session.h" and status == "M":
            targets.add("vulkan")
        elif path == "v17/vulkan/m3d_vulkan.cpp" and status == "M":
            targets.add("vulkan")
        elif path == "v17/vulkan/m3d_vulkan_mesh.h" and status == "M":
            targets.add("vulkan")
        elif path in {NATIVE + "m3d_compute11.cpp", NATIVE + "m3d_compute_pbr_policy.h"} and status == "M":
            targets.add("dx11_compute")
        elif path == SHADOW_ATLAS_HEADER and status == "M":
            targets.update(BACKENDS)
        elif path == MOTION_LAYOUT_HEADER and status in ("A", "M"):
            targets.update(("dx11_raster", "lumatrace"))
        elif path in CORE_FILES and status == "M":
            targets.update(("dx11_raster", "lumatrace"))
        elif path in {"v18/app/memory_benchmark.h", "v18/app/memory_benchmark.cpp",
                      "v18/app/hardware_lab.h"} and status in ("A", "M"):
            pass
        elif path == "v18/cmake/Dx11Viewer.cmake" and status == "M":
            old = run("git", "show", f"{base}:{path}")
            new = run("git", "show", f"{head}:{path}")
            expected = old.replace(
                '    "${V18_REPOSITORY_ROOT}/v18/app/hardware_lab.cpp"\n',
                '    "${V18_REPOSITORY_ROOT}/v18/app/hardware_lab.cpp"\n'
                '    "${V18_REPOSITORY_ROOT}/v18/app/memory_benchmark.cpp"\n', 1)
            expected = expected.replace('if(Vulkan_FOUND)\n', 'if(Vulkan_FOUND)\n'
                '    target_compile_definitions(warp_viewer PRIVATE CSE_WARP_MEMORY_VULKAN=1)\n'
                '    target_include_directories(warp_viewer PRIVATE ${Vulkan_INCLUDE_DIRS})\n', 1)
            if new != expected or new == old:
                raise ValueError("Viewer CMake configuration changed; use a full build")
        elif path == "v18/app/motion_benchmark_path.h" and status in ("A", "M"):
            pass
        elif path in {"v18/app/render_worker.h", "v18/app/benchmark_window.h",
                      "v18/app/scene_physics_runner.h"} and status == "M":
            # Private viewer interfaces are compiled into warp_viewer only.
            pass
        elif path in viewer_files and status == "M":
            pass
        elif path in RENDERERS and status == "M":
            targets.update(RENDERERS[path])
        elif path in COMMON_BACKEND and status == "M":
            targets.update(BACKENDS)
        elif path == "v18/CMakeLists.txt" and status == "M":
            old = run("git", "show", f"{base}:{path}")
            new = run("git", "show", f"{head}:{path}")
            known_motion = new.count(MOTION_TEST_CMAKE) == 1 and new.replace(MOTION_TEST_CMAKE, "", 1) == old
            known_optimization = (new.count(OPTIMIZATION_TEST_CMAKE) == 1 and
                                  new.replace(OPTIMIZATION_TEST_CMAKE, "", 1) == old)
            known_hotspot = (new.count(HOTSPOT_TEST_CMAKE) == 1 and
                             new.replace(HOTSPOT_TEST_CMAKE, "", 1) == old)
            known_motion_bench = (new.count(MOTION_BENCH_TEST_CMAKE) == 1 and
                                  new.replace(MOTION_BENCH_TEST_CMAKE, "", 1) == old)
            known_vulkan_mesh = (new.count(VULKAN_MESH_TEST_CMAKE) == 1 and
                                 new.replace(VULKAN_MESH_TEST_CMAKE, "", 1) == old)
            known_cpu = new.count(CPU_PIPELINE_TEST_CMAKE) == 1 and new.replace(CPU_PIPELINE_TEST_CMAKE, "", 1) == old
            known_scene_geometry = (new.count(SCENE_GEOMETRY_TEST_CMAKE) == 1 and
                                    new.replace(SCENE_GEOMETRY_TEST_CMAKE, "", 1) == old)
            known_optical_session = (new.count(OPTICAL_SESSION_TEST_CMAKE) == 1 and
                                     new.replace(OPTICAL_SESSION_TEST_CMAKE, "", 1) == old)
            if not known_motion and not known_optimization and not known_hotspot and not known_motion_bench and not known_vulkan_mesh and not known_cpu and not known_scene_geometry and not known_optical_session:
                raise ValueError("CMake runtime configuration changed; use a full build")
        elif path in {"v17/vulkan/tests/mesh_smoke.cpp", "v18/tests/dx11_ground_policy_test.cpp",
                      "v18/tests/compute_pbr_policy_test.cpp", "v18/tests/motion_benchmark_path_test.cpp", "v18/tests/test_motion_benchmark.ps1", "v18/tests/lt_motion_layout_test.cpp", "v18/tests/shadow_atlas_reuse_test.cpp",
                      "v18/tests/lt_motion_catalogue_test.cpp", "v18/tests/optical_motion_catalogue_test.cpp",
                      "v18/tests/verify_published_update.ps1", "v18/tests/test_selective_build.py",
                      "v18/tests/generic_instances_test.cpp", "v18/tests/raster_updates_test.cpp",
                      "v18/tests/scene_refit_test.cpp", "v18/tests/shadow_upload_rows_test.cpp",
                      "v18/tests/temporal_contract_test.cpp", "v18/tests/hotspot_bench.cpp",
                      "v18/tools/bench_hotspots_064.py", "v18/tests/cpu_executor_test.cpp",
                      "v18/tests/scene_transform_parallel_test.cpp", "v18/tests/test_cpu_pipeline_ab.py",
                      "v18/tests/draw_change_journal_test.cpp", "v18/tests/planar_shadow_footprint_test.cpp"}:
            pass
        elif path in {"v18/tests/optical_session_motion_test.cpp",
                      "v18/tests/optical-session/CMakeLists.txt",
                      ".github/scripts/warp_selective_build.py", ".github/workflows/warp-v18-targeted-build.yml",
                      ".github/scripts/warp_cpu_pipeline_ab.py", ".github/scripts/test-warp-lab-7min.ps1",
                      ".github/scripts/test-warp-lab-quick.ps1", ".github/workflows/v18-contracts.yml",
                      ".github/workflows/warp-benchmark-scripts.yml",
                      ".github/workflows/warp-optical-session-motion.yml",
                      ".github/workflows/warp-v18-paired-diagnostic.yml"}:
            pass
        elif re.fullmatch(r"v18/tools/scenarios/[A-Za-z0-9_.-]+\.(ps1|json)", path):
            overlays[path] = "tools/scenarios/" + PurePosixPath(path).name
        elif path in {"README.md", "v18/README.md"}:
            pass
        elif path.startswith("v18/docs/") and path.endswith(".md"):
            pass
        else:
            raise ValueError(f"{path}: no safe target mapping; use a full build")
    ordered = ["warp_viewer"] + ["warp_v18_backend_" + name for name in BACKENDS if name in targets]
    return {"schema": 1, "base": base, "head": head, "branch": branch,
            "targets": ordered, "overlays": overlays, "changes": changes}


def extract_verified(archive, destination):
    destination = Path(destination)
    destination.mkdir(parents=True, exist_ok=False)
    seen, size = set(), 0
    with zipfile.ZipFile(archive) as source:
        for entry in source.infolist():
            name = entry.filename.rstrip("/")
            parts = name.split("/")
            if (not name or "\\" in name or ":" in name or
                any(p in ("", ".", "..") for p in parts) or
                name.casefold() in seen or stat.S_ISLNK(entry.external_attr >> 16)):
                raise ValueError(f"Unsafe base archive entry: {name}")
            seen.add(name.casefold())
            size += entry.file_size
            if len(seen) > 100000 or size > 4 * 1024**3:
                raise ValueError("Base archive exceeds updater limits")
            target = destination.joinpath(*parts)
            if entry.is_dir():
                target.mkdir(parents=True, exist_ok=True)
            else:
                target.parent.mkdir(parents=True, exist_ok=True)
                with source.open(entry) as src, target.open("xb") as dst:
                    shutil.copyfileobj(src, dst, 1024 * 1024)


def prepare(args):
    plan = plan_build(args.base, args.head, args.branch)
    root = Path(args.directory)
    root.mkdir(parents=True, exist_ok=False)
    tag = release_tag(args.branch, args.base)
    release = json.loads(run("gh", "release", "view", tag, "--repo", args.repository,
                             "--json", "body,assets,isDraft"))
    manifest = json.loads(release["body"])
    if (release["isDraft"] or manifest.get("schema") != 1 or manifest.get("branch") != args.branch or
        manifest.get("commit") != args.base or manifest.get("asset") != ASSET or
        not re.fullmatch(r"[0-9a-f]{64}", manifest.get("sha256", ""))):
        raise ValueError("Base release identity is invalid")
    if len([a for a in release["assets"] if a["name"] == ASSET]) != 1:
        raise ValueError("Base release has no unique full archive")
    subprocess.run(["gh", "release", "download", tag, "--repo", args.repository,
                    "--pattern", ASSET, "--dir", str(root)], check=True)
    archive = root / ASSET
    h = hashlib.sha256()
    with archive.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    if h.hexdigest() != manifest["sha256"]:
        raise ValueError("Base archive checksum mismatch")
    runtime = root / "runtime"
    extract_verified(archive, runtime)
    archive.unlink()
    info = read_json(runtime / "BUILD_INFO.json")
    if info.get("branch") != args.branch or info.get("commit") != args.base:
        raise ValueError("Base package identity mismatch")
    if not (runtime / "CSE_WARP.exe").is_file() or not (runtime / "moteur3d_v16_core.dll").is_file():
        raise ValueError("Base runtime is incomplete")
    compat = read_json(runtime / "BUILD_COMPATIBILITY.json")
    if (compat.get("schema") != 1 or compat.get("architecture") != "x64" or
        compat.get("generator") != "Visual Studio 17 2022" or
        compat.get("qt") != "6.8.3" or compat.get("vulkan") != "1.4.309.0" or
        not re.fullmatch(r"14\.[0-9.]+", compat.get("toolset", ""))):
        raise ValueError("Base toolchain is incompatible; use a full build")
    write_json(root / "plan.json", plan)
    print("Targets:", " ".join(plan["targets"]))


def check_toolchain(args):
    root, build = Path(args.directory), Path(args.build)
    compat = read_json(root / "runtime/BUILD_COMPATIBILITY.json")
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8-sig")
    if "CMAKE_GENERATOR:INTERNAL=Visual Studio 17 2022" not in cache:
        raise ValueError("Unexpected CMake generator")
    compilers = list((build / "CMakeFiles").rglob("CMakeCXXCompiler.cmake"))
    if len(compilers) != 1:
        raise ValueError("Cannot identify the selected compiler")
    text = compilers[0].read_text(encoding="utf-8-sig").replace("\\", "/")
    match = re.search(r"/MSVC/([0-9.]+)/bin/", text)
    if not match or match[1] != compat["toolset"]:
        raise ValueError("Compiler toolset differs from the base; use a full build")


def find_binary(build, filename):
    hits = [p for p in Path(build).rglob(filename) if p.is_file()]
    if len(hits) != 1:
        raise ValueError(f"Expected one built {filename}, found {len(hits)}")
    return hits[0]


def exported_names(path):
    output = run("dumpbin", "/nologo", "/exports", str(path))
    names = set(re.findall(r"^\s*\d+\s+[0-9A-Fa-f]+\s+[0-9A-Fa-f]+\s+(\S+)", output, re.MULTILINE))
    if not names:
        raise ValueError(f"Cannot read exports from {path}")
    return names


def verify_core_abi(previous, current, retained=()):
    # The core exports compiler-generated inline symbols as well. Check the
    # actual imports of every retained PE file when those exports change.
    removed = exported_names(previous) - exported_names(current)
    if not removed:
        return
    for binary in retained:
        dependencies = run("dumpbin", "/nologo", "/dependents", str(binary))
        if not re.search(r"^\s*moteur3d_v16_core\.dll\s*$", dependencies, re.MULTILINE | re.IGNORECASE):
            continue
        imports = run("dumpbin", "/nologo", "/imports:moteur3d_v16_core.dll", str(binary))
        if "moteur3d_v16_core.dll" not in imports.lower() or re.search(r"\bordinal\b|^\s*[0-9a-f]+\s+#\d+", imports, re.MULTILINE | re.IGNORECASE):
            raise ValueError(f"Cannot verify core imports for {binary}; rebuild it")
        missing = [name for name in removed if name in imports]
        if missing:
            raise ValueError(f"{binary} imports removed core exports; rebuild it: " + ", ".join(sorted(missing)[:5]))


def assemble(args):
    root = Path(args.directory)
    plan = read_json(root / "plan.json")
    runtime = root / "runtime"
    check_toolchain(args)
    files = {"CSE_WARP.exe", "moteur3d_v16_core.dll", "BUILD_INFO.json"}
    replaced = {"cse_warp.exe", "moteur3d_v16_core.dll"}
    replaced.update("backends/" + target.removeprefix("warp_v18_backend_") + ".dll"
                    for target in plan["targets"] if target != "warp_viewer")
    retained = [p for p in runtime.rglob("*") if p.is_file() and p.suffix.lower() in (".exe", ".dll")
                and p.relative_to(runtime).as_posix().casefold() not in replaced]
    verify_core_abi(runtime / "moteur3d_v16_core.dll", find_binary(args.build, "moteur3d_v16_core.dll"), retained)
    for filename in ("CSE_WARP.exe", "moteur3d_v16_core.dll"):
        shutil.copy2(find_binary(args.build, filename), runtime / filename)
    for target in plan["targets"]:
        if target == "warp_viewer":
            continue
        name = target.removeprefix("warp_v18_backend_") + ".dll"
        dest = runtime / "backends" / name
        if not dest.is_file():
            raise ValueError(f"Base backend missing: {name}")
        shutil.copy2(find_binary(args.build, name), dest)
        files.add("backends/" + name)
    for source, relative in plan["overlays"].items():
        dest = runtime / relative
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, dest)
        files.add(relative)
    catalog = read_json(runtime / "tools/scenarios/catalog.json")
    for item in catalog["scenarios"]:
        if not item["enabled"]:
            continue
        name = item["file"]
        if not re.fullmatch(r"[A-Za-z0-9_.-]+\.ps1", name):
            raise ValueError("Invalid scenario filename")
        data = (runtime / "tools/scenarios" / name).read_bytes()
        if hashlib.sha256(data).hexdigest() != item["sha256"].lower():
            raise ValueError(f"Scenario checksum mismatch: {name}")
    version = read_json("v18/version.json")["engine"]
    info = read_json(runtime / "BUILD_INFO.json")
    info.update(branch=plan["branch"], commit=plan["head"],
                product=f"CSE-WARP-V{version['major']}.{version['build']:03d}-Windows-x64-{args.run_number}")
    write_json(runtime / "BUILD_INFO.json", info)
    with zipfile.ZipFile(root / MODULE_ASSET, "w", zipfile.ZIP_DEFLATED, compresslevel=1) as archive:
        for name in sorted(files):
            archive.write(runtime / name, name)
    print("Prepared", len(files), "updated files")


def main():
    parser = argparse.ArgumentParser()
    subs = parser.add_subparsers(dest="command", required=True)
    p = subs.add_parser("prepare")
    for name in ("base", "head", "branch", "repository", "directory"):
        p.add_argument("--" + name, required=True)
    for command in ("check-toolchain", "assemble"):
        p = subs.add_parser(command)
        p.add_argument("--directory", required=True)
        p.add_argument("--build", required=True)
        if command == "assemble":
            p.add_argument("--run-number", required=True)
    args = parser.parse_args()
    {"prepare": prepare, "check-toolchain": check_toolchain, "assemble": assemble}[args.command](args)


if __name__ == "__main__":
    main()
