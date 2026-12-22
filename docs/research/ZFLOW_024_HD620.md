# Z-FLOW 024 — native HD620 saturation sweep
Source: actual ZFLOW_024-20261216-232428588.zip, directly parsed CSV, reflection and log. 48 unique rows, 5,603,472 timed rays, no missing values, validated=1 and warp=0 throughout, positive GPU timings. Intel 8086:5916. ZIP contains only sweep (bench.log, bench.err, SUMMARY.csv, ZFLOW_021_REFLECTION.csv, ZFLOW_024.csv); no retirement profiles, EU or process CPU data. Do not infer changes to EU metrics from this archive.
## Median throughput Mrays/s
rays/group | random | sorted
8195/16 |31.949446|38.716690
8195/64 |31.918336|38.823685
65539/16 |51.332886|57.202062
65539/64 |51.139290|57.019586
131075/16 |53.774574|58.992097
131075/64 |53.349601|58.616169
262147/16 |55.074084|60.230458
262147/64 |54.585747|60.208555
24/24 paired sorted wins, across all sizes/groups/repeats. Best median group16 sorted 262147, 4.352399ms, min/max 59.778363/60.669545 Mrays/s; +5.2942% vs 65539, +2.0992% vs 131075. Group16 vs64 median at largest size +0.03638%; essentially tied. Coherence median throughput gain at group16 from +21.1811% at 8195 to +9.3626% at 262147. Diminishing returns; not a proved physical saturation limit. Larger batch increases latency and memory, avoid blindly choosing largest for frame rendering. Same shader DXBC counts at both groups: 41120 bytes,1487 instructions,29 temps,256 array entries,55 static/75 dynamic flow,19 texture-load,284 float/292 int/297 uint instructions. X4714 warning for group64 not proof of actual spill. Sorted inputs prepared outside timer, no production net gain or FPS claim.
Next: run full ZFLOW_024.bat (not RAPIDE) to get yield1/yield3/map3/map6 CPU consumption, completed throughput and ComputeBasic occupancy/stall. Current ZIP does not identify which launcher actually used, only lacks profiles. Prioritize useful throughput and reduced CPU consumption at adequate latency. Production unchanged.
