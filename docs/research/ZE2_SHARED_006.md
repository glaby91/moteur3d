# ZE2 shared traversal 006

[Windows 006](https://github.com/glaby91/moteur3d/actions/runs/49387205640) at 2e53be6 compared with [005](https://github.com/glaby91/moteur3d/actions/runs/49384806741). Use LANCER_WARP.bat for ZE2. The 010 and 008 launchers are still available.

The CPU traverses the source BVH for up to eight atlas tiles together. Per-eye distance and history keys are computed once per candidate. A heap emits locked sources first and nearest sources next, with deterministic object ID ties. The existing quota ends selection. Tile queues are reused across batches within a plan. Extra temporary memory scales with eight candidate lists. The four primary layers keep their usual ranking and asynchronous preparation. The GPU already holds one source geometry buffer. Reflected eyes, visibility, history, depth and GPU draws remain independent. No change to source LOD or spiral acquisition.

## Windows software measurements

Microsoft Basic Render Driver at 320 by 180 with synchronous planning. Each orbit and turn has four samples per mode. Times below are medians in milliseconds across separate CI runs.

| View | Rank 005 / 006 | Plan 005 / 006 | Wall 005 / 006 |
| --- | ---: | ---: | ---: |
| Exterior day | 38.15 / 3.56 | 40.65 / 5.89 | 273.09 / 210.49 |
| Interior day | 47.17 / 3.39 | 49.13 / 5.18 | 179.39 / 132.82 |
| Exterior night | 38.00 / 3.58 | 40.45 / 5.85 | 265.37 / 202.83 |
| Interior night | 46.92 / 3.41 | 48.68 / 5.09 | 179.25 / 124.61 |

The single daytime pool frame took 77.72 then 93.34 ms. The unchanged ZE010 control also went from 77.76 to 94.00 ms. No attribution is possible from a single sample. Night pool was 77.71 then 77.70 ms. These are software results, with no hardware FPS estimate.

Extract both software-validation archives and run
`python v17/tests/ze2_compare_shared.py path/to/005 path/to/006`.
All 33 frame signatures and selected counters matched across 010 day, ZE2 day and ZE2 night. Nine PNGs matched byte for byte. Remaining grey panels are unchanged. Continuous movement, target hardware and high-resolution performance still require measurement.

## Local diagnostic

An isolated GCC harness with synthetic source boxes compared the two ranking paths on 1024 poses, 8704 tile queries and 41091 selected pairs. IDs, distances and ordered block indices matched. In a separate dense test with 8192 sources and 60 correlated tiles per pose, grouping eight reduced physical node visits from 1020842 to 171690 compared with one tile per traversal. The telemetry counter still reports logical per-tile visits. Most of the speedup on scattered views came from avoiding repeated key calculations and full sorting. The local harness used extracted methods and stub scene types. The Windows comparison above exercises the integrated engine.
