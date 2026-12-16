# Z-FLOW 024 — complete native HD620 queue retirement results
Source: actual ZFLOW_024-20261216-232650800.zip, directly parsed CSV, logs, session and weighted metrics. All 48 unique GPU timing rows validated=1, warp=0, no missing values, 5,603,472 timed rays. All four profile/collector exit codes 0, summary agrees with raw cycle-weighted session metrics. EuAvgIpcRate absent; do not infer. 
## Fixed 65539 coherent rays/group16, 2 dispatches per batch, completed work
mode | dispatches | elapsed s | Mrays/s | process CPU s | equivalent core %
yield1 |4976|7.003|46.5689|.84375|12.0484
yield3 |5764|7.00909|53.8967|.765625|10.9233
map3 |5834|7.00736|54.5647|.1875|2.67576
map6 |5786|7.01511|54.056|.328125|4.67741
MAP3 vs YIELD3 +1.2394% throughput, -75.50% CPU core equivalent; vs YIELD1 +17.1698%, -77.79%; vs MAP6 +.9411%, -42.79%. Small throughput differences need repeats. Process CPU excludes other processes/driver kernel workers outside process. 
## Whole-adapter OA/ComputeBasic cycle-weighted
mode | active | stall | occupancy | dual FPU | busy | MHz
yield1 |81.656398|6.655550|86.772200|63.715245|90.647579|994.555157
yield3 |74.472102|6.257832|79.319302|57.988163|82.790284|995.622936
map3 |65.656053|5.576712|69.981836|51.095871|73.046093|993.475329
map6 |79.484746|6.298063|84.306428|62.024687|87.969891|994.861433
Active/Busy descriptive ratio 90.081/89.953/89.883/90.354% respectively. Not a hardware conditional counter. Stall/Busy 7.342/7.559/7.635/7.159%. Counter differences strongly track GPU Busy. Counter capture windows only 3s within 7s workload, host throughput whole workload. MAP3 windows EU active 88.65,54.84,51.24 and busy 99.16,60.38,57.13; YIELD1 active 77.59,80.80,87.75. Cannot rank productive throughput by these short whole-adapter averages. Capture coverage time weights 2.692/2.809/2.918/2.893s; decoded reports 2942/1908/1899/2010, possible backlog flags, fixed order. Repeat reverse order with aligned measurement intervals if needed. No causal inference from 023 to 024: different ray count, group size, batch length, marker copy.
## Repeated sweep
Best median 60.521309 Mrays/s at 262147/group16/sorted, vs preceding quick sweep 60.230458 (+.483%). 24/24 paired sorted wins again (48/48 across two campaigns). 65539/group16 sorted median 56.789021, 131075 57.983053, 262147 60.521309; group64 largest 60.156743. Diminishing returns. 
## Decision
Prefer MAP3 candidate for bounded asynchronous independent work, retain group16/64, avoid larger queues absent demonstrated gain. No production modification; actual optical path consumer is synchronous and may need immediate results. Optimize shader arithmetic/dependencies next with exact parity; measure useful throughput rather than raw occupancy. Raw ZIP not committed.
