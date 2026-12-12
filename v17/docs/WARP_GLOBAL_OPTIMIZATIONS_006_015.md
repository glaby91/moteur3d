# WARP global optimizations 006–015 — source integration

Five prior changes and Snail Vision remain untouched. No C++ compilation or hardware timing performed.

- 006 Pattern: classify once per material generation, keep original pattern string for the seed and cache key.
- 007 Image: transfer vector ownership into final/filtered QImage; raw intermediate progressive frames retain their previous copy path. Native direct rendering unchanged. The native loader retains its DLLs (PreventUnloadHint).
- 008 BVH Stack: remove value initialization; push writes every slot before pop; overflow unchanged.
- 009 Texture Read: bulk little-endian reads in the legacy M3D1314 binary parser, byte conversion on big-endian, existing truncation and bounds checks kept. Not the V17 JSON loader.
- 010 Cache Disk: amortized per-build scan; initial scan, threshold-triggered prune, final reconciliation after writes. 4 GiB target retained, failures/concurrent processes can temporarily exceed it. QSaveFile/checksum unchanged.
- 011 Material ID: worker-local 256-entry classification cache, tracked scene identity/revision invalidation, untracked scenes classified without cache. Existing legacy aliases, including sports prefix, and authored overrides preserved. No public Scene/Material ABI changes.
- 012 Noise: skip the fine hash except concrete/plaster. Coarse noise still required by roughness.
- 013 AA: cache the original scalar luminance formula, including its legacy channel coefficients; fallback on allocation failure, unchanged AVX2 path.
- 014 Work: deliberately not integrated (load-balance concern).
- 015 Mip Memory: reserve three mip level vectors on cache miss.

Only modified module owners increment revisions. New optional legacy parser registry entry; no engine version increment. All source changes remain pending native compilation and rendering validation. No new runtime algorithm flags or shader changes.
