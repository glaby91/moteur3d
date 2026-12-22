# Z-FLOW 021 — native HD620 trace results
Source: directly parsed user TRACE.csv, TRACE.log and REFLECTION(1).csv. Intel 8086:5916, warp=0. 119 distinct rows, all validated=1, no missing values, GPU times positive, 752997 timed rays including 57365 triangle rays. Exact 32-byte hits verified in original ray order. No native EU counter capture.
## Mean GPU ms, seven repeats per cell
pattern | ref_random | ref_sorted | prefetch_random | prefetch_sorted | sort+pack CPU ms
0 random | .261308 | .192464 | .264939 | .196225 | .6960
1 mixed | .224749 | .157416 | .225130 | .166499 | .7522
2 oblique | .271654 | .207690 | .278213 | .212487 | 1.0154
3 overlap stress (259 rays) | 5.113408 | 4.991873 | 5.156622 | 5.061730 | .0162
4 isolated triangle .056428 ms (8195 rays), different workload from traversal, do not subtract from trace as a measured BVH cost.
Normal (0–2) mean GPU ref .252570418, sorted .185856399 (-26.414%, 21/21 paired wins, paired median ratio .7363375), prefetch random .256094214 (+1.395%, 4/21 wins), prefetch sorted .191737328 (+3.164% vs sorted, 0/21 wins). Stress sort -2.377%, 7/7 wins. No benefit from manual preload. DXBC reference/prefetch 1487/1489 instructions, 29 temps,256 indexed entries,75 dynamic flow,19 texture-load instructions; no evidence of actual native scheduling changes.
## CPU overhead and decision
Sort+pack measured once per pattern, repeated in CSV, NOT seven independent CPU samples. Normal mean per-dispatch GPU saving .068845/.067333/.063964 ms vs CPU sort+pack .6960/.7522/1.0154 ms. Ignoring upload and output reorder, need reuse for at least 11/12/16 identical workloads to amortize respectively. Reuse must be valid; do not assume camera/queries unchanged. Illustrative arithmetic sum CPU sort+upload submission+GPU reference vs sorted .323980/.946521; .313821/.995502; .380211/1.305133; stress 5.137137/5.030001. Not end-to-end wall time, overlap and output reorder unmeasured. CPU sort currently rejected as per-dispatch default. Native sorted throughput +35.89% at GPU-only normal average. 
Next: generate coherent rays directly at source, compare fixed-cost bucket grouping/linear counting scatter vs stable sort, preserve original output identity, measure actual reorder and CPU+GPU end-to-end. Use exact ray set, include varied directions/real source distribution, profile EU Active/Stall on ref_random and ref_sorted via existing launchers. No evidence that stalls fell, no engine FPS improvement demonstrated. Keep LT2.5.88 and production ZE2 unchanged. No raw user files committed.
