# Z Escargot 2 — Spiral Clustering (LT2 research)

The master and the existing LT2 renderer are untouched. This branch is based on the NRU014 beta only to inherit the corrected ZE010 baseline. No NRU runtime is used by ZE2. LT3/NRU Optical is a separate future experiment.

## Internal experiment

Three policies use the **same synthetic candidate pairs** for 48 distinct camera poses and 1, 4, 24, 64 or 620 planar receivers:

- A: legacy_model, approximate ZE010 admission (four main layers, twenty extra receivers, 75/25 partition, locked then nearest full-object admission).
- B: cluster_full, shared spiral source bank, per-receiver matrix, no fixed 24-receiver ceiling, coverage-first allocation of full original cost.
- C: cluster_lod, same shared bank plus projected-footprint tiers, coarse representation before rejection and a final upgrade pass.

Each runs at 120000, 250000, 300000 and 400000 padded triangle ceiling. Every source is synthetic. The six box charts are scanned in a genuine centre-out spiral exactly once per acquired source and retained across camera poses. The bank caps sample payload at 32 MiB; this is not total process/GPU memory. Each admitted pair exercises its own reflected-point transformation. Proxy triangle costs are modeled, not actual simplified meshes. No pixels are rasterized.

## Interpretation

Weighted coverage = sum of approximate reflected footprints of admitted pairs / sum of all candidate footprints. Footprints can overlap, so it is not visible image coverage or visual accuracy. Detail proxy = footprint-weighted fraction of original triangle count; it is not a quality score. Time is CPU allocation/planning and synthetic acquisition after candidate discovery, not full render or real ZE010 runtime. The old model does not reproduce BVH, partial locked blocks, extra-layer atlas packing or every policy of the shipped code. The comparison isolates admission and budget hypotheses, not claimed speedup over WARP.

## Gates

Verify all spiral grid locations visited once, mirror transform involution, no duplicate selected pair, padded ceiling, atlas payload budget. Do not select a production algorithm until actual V17.650 geometry and captured reflections are compared. Next stages: extract real source blocks, actual optical proxies with silhouettes and texture preservation, independent receiver masks and depth, inspect HD620 memory pressure and benchmark the 360-degree route and pool day/night. Keep ZE010 for small surfaces unless measured improvements justify substitution.

The 400000 ceiling is an experimental absolute maximum, not the normal target. 250000 nominal exterior and 300000 temporary headroom are candidates only.

## Passes 2–4

Sparse history and precomputed ranking (`fast_full`, `fast_lod`) must match the dense reference on every frame: exact selected pairs, counts, checksums, accumulated coverage/detail and memory payload. The measured timings exclude the parity check. The original modes remain in the benchmark. 100 configurations, 4800 frame plans, plus per-frame parity executions.

`spiral_proxy2_bench.cpp` is a second standalone test with real indexed proxy meshes and CPU triangle rasterization, per-facet mirror transforms, perspective-correct object-local colour and shared depth. Three synthetic canonical surface families (box, sphere, irregular radial surface) are acquired once in a centre-out spiral on six charts. LODs are real 12, 48, 192, 768, 3072 and 12288 triangles per object. Tested at 32, 64 and 128 pixels per mirror axis. The high-resolution reference shares the rasterizer; this tests approximation, not physical accuracy or real WARP materials. The adaptive pass selects the minimum LOD per family on 12 calibration views, then tests a separate 24-view trajectory with shifted mirrors and different camera positions. Reports aggregate silhouette IoU, foreground owner recall, RGB MAE and depth error; gate failures are explicitly reported. All meshes and bank payload are counted, but not total process/GPU memory. PPM images are actual software-rendered captures. This remains an experimental ZE2 component, not integrated in LT2, and does not modify NRU or LT3.

## Pass 5 — CPU proxy benchmark

Compared with 1b9b2b1 using GCC 14.2, C++17 -O3, eight runs per binary alternating AB/BA. Median process wall time including calibration and file output dropped from 828 to 597 ms. Calibration now renders 108 reference images instead of 324, retaining up to 12 images at a time (3 MiB pixel payload at 128 px with 16-byte pixels). Triangle bounds exclude rows and columns without a pixel centre, with padding for edge tolerance.

| Mirror axis | Adaptive before / after (ms) | Dense before / after (ms) |
| --- | --- | --- |
| 32 | 0.120 / 0.114 | 1.617 / 1.176 |
| 64 | 0.231 / 0.229 | 1.836 / 1.531 |
| 128 | 0.601 / 0.591 | 2.597 / 2.335 |

Values are medians of the 24-view means. Small adaptive differences may be timing noise. A separate local comparison called both raster functions on each of the 1,584 render inputs of the optimized benchmark. All 11,354,112 pixels matched exactly in RGB, owner and depth. All three holdout gates passed at 1,548 triangles. These measurements cover synthetic CPU proxies only. Actual LT2 GPU performance and stability on the pool and geodesic scene remain unmeasured.
