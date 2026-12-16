# Z Depth independent research — LT2.5 / LT3

## Executed on 2026-12-16
Python/NumPy, seed 14025, OPENBLAS_NUM_THREADS=1, 1000 deterministic synthetic scenes, 128 candidate boxes and 6 potential opaque rectangle occluders per scene. 126474 boxes wholly beyond near plane. Two experiments on same scene distribution, not 2000 unique scenes.

zdepth_lab.py: screen AABB quad 57315 (45.32%), four 2D support inequalities 57315 (45.32%), tighter analytical wall plane 57864 (45.75%), grid8 33983 (26.87%), grid16 43891 (34.70%), grid32 49627 (39.24%). No failed sampled ray witness for any candidate. Python candidate-loop times 0.484/0.277/0.445/2.536/2.976/4.855 s respectively; not full frame, not hardware results.

zdepth_cone.py: 8 projected corners vs direct 4 cone planes both 57477 (45.45%), equal masks every scene. Sampled 27-point ray witness zero failures (59133 witness-covered boxes, witness is not exhaustive). Candidate-loop times 0.811 vs 0.254 s, projection preparation excluded from first time. No HD620 gain claim.

## Preferred candidate
An actual convex opaque quadrilateral defines four inward planes through the camera. For each existing AABB center c and half extent e, prove each plane contains the entire box using dot(n,c)-dot(abs(n),e)>margin (camera-space coordinates). Also require nearest box depth strictly behind the farthest occluder depth. No target projection, grid, extra GPU pass, temporal cache, or geometry reorder. World-space conversion of planes could reuse existing AABBs without transforming corners. Fail open for near-plane intersection, uncertain coverage or numeric bounds. The plane support rule is exact in real arithmetic for an AABB, but implementation needs robust outward/inward bounds, raster sample coverage margin, and proper occluder provenance.

## Integration gates
Do not use arbitrary AABBs as opaque occluders. Use certified actual closed opaque geometry/rectangles only, no openings, alpha, transparency, clipping or moving geometry unless separately certified. Verify geometry exists in the same primary view and depth state, camera and geometry revision match. Never remove triangles from lighting, shadow, reflection, secondary or ray-tracing source data. Compare independent native MSAA8 screenshots, depth, camera motion and near-plane edge cases; include CPU time and draw-call fragmentation. No new runtime switch or integration until native scene audit; keep profile 88 reference. No master change. 014 depth ordering remains experimental.

Other axes: shader audit of PSMain identifies uniform light direction normalization and material-invariant scalar expressions as candidates for precomputation, subject to float precision/bitwise parity; don't interpolate nonlinear lighting. No shader or memory change validated yet.
