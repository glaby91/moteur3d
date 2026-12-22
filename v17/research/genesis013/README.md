# GENESIS013 / WARP V17.045 - HD620 cost profile

Based on GENESIS012 (V17.044) and the physical Z-HLSL 002 G64 test at 2M work items. Indexed scatter was much more expensive than sequential access; variable unsigned division/remainder and contended atomics were expensive. Conservative scanline reciprocal improved the synthetic kernel, not necessarily full-frame FPS. These measurements do not select a group size or prove a gain in WARP.

Changes:
- Existing GENESIS modes keep group=64 and the same configurable lanes per triangle. Exact shift/mask for powers of two; clip polygon wrap uses compare instead of integer remainder.
- Reject triangles wholly outside the depth interval and skip clipping for wholly inside triangles. No approximate depth interpolation.
- Approximate reciprocal only for conservative scanline bounds, with increased guard and no narrowing for extreme/nonfinite bounds. Exact per-sample coverage, depth and original owner tie rule remain unchanged.
- LT2/LT2.5 surface and probe grid coordinates use exact quotient/remainder decomposition. All real compute entry points compile with the same profile.
- Optional tileowned mode: one writer per sample, reads one bounded tile bin, exact depth/owner reduction in registers. Existing record and tile overflow repair is retained. It removes raster-stage contention, NOT bin allocation atomics. Dense tile gathering may be slower. No automatic selection.
- Indexed vertex layout is NOT expanded or reordered: synthetic direct-address identity indices do not establish parity or memory benefit for real deduplicated scenes. Existing direct nonindexed path is retained.

`CSE_WARP_GENESIS013_OPT=0` before device creation selects GENESIS012 arithmetic; unset or 1 selects GENESIS013 on this branch. `tileowned` is never auto-selected. This is an experimental branch, not a production replacement.

The complete benchmark package contains `BENCH_GENESIS013.bat`. Optional parameters `-IncludeTileOwned -SweepLanes`; default 720p, 1x MSAA, 4 camera positions, day and night, moving camera, 3 timed frames per position. `ab-summary.csv` pairs old/new camera/hour/frame with matching frame hashes, GPU time and CPU submit time. `opt-dx11` isolates the LT shader changes against DX11; other prefixed modes include both LT and visibility changes. Increase `-Frames` for repeated trials. Synthetic Z-HLSL 003 sweep remains separate because real-scene complexity is not controlled by merely changing a triangle count.

CI first compiles all LT shaders in both profiles and verifies 2386 deterministic visibility cases (9 candidate paths each, exact uint depth and owner, with forced overflow). Then builds the complete package, tests MSAA 1/8 fixture images and full V17.650 reference scene on software WARP. Physical HD620 validation is required for actual performance and instruction cost; WARP CPU timings are correctness evidence only.
