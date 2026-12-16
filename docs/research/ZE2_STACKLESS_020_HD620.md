# ZE2 Stackless 020 — native HD620 results
Direct analysis of user-provided ZE2_STACKLESS_020.csv and log. Intel 8086:5916, warp=0. 510 distinct rows (425 normal,85 stress), no missing/nonpositive times, all final records identical. 3,504,890 rays per raw timed campaign (3,482,875 normal); same count for candidate+repair. Zero normal overflow; 1295 stress overflows, all cap8 paired stack. 
## Normal mean raw GPU ms (25 samples per variant, patterns 0,1,2,4,5)
paired g64 cap8 .655107; cap36 5.923097; cap37 .416568; cap38 .413842; cap39 .415405; cap40 .413328; cap128 .412902.
packed g64 cap16 2.018546; cap32 5.247158; cap40 .416095; cap64 .417145; cap128 .418082.
explicit g64 cap32 .471725; cap128 .516575.
stackless g16 .541935; g32 .542375; g64 .546141.
Threshold isolated to 36->37 declared paired entries: 14.2188x ratio. All paired 37–40 and packed 40–128 roughly comparable to reference, no convincing gain. Paired 38 mean paired ratio 1.001938, median 1.002922, 10/25 wins. Stackless g16 31.25% higher mean time, 0/25 paired wins; g32 and g64 also 0/25. Explicit32 mean time +14.25%, 1/25 paired wins. 
## Adversarial overlap (pattern3, 259 rays)
Reference raw 6.783840ms; stackless g16 5.622210ms (-17.12%), g32 5.636660, g64 5.718408. No stackless overflows. Unlike normal patterns, stackless improves under highly overlapping bounds, but stress is synthetic and not representative of actual scene frequency. Do not mix stress and normal averages.
## DXBC
Reference 1487 static instructions,29 virtual temporaries,256 indexed entries,75 dynamic flow. Stackless 1126 instructions,24 temps,0 indexed entries,58 dynamic flow. Lower static instruction count did not improve normal native times. Packed 1482 instructions; explicit 1490. Native ISA and EU counters not supplied. Mechanism of exact extent threshold remains unconfirmed. No inference of physical register allocation from DXBC. 
## Decision
Retain reference LT2.5.88 and original 128-entry ZE2 for now. Stackless is a research candidate for overlap-heavy cases, not default. Next useful diagnostic: instrument visited node/leaf/triangle counts on identical workloads (separate untimed dispatch), compare near-first ordering versus DFS, and capture isolated native EU metrics with existing PROFILE launchers. If testing near-first stackless traversal, account for restart/parent visits and exact nearest hit/ties. No extra production complexity without actual scene benefit. No engine FPS improvement demonstrated; no raw user files committed.
