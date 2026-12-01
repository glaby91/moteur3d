# LT2.010 A2 — hostile ten-pass audit (source only)
Base 31376e3, no shader, workflow, scene or version bump. The native implementation is uncompiled. All numerical tests below are an independent JS model, not a proof of native behavior.
## Findings and corrections
1. Invalid camera: reject excessive eye coordinates and invalid solar direction; legacy fallback on invalid screen.
2. Projection: double arithmetic, actual basis norms and outward sphere rounding; conservative intervals, no occlusion claim.
3. Near-plane: reject conservative side-plane misses before full-screen fallback (old near-plane crossing far outside view ranked full screen).
4. Overflow: clamp the uint32 budget before multiplication; existing native byte guards retained.
5. Solar jitter: hysteresis -0.08/-0.04 and 0.16/0.20; no toggling at the former threshold.
6. Translation with rotation: update LOD eye only on LOD movement, not every view refresh. Accumulated 4 cm increments reproduce the old issue.
7. Unstable partition: rank first, then distance buckets within each rank. No claim of stable order within a bucket.
8. Passive receivers: geometry-aware promotion of already requested shared slots; no new tokens or requests. Their local light hint remains zero.
9. Cache: skip pure view refresh after the work queue drains; opt-in snapshot at plan build (no per-triangle getenv). Random epoch, alias and fade model; repeated changing light epochs can still postpone optional work by design (LT1 center fallback). Actual GPU hazards not tested.
10. Memory: 64-bit payload arithmetic, uint32 token and upload bounds. Candidate-size range model is conservative, not native sizeof measurement. Existing 256 MiB CPU / dynamic GPU cap unchanged. No new GPU buffer or extra ranking array.
## Reproducible model results
```json
{
  "checks": 4667235,
  "passes": [
    47,
    143850,
    20006,
    50048,
    20001,
    1001,
    4001,
    10000,
    4374693,
    43588
  ],
  "visibleSpherePoints": 93849,
  "oldSkyFlips": 19999,
  "newSkyFlips": 0,
  "oldLOD": 0,
  "newLOD": 142,
  "oldOrderFailures": 2000,
  "memoryRejected": 16414,
  "scope": "independent JS model, not C++ or GPU"
}
```
Run node v17/tools/lumatrace2_010_hostile_preflight.js. Model counts individual assertions, not independent native test cases. No build or workflow launched. Outstanding: real Z-prepass visibility, luminance per tile, timing on HD620, native shader/driver and seam validation. Secondary views are still not separately ranked; offscreen jobs are never removed. The actual native per-frame CPU cost and visual quality require benchmarks. If the scene is in motion with continuous epoch changes, convergence is not guaranteed until stable.
