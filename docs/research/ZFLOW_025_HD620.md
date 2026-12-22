# Z-FLOW 025 — native HD620 exact arithmetic
Source: actual ZFLOW_025-20261216-233805459.zip, parsed CSVs and bench.log/err. 72 unique rows, 2,359,512 timed items (1,179,756 rays and 1,179,756 isolated division invocations, 3 divisions per invocation); no missing values, all validated=1 and warp=0, positive GPU timings. Intel 8086:5916. Trace full 32-byte hit exact; isolated parity exact except NaN payload class. 196917 distinct normal-gate CPU oracle checks, 57370 normal power denominators, not multiplied by variants/repeats. No EU capture.
## Trace aggregate (9 paired samples per variant)
variant | mean GPU ms | mean time saving % | paired median saving % | paired wins
ref | .733506 | 0 | 0 | -
residual | .692868 | 5.540338 | 5.548680 | 8/9
power | .706386 | 3.697345 | 3.807926 | 8/9
combined | .689534 | 5.994774 | 4.857834 | 8/9
## Median paired time savings (%) per workload, 3 repeats each
parallel: residual 5.548680, power 2.815594, combined 4.249175
mixed: residual 4.995417, power 1.329056, combined 4.857834
coherent: residual 9.580617, power 8.055590, combined 12.310909
divide_power: residual 2.436939, power 1.111586, combined .475162
divide_general: residual 2.598528, power .259853, combined 1.905587
divide_edges: residual -5.101103, power -8.363971, combined -16.060606
Isolated timings noisy: residual 6/9 wins across all iso workloads, mean gain .729856%; combined mean slowdown 4.876988%; power mean slowdown 5.901687%. Residual preferable as candidate, not established on all workload types. Combined's trace mean advantage over residual only ~.48%. 
## DXBC
trace ref 41120 bytes,1487 instructions,29 virtual temps,256 array entries,75 dynamic flow; residual 36856 bytes,1334 instructions,30 temps,256 array entries,69 dynamic flow. -10.29% static instructions, -10.37% bytecode, -8% dynamic flow count; integer instructions292->234, uint297->261, float284 unchanged. Isolated divide ref460->381 instructions (-17.17%),13->14 temps. Combined trace1381 instructions,30 temps,75 flow; power1533,29 temps,81 flow. These are DXBC static compiler statistics, not native ISA/executed instruction count or hardware register occupancy.
## Decision
Retain residual only for further validation. No production modification; CSPaths not yet tested and no engine FPS or EU change established. Next test residual in actual optical path shader, with variable quotas, multiple crossings, transparency, reflection, misses and transcript parity; verify arbitrary scene and numerical edges, repeat native timings and compare EU counters if worthwhile. Keep original exact fallback and LT2.5.88/master unchanged. Raw archive not committed.
