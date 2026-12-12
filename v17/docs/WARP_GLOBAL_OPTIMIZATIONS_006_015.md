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

## Source and independent numerical preflight

- Reversed the mechanical material-tag substitutions in the shading implementation: the original function bodies match exactly after reversing 82 material-name comparisons and the sports-prefix condition. The original texture generation loop matches exactly after reversing 30 pattern comparisons and the guarded fine noise evaluation.
- Executed independent Python/NumPy models using deterministic seed 20261212: 3,226,153 scalar AA output pixels compared across seven dimensions (including tiny images and 1080p); 2,097,152 packed 16/32-bit texels decoded against explicit byte shifts; 337,948 LIFO pops in 1,000 randomized sequences with overflow. No mismatch. These are models, not compiled C++ tests.
- Registry preflight: 43 modules, 153 unique sources, no missing or duplicate source or invalid dependency.
- Remaining checks: native build, Qt buffer cleanup and progressive frame lifetime, actual legacy binary parser truncation/endian tests, cache eviction under concurrent writes and real frame timing. No CI requested.

## 016 — Z Pacing (2026-12-12)

Bounded circular history (5000 samples) for frame pacing, independent of renderer. The oldest slot is overwritten in O(1); chronological snapshot is created only on explicit export. Existing statistics, CSV/JSON fields and reset semantics retained. The capacity remains unchanged. Deterministic JS model check: 120000 reference comparisons across capacities 0, 1, 2, 7, 32, 5000; 1056 resets; no mismatch. In a 36000-frame session, 154969000 element shifts avoided (theoretical; no native timing). UI revision 008; engine/LT revisions unchanged. No native build performed.
