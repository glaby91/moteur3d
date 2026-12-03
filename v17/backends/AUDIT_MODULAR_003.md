# Modular 003 — CPU surface extraction and preflight
Base 002: 62947457b87a38f245762d64f75c79641f14e902. No renderer build, no merge.
## Implemented
- Common authored emission (namespace-only extraction).
- Shared raster UV material scale and box projection; GPU vertex layouts unchanged (DX11 44 bytes vs Vulkan 36 bytes).
- LumaTrace CPU representative albedo, sRGB conversion, ray transparency extracted without changing formulas or ray-specific behavior. Raster transparency is a distinct contract, not silently replaced.
- Vulkan runtime installation and loader check; benchmark timing classification and scene-load measurement from earlier 003 commits.
## Executed checks
- 7 exact source equivalence checks against 002 (whitespace-normalized function bodies; emission namespace-only comparison).
- 20000 deterministic independent model assertions, 10,000 UV projections including normal ties and 10,000 ray transparency classifications. JavaScript float32 projection model; not native execution or image parity.
## Next gates
- Compile and run same-backend old/new exact image hashes, then DX11/Vulkan cross-backend visual comparisons. No GPU/FPS gain claimed.
- Audit shared immutable geometry descriptors and cache keys (scene identity/revision, material policy, texture settings, lifetime); do not introduce a second full mesh or force common GPU layout. Cache sharing not yet implemented.
- Prioritize DX11/Vulkan. Preserve LT2 shaders and specific algorithms unless measured major gain. No speculative reuse of mutable resources. CPU helper availability is not evidence that all three consume each helper.

## Follow-up — raster speed and minimal CI
- DX11 and Vulkan skip unused material UV-name lookups except Box/RoundBox; authored triangle UVs unchanged.
- Vulkan collects visible ranges once per frame, even when draw merging is disabled; the old merge option is preserved. Independent seeded model: 15000 assertions over 5,000 chunk sequences with both merge modes; primitive order and unmerged draw ranges preserved. Two-pass predicate evaluations in the model: 1019252 before, 509626 after. Not a frame-time measurement.
- Manual-only benchmark workflow, quick by default: 18 frames maximum (DX11/Vulkan/LT2, day/night, two direct frames and one preview per condition); full campaign opt-in. Runtime + Lavapipe explicit ICD, no production Vulkan version-policy relaxation. Actual Windows driver/WSI compatibility still untested.
- Source review: shared surface function names, namespaces, includes, CMake benchmark target and environment variable checked. No native build or real image parity performed. Further work: common conservative culling policy, per-slot transparent upload reuse (requires resource lifetime proof), scene cache sharing. No LT2 shader changes.

## Follow-up — Windows retry audit (2026-12-02)
- Latest failed run before correction: [46936324941](https://github.com/glaby91/moteur3d/actions/runs/46936324941). Vulkan SDK install, loader verification, and exact V17.639 scene verification passed. MSVC then stopped in the shared core because `v17/vulkan/m3d_vulkan_mesh.h` includes `m3d_surface_cpu.h`, which is located under `native_v14/src` but was not in the core include directories.
- Version axes checked: the executable and workflow are CSE WARP **V17.037**; the workflow deliberately links the shared engine core from **V16**; the scene fixture is independently pinned to **V17.639**. No V16 executable is selected as the product.
- Fix: expose the existing `native_v14/src` helper directory through the shared core target include path. No renderer formulas, public function signatures, backend module boundaries, shared surface helper bodies, or LT2-specific code changed.
- CI is locked to the short profile: DX11, Vulkan, and LT2; day and night; two direct frames plus one preview per condition; exactly 18 frame records. The workflow now rejects any other frame count or backend set and caps the benchmark step at 20 minutes. The full campaign option is removed.
- Five pre-build passes: (1) read the latest failing job logs and identify the first fatal diagnostic; (2) trace the missing header from the Vulkan mesh to the source directory and shared-core target; (3) verify the CPU helper namespace/call sites used by DX11, Vulkan, and LumaTrace and leave LT2-specific paths intact; (4) review the Windows PowerShell paths, environment setup, Qt/Vulkan ordering, CMake flags, and build target list; (5) simulate the requested target graph and quick profile matrix, confirming only the V17.037 frontend and Modular 003 benchmark are built and the benchmark expects exactly 18 frames.
- Previous source-only equivalence checks remain as recorded above; no native visual parity or FPS claim is made from those checks. Run 3 did not reach benchmark execution. Awaiting the corrected Windows run for compile and runtime evidence.

## Follow-up — Windows run 4 benchmark diagnosis
- Run [46941153946](https://github.com/glaby91/moteur3d/actions/runs/46941153946) compiled the **V17.037 application plus Modular 003 benchmark** successfully; the Vulkan loader and pinned V17.639 scene also passed.
- The smoke process emitted 13 frames: 12 successful (six DX11 and six LT2) and one failed Vulkan frame. The artifact identifies the only failure as `VSync OFF benchmark requires Vulkan IMMEDIATE present mode (unsupported by driver)`; the Actions runner uses llvmpipe/Lavapipe, which lacks IMMEDIATE.
- Correction is confined to the benchmark harness: request Vulkan's guaranteed `FIFO` present mode instead. This changes presentation pacing only; it does not change rendering, quality settings, shared CPU helpers, module revisions, or LT2 algorithms.
- The workflow still requires exactly 18 frame records and the DX11, Vulkan, and LT2 profiles. Five retry checks: (1) read the run log and artifact; (2) confirm 12/13 success and isolate the Vulkan mode failure; (3) verify Vulkan's FIFO fallback is guaranteed and direct presentation stays enabled; (4) verify no renderer or LT2 code changes; (5) simulate the quick matrix and PowerShell 18-frame/profile assertions.
- Next gate: Windows retry must compile, pass all 18 frame records, and upload the diagnostic artifact. No image parity or FPS claim is made by this smoke run.
