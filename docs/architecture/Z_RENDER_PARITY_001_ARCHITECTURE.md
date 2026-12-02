# Z Render Parity 001 — architecture pass 004
Base 896628c03cbc7822765114463cd55eced38d9009. Source-only. No native build or master promotion.
## Implemented
- Common raster-light module: reference first 256, exterior-first traversal, same floating point packing, backend culling after reference cap. DX11 and Vulkan use it; legacy Vulkan 64-light UBO compatibility and 24,592-byte storage ABI unchanged.
- Common pure raster quality pack/unpack extracted verbatim (inline), atomic ownership remains single in original translation unit; no CMake or platform changes.
- Scene-resource policy: immutable identity/revision/pointer/count and texture reuse decisions extracted from DX11. No change to pending readback guard, failed-build invalidation or texture ownership. Explicit GPU unbind helper preserves call order and does not wait.
- No new dynamic allocations in extracted helpers; no performance gain claimed. No scene format, shader, BVH or backend-specific algorithm changes.
## Verification
1000 deterministic independent model cases, 9600 assertions, 14 source checks on proposed strings; all passed. JS model is not native execution. Re-run models with node v17/tools/zrender_architecture_preflight.js. Prior preflight reports remain historical.
## Still open
Native build and render A/B, wider texture upload/mip/budget commonization, shared immutable render request snapshot, legacy material name migration, GPU resource lifecycle separation (API-specific), and offline LT primitive/chart/bytecode preparation. Existing CSP001 BVH4 is already packaged; no speculative rewrite. CPU and Compute unchanged. These require further isolated changes and native tests; no claim that entire renderer is modularized.
