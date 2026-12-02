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
