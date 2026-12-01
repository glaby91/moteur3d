 # Windows package: one launcher

19 existing launchers are moved to tools/launchers, their package-root references adjusted. CSE_WARP.bat exposes the engine, LT2, LT1/LT2 benchmark, route, grouped tests and advanced options. Original scripts are backed up with .original suffix. Existing PowerShell scripts stay at package root to preserve scene discovery and telemetry. Personal batch files, scenes, results, executables and DLLs are untouched. The packaging workflow asserts exactly one root BAT. Static inventory checked; Windows runtime validation pending. No new build requested.
