# Z Scene Compiler 001 — first beta

Source MASTER: V17.634 release, archive SHA256 f975639311e5b5d48ae996ac1f4f986994b232befb29617290f51bdf2bfbb703.
LT: V17.636 remesh beta, provided separately. DX11 and Vulkan: independent identity profiles; no new simplification at this stage. The native loader accepts their existing v16 manifest. MASTER is editable. The beta packager rejects impossible budgets; it is not yet a generic remesher/simplifier or incremental compiler.

Extract the four profile ZIPs to the same directory (the common Z_SCENE_SET.json is identical).
Start: moteur3d_v17.exe --scene-set <root> --profile master|dx11|vulkan|lt|auto
Or install under scene-profiles/ beside the executable. Auto: LT on Windows, Vulkan if available on other platforms, otherwise MASTER. Explicit failure for incomplete index or unavailable backend. Legacy startup unchanged. Compiled profile pins its backend; restart to change profiles (no two simultaneous scene runtimes). In-place switch and incremental compilation remain future work. MASTER supports all available backends. Do not edit compiled derivatives.

Benchmark: use Python 3 and v17_lt2_campaign.exe from a build containing ZSCENE PHOTO 001. Run the launcher with --views 100. Existing 29 camera poses plus deterministic nearby candidates (review for obstruction), 1920x1080, 14:45 and 23:00, MASTER and corresponding compiled profile, DX11/Vulkan/LT1/LT2. Backend batches, lossless PNG, complete camera groups only, 90,000,000 bytes / archive, max 10 ZIPs. Capture native timings with readback; do not equate to direct presentation FPS. No upload or compile automatically.

Preflight: actual extracted packages checked offline (object IDs, material/parent/position/size, shared referenced material/PBR/light/camera/environment hashes, face limits, finite UV/geometry, indexed faces, triangle counts). 5,466 objects each. Native GPU capture and startup not executed; no approval yet. Do not merge master before benchmark and approval.

## Commands
Python 3.10+ and NumPy required for package creation. The benchmark launcher uses the Python standard library.

```powershell
python tools/z_scene_compiler/z_scene_compiler.py --master <V17.634 directory> --lt-beta <V17.636 directory> --out ZScene001 --max-dx11 2000000 --max-vulkan 2000000 --max-lt 2000000
python tools/z_scene_compiler/z_scene_benchmark.py --exe <path-to-v17_lt2_campaign.exe> --scene-set ZScene001 --out benchmark-zscene --views 100
```

The budget is a conservative count of all expanded triangles, not the count submitted per frame. DX11/Vulkan profiles initially use an identity transform. The LT remesher is not yet a general source-to-profile implementation; this pilot takes the validated beta geometry explicitly. A lower budget that cannot be satisfied is rejected without modifying inputs. Sidecars are discarded and must be rebuilt by the existing native loader/precompiler.

Tests performed offline: real inventory of both source archives; exact SHA-256 of original V17.634 release archive; four resulting ZIP CRC checks; refusal of max-dx11=1 without publishing output; Python syntax check; synthetic 48 Full HD PNGs (3 complete camera groups, 8 backend/variant runs, 2 hours) successfully packaged; impossible 100-byte archive cap rejected. No native engine compilation, startup, render or FPS test performed.
