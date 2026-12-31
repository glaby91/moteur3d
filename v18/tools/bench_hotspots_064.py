"""Run CPU-only WARP V18.064 hotspot comparisons using a C++17 compiler."""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
NATIVE = "experiments/2026-10-30-cote-ete-gt/native_v14"

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", default="b8acba4ec6fc6116d4baec1870013a8ea9d61fc1",
                        help="Git commit containing the reference scene_refit.h")
    parser.add_argument("--cxx", default=os.environ.get("CXX", "g++"),
                        help="GCC/Clang C++ compiler command")
    args = parser.parse_args()
    old = subprocess.check_output(
        ["git", "show", f"{args.base}:v18/backends/scene_refit.h"], cwd=ROOT, text=True)
    old = old.replace("../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_lumatrace_bvh4.h",
                      (ROOT / NATIVE / "src/m3d_lumatrace_bvh4.h").as_posix())
    old = old.replace("namespace cse::warp::v18backends", "namespace cse::warp::ref_reference")
    with tempfile.TemporaryDirectory(prefix="warp-hotspots-") as directory:
        path = Path(directory)
        (path / "old_scene_refit.h").write_text(old, encoding="utf-8")
        exe = path / ("bench.exe" if os.name == "nt" else "bench")
        subprocess.run(shlex.split(args.cxx) + [
            "-std=c++17", "-O3", "-DNDEBUG", "-I", str(ROOT / NATIVE),
            "-I", str(path), str(ROOT / "v18/tests/hotspot_bench.cpp"), "-o", str(exe)
        ], check=True, cwd=ROOT)
        subprocess.run([str(exe)], check=True, cwd=ROOT)

if __name__ == "__main__":
    main()
