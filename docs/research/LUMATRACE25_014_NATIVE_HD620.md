# LT2.5.014 native HD620 quick benchmark — 2026-12-16

Source: user-provided LT25-014-20261216-211933-060.zip, build 7, commit 79144cc610e056b8d7b865cac9a56564536a21a9, V17.650, i5-7200U / HD620 driver 31.0.101.2145, 1280x720 MSAA8, anisotropy16. One run in fixed profile order, eight day/night phases, static and motion. Manifest complete, 112 OK segments, 21710 raw frame records, no errors or shutdown warnings. Software preview gate 288/288 identical PNGs (not native swapchain parity). No hardware EU capture in this archive.

## Motion (unweighted mean of eight phase means)
mask | FPS | CPU ms | GPU total ms | GPU main ms | depth ms | RAM % | draw calls
0 | 19.116 | 10.134 | 50.730 | 46.412 | 6.442 | 86.716 | 582.961
88 | 19.260 | 8.957 | 50.236 | 46.103 | 6.400 | 87.918 | 582.684
216 | 19.082 | 9.338 | 50.687 | 46.468 | 6.341 | 84.309 | 582.508
600 | 19.176 | 14.116 | 50.661 | 46.364 | 6.434 | 88.006 | 604.916
1112 | 19.513 | 8.750 | 50.043 | 45.930 | 6.155 | 82.739 | 582.538
728 | 19.431 | 13.871 | 50.819 | 46.487 | 6.417 | 85.278 | 605.436
1752 | 19.400 | 13.226 | 50.021 | 45.897 | 6.122 | 86.563 | 605.190

Incremental RAM gate (<90% both, difference <=3 percentage points): 45/80 pairs against 88, 23/40 motion, 22/40 static. 1112: 0/16 comparable. 1752: 16/16 comparable; mean paired motion FPS +0.464%, median +0.774%, range -3.997 to +4.833%; static +4.482% mean paired. Ratio of motion mean FPS +0.73%. Single sequential run, no causal speedup established. Manifest baseline-0 comparison separately has 33/96 comparable. Do not mix the denominators.

## Decisions
- Depth order 1024 was actually used and reordered in every raw frame for 1112 (3103/3103) and 1752 (3127/3127). Depth time 88->1112 6.400->6.155 ms (-3.83%, 8/8 phases faster, but RAM confounded); 728->1752 6.417->6.122 ms (-4.60%, 7/8 phases faster, all 8 motion RAM comparable). GPU total 50.819->50.021 ms in latter comparison, mean paired FPS -0.045%. Retain as small experimental candidate, not production promotion. Need 88 vs1112 reversed order with comparable RAM.
- Fine chunks 512: 88->600 CPU +57.6%, VS -1.95%, IA vertices -3.53%, draw calls +3.82%, GPU total +0.85%; motion FPS mean paired -0.662%, comparable subset -0.361% (4/8). Reject as default: marginal geometry reduction, significant extra CPU work. 1752 CPU +47.65% vs88, GPU total -0.43%, PS essentially unchanged. No useful net gain demonstrated.
- PCF 128: 216 vs88 comparable motion pairs mean -0.947% (5/8); no clear gain, leave off.
- Keep 88 as reference. Prior no-depth 256 stays rejected. Next native experiment isolate 015 prepared immutable hierarchy versus 88, and 1112 as optional independent depth ordering, same RAM and reverse order; avoid combinatorial benchmark. Z Depth occlusion remains research until real occluder provenance and parity established.
- Main GPU time excluding depth approx 39.70 ms in 88; GPU total excluding depth approx 43.84 ms. Even free prepass preserving its output would not reach 40 FPS. Main shader/geometry work must be reduced structurally. No EU occupancy or bandwidth attribution from this archive.
No raw user archive committed. No engine changes or master promotion in this evidence update.
