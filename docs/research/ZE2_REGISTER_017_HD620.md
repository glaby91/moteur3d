# Z Register 017 — native HD620 results
Source: user-provided ZE2_REGISTER_017.csv and .log. Intel 8086:5916, warp=0. 360 rows, 270 normal and 90 stress. All timings valid/nonnegative, all final hit records identical. 2,235,960 rays per timed raw campaign (2,212,650 normal; 23,310 stress), same number for candidate+repair campaign. No normal overflow. 3,885 stress overflows, all repaired; 8-entry stack overflowed on all 259 stress rays for each of 3 group sizes and 5 repeats. X4714 compiler warning twice (64-thread variants); warning alone is not evidence of physical GRF spill.
## Mean raw GPU milliseconds (normal patterns 0–2, 15 samples per variant)
group | 8 | 16 | 32 | 64 | 128 | index-only 32
16 | 0.49306 | 1.67088 | 4.48545 | 0.32929 | 0.33117 | 1.68173
32 | 0.49134 | 1.68490 | 4.42587 | 0.32970 | 0.32877 | 1.67553
64 | 0.50069 | 1.69362 | 4.44693 | 0.33114 | 0.32499 | 1.69347

Reference remains group64/cap128 (0.324988 ms); 64-entry at group64 +1.894% time, 32-entry +1268.337%, 16-entry +421.134%, 8-entry +54.063%, index-only32 +421.086%. All 18 variants slower on raw mean than reference. Group size has minor effect compared with stack capacity. Normal pattern averages differ, so use same pattern and repetition for comparisons. No native EU counter capture, no engine FPS claim. Stress raw 8-entry ~0.085 ms is incomplete computation, not a speedup; repaired ~6.37–6.60 ms vs original ~6.24 ms raw at group64. 
## Decision
Reject 017 as runtime optimization, retain full reference stack. Investigate actual DXBC disassembly, dcl_temps/indexableTemp arrays, dynamic indexing/lowering and native Intel compiler behavior. Small-stack performance cliff may be different compiler allocation/selection paths; unconfirmed, not proof of any particular hardware behavior. Compare instruction/register declarations, then inspect intermediate capacities near 32–64, and only if needed native ISA/counters. Structural bound 018 remains a valid capacity proof but cannot imply faster GPU execution. SLM 016 remains rejected. LT2.5.88 and master unchanged. No raw user archive committed.
