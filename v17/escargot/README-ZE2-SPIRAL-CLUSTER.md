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
