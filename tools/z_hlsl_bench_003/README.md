# Z-HLSL BENCH 003 — triangle capacity and scaling
Independent D3D11 SM5 hardware benchmark for CSE WARP. Does NOT render the WARP scene or predict actual engine frame rate.

## Two launchers
- **BENCH_Z_HLSL_003.bat**: global synthetic workload at 1.5M..4.0M in 100k steps (26 sizes), plus 8M. Ascending and descending, 5 repetitions, G64. 54 allocation/run points, 810 timed test passes + 540 reference passes. A second 8M failure is recorded rather than silently skipping the rest.
- **BENCH_Z_HLSL_003_MICRO.bat**: all 65 instruction microbenchmarks at 2M, 4M, 8M; default G64, 5 repetitions. Optional -AllGroups runs G32/64/128/256 and can take much longer.
- Both accept -Group 32/64/128/256, -Reps 3..9, -Gpu N or -AllGroups. Run on AC power and close competing GPU apps. Return the timestamped ZIP. Full Micro is intentionally separate because of its duration.

## Global profiles
One pass per triangle (not a loop of artificial repeated operations):
- global_geometry: indexed geometry reads, reciprocal projection, edge/area, depth.
- global_coherent: same projection, plus position and two attribute streams, texture sample, shared visibility atomic max, output.
- global_scatter: identical shader and operation count to coherent; changes runtime lookup pattern to scattered addresses across the complete population.
Visibility uses a synthetic 1366x768 grid and clears the atomic buffer; clear GPU time is separately timed and added to compute time. This is a compute workload proxy, not exact raster coverage, no final image, no actual WARP FPS, no direct EU occupancy or guarantee of equivalent appearance. Sampled triangle and visibility outputs must be deterministic.
The atlas is fixed at 2048²×16 RGBA8. Position, attribute and atlas random seeds are fixed independently so data prefixes and atlas do not change with N. No geometry pages are streamed out or released between dispatches. Physical pages contain at most 2^22 vertices (50,331,648 bytes each); six page slots per stream, shifts/masks plus static resource selection. All allocated pages remain live and global vertex addressing can cross them. Same shader layout for every N. Unlike 002, its 2M timings must be remeasured due to the paged format. Actual GPU allocation/residency is not guaranteed by requested bytes.
Estimated resource bytes (exclude staging/driver padding): 2M 548,435,520; 4M 828,435,520; 8M 1,388,435,520. Atlas capacity fixed, geometry/indices/output/atomics scale with count. DXGI local/nonlocal per-process usage/budget sampled when supported.
Each point has raw queries, manifest, bytecode, sampled hashes, GPU compute/clear and wall times. Allocation/device or query failures logged, remaining points still attempted, partial ZIP retained. Full sweep reports paired directional medians, disagreement, noise, ms per million and throughput. A candidate knee requires 3 consecutive 100k points with qualified normalized cost >=125% of median early baseline (1.5..1.9M, at least 3 qualified points); per-point qualification requires both directions, identical sampled hashes, each MAD <=15%, direction difference <=15%. This is a screening heuristic, not evidence that the hardware has a physical fixed triangle limit. Time-budget crossings 16.67/22.22/33.33 ms refer to the workload alone. 8M outside rupture detection.
Software smoke scales triangles down ~1024x and uses smaller pages; 2/4/8M logical points exercise 2/3/6 pages. Software timings are labelled software_only and cannot qualify as hardware knees.
