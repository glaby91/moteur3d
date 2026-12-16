# LT2.5.013 — geometry and shader latency laboratory

## Evidence
The HD620 capture zgpu-20261216T115429879 (whole adapter, OA/RenderBasic, 12601 decoded reports) has variable report intervals. Recomputed arithmetic / time-weighted / cycle-weighted percentages:
- GPU Busy 34.997 / 98.638 / 98.644
- EU Active 7.122 / 44.010 / 43.987
- EU Stall 13.482 / 37.171 / 37.184
- VS FPU0 0.648 / 5.520 / 5.517; VS FPU1 1.171 / 9.735 / 9.734
- PS FPU0 3.010 / 18.478 / 18.456; PS FPU1 3.202 / 20.042 / 20.024
These are overlapping hardware utilization metrics, not additive stage times. Whole-adapter capture cannot isolate WARP. The prior 012 FPS trials are RAM-confounded.
Native pipeline statistics from LT25-012-20261216-113523-690, baseline m0, day motion, deduplicated samples age <=8 at matching hour: place 8.350M VS/3.294M PS invocations, pool 0.347M/2.988M, geode outside 2.090M/5.172M, geode inside 0.233M/3.955M. Main timings include depth, sky and other draws. These counts motivate independent geometry and pixel tests, not a causal stall attribution.

## Experimental switches (default OFF)
128 CSE_WARP_LT25_PCF_013: schedule three independent depth reads per row of nine-tap fine PCF; same taps, weights, receiver slopes and accumulation order. Edge/global shadow paths unchanged. Shader compiler may already perform equivalent scheduling; no assumed benefit.
256 CSE_WARP_LT25_NO_DEPTH_013: suppress primary depth prepass only; keep depth writes of the color pass, optics and secondary passes unchanged. Test exact preview parity; may increase overdraw or change equal-depth behavior. Not an automatic heuristic.
512 CSE_WARP_LT25_FINE_013: bound contiguous groups to 32 triangles instead of 64 when LumaTrace and total <= 240000 such chunks. No mesh/primitive/material reordering, precision change or LOD reduction. More chunks/draw calls and CPU work are possible. Test native counts and memory.
88: previously preview-passed 012 combination. 984: 88+128+256+512. Software preview tests independently and in combination; rejected masks excluded from launchers. Prior 012 partial constant update (32) stays OFF for 013. New candidate set is not a production default.
Additional native telemetry: optional GPU timestamps around one primary depth-only pass in existing nonblocking query ring; no extra flush, no false zero for missing or multires sample. Full-main pipeline VS/PS counts remain as counts, not timings. Benchmark phases CSV reports these and depth prepass time; raw data retains RAM filters and quality guards.

## Analyzer correction
Weighted metrics CSV per window and session, by group/set/metric and physical location. Time-weighted and cycle-weighted values explicit; missing/nonpositive weights excluded, not treated as zero metrics. Only percentages and MHz ratios. Original arithmetic rows retained for compatibility and labelled as such in HTML. No cross-set averaging. Count/throughput ratios must be derived separately. Standalone GCC C++17 strict+UBSan regression PASS, published blobs verified: 8e9c90e687fcc8928511eb3d764d115d3e77b8e3 and 564844d04b38f5c3d92e5630a77e0efe43936ea9. Native analyzer build and actual hardware output pending CI/user test. PID filtering failure is not corrected by weighting; use existing manual whole-adapter OA/RenderBasic capture, separate from FPS-only A/B.

## Package / gates
BENCH_LT25_013_RAPIDE.bat: 0 vs recommended preview-passed mask, 720p. BENCH_LT25_013.bat: individual candidates and combined mask, 720p/1080p, two reversed rounds, existing 8-phase route. Keeps 012 launchers and separate validated-mode manifest. Software exact PNG comparison does not certify native async or hardware pixel parity; compare actual HD620 image quality and timings. No confirmed GPU speedups, no master merge. Future steps: use measured depth cost and VS/PS counts to choose adaptive policy; profile actual shader instructions/register pressure before redesign or bandwidth compression.
