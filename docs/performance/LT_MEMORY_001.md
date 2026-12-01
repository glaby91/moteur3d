# LT MEMORY 001 — isolated HD620 memory experiment

Base: f23446bb564184cba5532fafeed77515d529010e (V17.036 LT2 V15).
No master merge. Engine version retained; package suffix LT-MEMORY-001.
GPUAnalyzer session a9885d85e56a41b6b122482a96114593: synthetic adapter calibration, 7/13 phases passed, incomplete; does not establish LT speedup.
Seven source files: lossless packed map, position-only BVH reads, chart-safe raster zero mask, zero-daylight shadow fetch avoidance, reduced visibility dispatch width, bounds/allocations, cache invalidation.
The local deterministic CPU model/text preflight was rerun: 1000/1000 passed; not native GPU validation.
Native smoke adds packed map odd-tail/empty/boundary checks and NaN-radius rejection.
Existing Windows CI performs offline and native tests and WARP smoke. Actual HD620 before/after GPU time, frame time, EU Active/Stall, GTI bytes/frame, memory and visual parity remain required. Do not claim hardware gain before measurement.
No atlas reconstruction redesign in this patch.
