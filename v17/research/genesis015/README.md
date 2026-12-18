# GENESIS015 — autonomous compute setup replay (V17.047)

Reference: physical Intel HD 620 GENESIS014, 1280x720, 3.86M opaque triangles,
two rounds, moving camera, day/night. opt-compactp-16 averaged 44.7673 ms
GPU, 33.5754 ms visibility, 91.0154 ms wall; opt-compactp-8 57.8757 ms GPU;
DX11 33.6428 ms GPU, 74.1843 ms wall. DX11 is a different rendering path,
not the pixel-exact reference. GENESIS014 physical tests had zero hash
mismatches against compactp-8 in 480 matched frames. GENESIS015 is not yet
physically measured.

## Candidates

- compactp and compactdirect 16/32/64 lanes; direct retains immutable XYZ
  without changing primitive order (139 MB extra for the test scene).
- compactadapt8: queue tiny footprints on up to eight lanes; other
  footprints use selected lanes; compactadapt8direct combines direct XYZ.
- compactprepared: cache oriented edge coefficients, positive area,
  original Z terms, original ID, conservative box and scan decision.
  Reuse these values in depth and owner replay; preserve division and
  sample tests exactly. No approximate reciprocal. 76 vs 40 bytes per
  record; bounded at 1,048,576 records (79.69 vs 41.94 decimal MB maximum).
- compactband: subdivide only projected rows into disjoint bands of
  max(16, lanes); preserve original scan decision and depth expressions.
  Records can increase, overflow falls back to original exact raster.
- compactprepareddirect and compactbanddirect combine the immutable cache.

No production default or visual-quality change. This still uses D3D11
compute to submit HLSL, not fixed-function triangle rasterization.

## Verification

Standalone WARP checker covers 2386 reproducible cases, 21 modes per case,
1/2/4/8 MSAA, 1..64 lanes, forced bounded-pool overflow, ties and clipping,
indexed and direct input, and actual split bands. Full engine tests compare
PNG and moving-frame hashes to compactp-16 (fixture to Pineda). Software
WARP validation must not be interpreted as physical HD620 performance.

Run BENCH_GENESIS015.bat from the complete package. Default 720p, 4 cameras,
3 frames per pose, 2 rounds, reverse order. Add -SweepLanes for extended
combinations or -NoDetail to measure without added timestamp queries.
Inspect ab-summary.csv (exact matching frames, GPU/wall time),
modes-status.csv, phase-status.csv, phase-summary.csv. Detail measures
intervals inside visibility: initial (includes setup/uploads/clear),
build, indirect args, depth, owner, tail (includes fallback). If timestamp
counts do not match the known warmup + frame sequence, reject that round's
phase samples. GPU timings are not instruction-cycle or EU utilization
measurements. Retain the winning exact variant only after physical A/B.
