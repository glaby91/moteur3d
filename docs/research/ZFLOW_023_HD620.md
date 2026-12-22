# Z-FLOW 023 — native HD620 saturation and occupancy
Source: actual ZFLOW_023-20261216-231516298.zip read directly. 72 distinct native timing rows, 2,556,120 rays, all positive timestamps and validated=1, no missing values. Intel 8086:5916, warp=0. 4 successful profile logs with exact trace parity before/after, ALU tolerance verified by program. EU_SUMMARY.csv is blank/incomplete for all profiles (exit fields empty). Recover hardware data from raw weighted_metrics.csv (scope=session, slice/subslice=-1, cycle-weighted means) and session.csv, not the broken summary. Actual data contains 9 weighted metrics; IPC and CsThreads are not present in weighted exports. Do not invent values.
## Hardware
profile | EuActive | EuStall | EuThreadOccupancy | EuFpuBothActive | GpuBusy | MHz | EuSendActive
legacy |54.344562|18.947870|68.473016|31.976516|83.007878|994.425539|1.648601
queue_random |64.920746|21.534739|80.933024|38.267981|96.802949|994.501147|1.956826
queue_sorted |70.645248|17.161314|81.801355|48.393600|96.596361|993.161433|2.321401
alu |86.461076|5.712359|89.929266|66.158915|96.458122|990.117453|0.318054
Legacy to queue_sorted EU active +16.300686pp, occupancy +13.328339pp, stall -1.786556pp. Queue_random to sorted active +5.724502pp, stall -4.373425pp. All four 1s window active ranges: legacy 51.702–55.841, queue_random 63.565–65.571, sorted 69.782–71.589, ALU 84.050–87.504. 
## Host throughput from completed dispatch counts
legacy 9152 dispatches /9.02535s, 8.31M rays/s; queue_random 35648/9.01364s, 32.4104M rays/s (3.90x legacy); queue_sorted 44576/9.00982s, 40.5447M rays/s (4.88x legacy; 1.251x queue_random). ALU 11608/9.00545s, 84.4796M invocations/s, not comparable rays. All trace profiles same 8195 rays, group64, 16 dispatches/batch. Queue depth and polling/Flush changed together; cannot isolate their individual effect. Sorted input prebuilt, not end-to-end including CPU grouping. CPU polling may consume a core, not proven production improvement.
## GPU-only medians
rays/group | random Mrays/s | sorted Mrays/s
8195/16 |31.8151|38.7319
8195/32 |31.4589|38.7931
8195/64 |31.8254|37.4202
8195/128 |31.8151|38.8237
32771/16 |47.2774|53.7599
32771/32 |47.1471|53.9665
32771/64 |46.9781|53.6206
32771/128 |46.9500|53.3949
65539/16 |50.9142|57.2354
65539/32 |51.0132|56.8629
65539/64 |51.1926|56.6744
65539/128 |50.3277|56.2609
Best observed sorted 65539/group16 median 1.145079ms, 57.235M rays/s. Group-size differences at fixed large batch small; only 3 repeats and one random group16 outlier. Largest tested batch vs 8195/group16 sorted +47.77% throughput; no saturation beyond 65539 established. 
## Limits and next step
Whole-adapter OA/ComputeBasic, not process isolated, one capture/profile in fixed order. 1695/4214/4648/5665 decoded reports, time weights 1.1721/3.7257/3.8591/3.6766s vs collector elapsed 4.118/4.142/4.121/4.064s; backlog flags 2/16/23/32. Coverage and selection bias possible; trends supported by separated windows and throughput but repeat reversed. 86.46% ALU is measured control, not physical maximum or useful engine work. Fix EU summary exit field handling and report missing metrics. Next isolate one/three in-flight batches vs legacy polling, compare 32771 and 65539 under identical queue, use only a few short profiles, check CPU busy time and avoid dummy work. Integrate only after auditing actual production submission/readback path. LT2.5.88 and master unchanged. No engine FPS claim. Raw archive not committed.
