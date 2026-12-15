# ZE2 CPU reference — 1000 synthetic cases

Base: d2cc45063117a52497a474d4d2b383bcf5e4ba44 (Build 19).
Seed 20261215; 1000 scenes, eight circular planar objects, 64x64 mirror samples per scene, randomized eye, depth, center and radius. Independent analytic reflected-ray intersections with circles, nearest-depth ownership. Baseline is a deliberately simplified partial-block model (12 spiral samples plus row-major fill to 24 of 64 blocks), NOT the shipped ZE2 implementation. Candidate is a complete inscribed regular polygon with sagitta <= 0.15 projected pixel, 8/12/16/24/32/48/64 sides, counted as n-2 triangles. No GPU runtime, textures, curved mirrors, scene mesh simplification or temporal motion measured.

| Metric | Baseline model | Candidate |
|---|---:|---:|
| Foreground owner recall | 0.361726173 | 0.991335204 |
| Foreground IoU | 0.448794481 | 0.993966837 |
| Cumulative modeled triangles | 384000 | 171628 |
| Max per case | 384 | 232 |

2245754 reference foreground samples. Zero cases with fewer correct foreground-owner pixels than baseline. These figures are not WARP performance estimates. Candidate reduces modeled triangle count 55.31%. Next runtime gate: actual indexed mesh proxies preserving silhouette/material boundaries, CPU reference captures, shared cache and budget accounting. Absolute ceiling requested: 400000 padded submitted triangles; current Build 19 runtime remains 120000. No renderer modification in this commit.
