# Z Scene Compiler 001 — first beta

Source MASTER: V17.634 release, archive SHA256 f975639311e5b5d48ae996ac1f4f986994b232befb29617290f51bdf2bfbb703.
LT: V17.636 remesh beta, provided separately. DX11 and Vulkan: independent identity profiles; no new simplification at this stage. The native loader accepts their existing v16 manifest. MASTER is editable. The beta packager rejects impossible budgets; it is not yet a generic remesher/simplifier or incremental compiler.

Extract the four profile ZIPs to the same directory (the common Z_SCENE_SET.json is identical).
Start: moteur3d_v17.exe --scene-set <root> --profile master|dx11|vulkan|lt|auto
Or install under scene-profiles/ beside the executable. Auto: LT on Windows, Vulkan if available on other platforms, otherwise MASTER. Explicit failure for incomplete index or unavailable backend. Legacy startup unchanged. Compiled profile pins its backend; restart to change profiles (no two simultaneous scene runtimes). In-place switch and incremental compilation remain future work. MASTER supports all available backends. Do not edit compiled derivatives.

Benchmark: use Python 3 and v17_lt2_campaign.exe from a build containing ZSCENE PHOTO 001. Run the launcher with --views 100. Existing 29 camera poses plus deterministic nearby candidates (review for obstruction), 1920x1080, 14:45 and 23:00, MASTER and corresponding compiled profile, DX11/Vulkan/LT1/LT2. Backend batches, lossless PNG, complete camera groups only, 90,000,000 bytes / archive, max 10 ZIPs. Capture native timings with readback; do not equate to direct presentation FPS. No upload or compile automatically.

Preflight: actual extracted packages checked offline (object IDs, material/parent/position/size, shared referenced material/PBR/light/camera/environment hashes, face limits, finite UV/geometry, indexed faces, triangle counts). 5,466 objects each. Native GPU capture and startup not executed; no approval yet. Do not merge master before benchmark and approval.
