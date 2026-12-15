# ZE2 shared vertex lighting on D3D11

[Windows package run](https://github.com/glaby91/moteur3d/actions/runs/49391737213) and [CPU tests](https://github.com/glaby91/moteur3d/actions/runs/49390173243).

## Launch

- LANCER_WARP.bat keeps the ZE2.006 CPU traversal with direct vertex lighting.
- LANCER_ZE2_GPU.bat selects shared lighting with CSE_WARP_ZE2_SHARED_LIGHT=1.
- BENCH_ZE2_1080P.bat runs both modes at 1920 by 1080, day then night, reversing the order at night. Each process runs one cold frame and three laps of 98 frames. The CSV excludes the cold frame and first lap. The ZIP also includes raw frame logs and three captures per mode and time of day. The tool uses synchronous planning, MSAA 1 and 256 px textures. The automated software check uses the same script with -Smoke at 320 by 180.

## What changes

The resident scene buffer, source ordering, geometry quota, alpha order and per-receiver transformations are unchanged. Each matching original triangle range (first, count) is identified in a temporary CPU index. Blocks that occur at least twice have one lighting record. The original plan remains untouched. For the temporary upload the low six bits store the triangle count and upper bits hold a one-based offset. The tail of the buffer lists the repeated ranges for the compute pass.

At most 60000 repeated triangles can occur in a plan of 120000 padded triangles. The additional R32_FLOAT buffer contains 180000 vertex intensities, 720000 bytes, excluding metadata and CPU scratch. A compute group evaluates one distinct repeated block. Scissors, depth, UV, textures and reflection transforms remain specific to each mirror. Each new plan recomputes shared light values. A single receiver or a saving below 1024 triangles or below 10 percent uses direct lighting. Failure to allocate or compile the optional path also selects direct lighting.

## Validation

Compare extracted [006](https://github.com/glaby91/moteur3d/actions/runs/49387205640) and [007](https://github.com/glaby91/moteur3d/actions/runs/49389767825) software-validation archives with
`python v17/tests/ze2_compare_lighting.py path/to/006 path/to/007`.
All 33 frame signatures and nine PNGs matched. Each four-view exterior orbit reused 122531 of 288937 triangle lighting evaluations (42.41 percent), and each interior turn reused 199328 of 380283 (52.42 percent). GPU counters report logical lighting work saved, not changes to triangle count, shader invocations or frame rate. The extra upload per four views was 8520 and 20584 bytes respectively. No reuse occurred in the pool or ZE010 control.

The software driver did not establish a frame-time advantage. Daytime exterior optical-pass median moved from 14.85 to 14.72 ms, nighttime from 14.51 to 15.10 ms. Four samples per phase are too few to generalize. The shared option adds shader setup and dispatch overhead. Keep direct lighting as the default until hardware measurements show a repeatable benefit.

## Spiral mesh experiment

The first globally chosen 1212-triangle candidate failed the 32-pixel RGB error gate (0.284 versus 0.25). The revised standalone test selects one grid pair for each trajectory from 36 combinations, using 32 calibration poses. A shared spiral sample bank supplies both vertices and midpoint estimates for diagonal choice. Holdout angles differ from calibration angles. Four trajectories times four resolutions times 64 poses give 1024 synthetic renders. All 16 aggregate groups passed IoU and owner recall at least 0.97, RGB MAE at most 0.25 and mean depth error at most 0.012. Counts were 1548, 1212, 1188 and 1188 versus 1548 each for the baseline, a mean reduction of 17.05 percent. This is a trajectory-specific synthetic prototype. No scene mesh is replaced in the Windows build.

## Package 009 paired run

The packaged PowerShell script passed the short Windows test. Within the same job the direct and shared launch modes matched on all 22 day/night plans and all six captures. The ZE010 control also completed. The nine archived baseline/shared PNGs and 33 plan signatures still match 006. Median wall times in ms follow, using four frames per orbit or turn and a single pool frame.

| Route | Direct | Shared |
| --- | ---: | ---: |
| Exterior day | 194.92 | 195.16 |
| Interior day | 116.87 | 116.82 |
| Pool day | 77.72 | 77.75 |
| Exterior night | 187.06 | 187.27 |
| Interior night | 117.15 | 116.81 |
| Pool night | 77.99 | 77.80 |

The small differences do not demonstrate a speedup. Hardware 1080p and continuous motion are unverified.
