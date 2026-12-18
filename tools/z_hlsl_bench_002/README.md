# Z-HLSL BENCH 002 — controlled hardware instruction campaigns

Independent Windows x64 test laboratory for CSE WARP, GENESIS and LumaTrace. Does not modify engine runtime. Keep release 001 for historical comparison: 002 changes the protocol, so absolute numbers are not directly comparable.

## Run
Double-click BENCH_Z_HLSL_002.bat on an actual GPU, on AC power, close WARP and other GPU workloads. No software fallback. All 4 group sizes (32/64/128/256), 3 repetitions, 5 campaigns. The full campaign may take several minutes or longer on slower GPUs. Return the timestamped ZIP. Optional commands (PowerShell):
- .\BENCH_Z_HLSL_002.ps1 -Groups 64 -Campaign memory
- .\BENCH_Z_HLSL_002.ps1 -Reps 5 -Gpu 0
- .\BENCH_Z_HLSL_002.ps1 -Groups 32,64,128,256 -Campaign alu

## Protocol
2,000,000 synthetic indexed triangles, 6,000,000 vertices at 36 B split into three 72 MB buffers; 24 MB indices, 32 MB output, 8 MB atomic scratch, 2048²×16 RGBA8 atlas. About 548.4 MB allocated (not guaranteed DRAM traffic/residency). ALU, scheduling and atomic tests use lightweight position seed plus integer arithmetic and output; memory and GENESIS tests retain full indexed geometry prologue. A 0-iteration run on the identical shader exposes fixed cost. Worksets intentionally differ by campaign: never infer a native latency from heterogeneous rows.

Five campaigns:
- ALU: chained scalar vs four component vector recurrences; 0/32/256 iterations; division and remainder use an extra OR to prevent their inputs collapsing to zero, counted as composite units.
- Memory: 0/8/32, same dynamic addressing for sequential and scattered, power-of-two mask plus conditional wrap rather than runtime division; address-only controls, indirect and direct reads, dual attributes, texture Load vs point vs linear SampleLevel with identical UV arithmetic.
- Atomic: unique and contested 8/64-to-1, add/max, with and without returned previous value; padded threads do not write. First 256 addition counters checked against the exact expected counts, including partial last groups in smoke mode. Return values for competing writers can be order-dependent.
- Scheduling: uniform vs divergent branches and shared memory/barriers, 0/32/256; group size sweep. This probes performance sensitivity but does NOT measure EU occupancy directly.
- GENESIS composites: projection, edge, scanline and scanline reciprocal candidate, 0/8/32. The reciprocal is only a microbenchmark candidate; real coverage-equivalence tests are required before engine integration.

Every case is warmed. Repetitions shuffle cases per campaign, rotate the 0/low/high order, and bracket each sweep with the matching fixed-cost reference. 8 bounded dispatches submitted per query batch before waiting; timestamps sum the dispatch intervals, not CPU waits, CB uploads outside timestamps or sparse readback. Invalid timestamps fail the campaign rather than reporting incomplete GPU time. Each case/group has 5 timed rows per repeat (reference-before, 3 test levels, reference-after). 3 sampled windows of output are checked for finite floats and repeated hash stability. For WARP smoke the number of triangles is 4101 to verify tail guards; actual iteration counts and all four group sizes are tested.

## Results
Per group: manifest, raw trials, cost table, actual HLSL/assembly/DXBC for each shader. The main ZIP contains cost-all.csv, cost-resolved.csv, group-comparison.csv and run-status.txt. Partial ZIP produced on an execution failure.
- Effective slope = median paired high-low GPU time / additional nominal source-operation units. 0 iteration, low/high medians, per-case delta MAD and min/max, reference drift and hash reported.
- Resolved only if all paired deltas positive, median reference drift <=15%, delta exceeds 3×MAD, 2% low time and 0.02ms; unresolved cost fields blank. These are screening thresholds, not confidence intervals. Fixed reference drift does not prove stable frequency.
- group-comparison best group only among resolved measurements; use all_requested_groups_resolved to identify provisional comparisons.
- No native EU ISA latency, physical bandwidth, EU Active/Stall/Idle or clocks inferred from these data. Intel performance counters would require a separate supported counter provider. D3D11 compiler may lower/fuse or optimize HLSL; inspect the DXBC, including the loop. Never compare unrelated nominal composite units as if equal.
- Texture sampled bytes intentionally not estimated. Geometry and texture allocated once per group run.
