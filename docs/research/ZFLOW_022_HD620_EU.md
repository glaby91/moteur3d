# Z-FLOW 022 — native HD620 EU capture
Source: directly opened ZFLOW_022-20261216-230004350.zip; two OA/RenderBasic whole-adapter Intel MDAPI sessions. Same native benchmark CSV as preceding 022 report; not a new independent timing campaign. HD620 device 0x5916, 24 EUs, one slice, three subslices.
## Session cycle-weighted means (weighted_metrics.csv, scope=session)
metric | ref_random | bucket_direction
EuActive % | 51.477403 | 51.403178
EuStall % | 23.393165 | 16.731855
EuFpuBothActive % | 27.096656 | 33.065317
GpuBusy % | 84.822412 | 79.362689
SamplersBusy % | 4.145153 | 3.630223
AvgGpuCoreFrequencyMHz | 995.128599 | 995.537292
Residual 100-active-stall: 25.129432 -> 31.864967%. Stall decrease 6.661310 percentage points, 28.4755% relative. FPU both-active rises 5.968661pp (~22.03% relative). Stall/(active+stall) descriptive ratio 31.2448% -> 24.5569%, not a separate hardware counter. Each of five candidate windows has lower cycle-weighted stall (15.49–18.72%) than each of five reference windows (22.66–24.44%).
## Limits
Reference 2404 decoded reports over collector elapsed 5129ms; direction 2326 over 5093ms. Sum of report GpuTime weights 1.6283s and 1.2574s, not entire host wall intervals. Cycle weights 1621288632 and 1252491120. Events flag possible backlog 2 and 1 times respectively. Whole-adapter capture includes desktop/other workloads, pixel-shader activity differs; no process-isolated causal proof. Use weighted_metrics session cycle means rather than unweighted console window means. Frequencies similar. Profile 12-second loop dispatch totals 12240 vs 12192, not improved host throughput; profile includes Sleep(1) polling per 16 dispatches. Distinguish from earlier paired timestamp benchmark showing directional grouping median GPU saving 21.11%. Profile used pattern0 only, uniform forward direction, so the counter contrast establishes spatial coherence effect, not independent directional benefit. Additional reverse-order A/B and mixed-direction profile desirable. No net production/FPS gain established. 
## Next decision
Keep spatial/directional coherence as a candidate, no per-dispatch CPU sort by default. Generate rays coherently at source or consume results by original ID without inverse CPU scatter where safe. Improve short profiling workload by batching more dispatches between fences and measuring actual GPU-busy throughput; repeat reverse order and keep 5s capture per workload. Prioritize reducing dependency waits and residual underutilization without dummy work. LT2.5.88 and master unchanged. Raw ZIP not committed.
