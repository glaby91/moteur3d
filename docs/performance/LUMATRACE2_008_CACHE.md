# LT2.008 — P4 requested / cached / displayed samples

Experimental; parent LT2.007. No scene or engine version change, no CI trigger. The V17.033 Z Scene build remains a separate reference.

Method review: (1) separate validity from weight, (2) preserve union of shared requests, (3) retain cached radiance within the same light epoch, (4) use existing 0..8 transition, (5) quantify model and verify visual effects on target hardware.

Code: use goalWeight in both queue reconstruction and transitions; preserve the legacy non-P4 path; invalidate cached values at light epoch change; retain the existing memory/resource limits and work budget. Three unique-slot counters updated incrementally, propagated to direct and readback Stats and Z Telemetry. Skip unused rectangular classification in P4; no HLSL change. No extra per-slot allocation. Counter bounds checked before upload.

Independent model executed in JS: 4 epochs, 200 selections, 1852 frames, 7,585,792 slot/frame checks, 16,324 new evaluations, 57,984 cache reactivations. Mean nonzero-weight slots 3346.54 legacy vs 791.01 P4 (-76.36% in this synthetic workload). No additional evaluation in the model. This is NOT a measured shader throughput, FPS, RAM reduction, or scene result. More transitions can increase state uploads, and owner-center fallback still may introduce visible seams where an LT1/level1 triangle borders an LT2 triangle. Shared endpoint continuity only holds for shared descriptors. No claim that night triangles are eliminated. Earlier unverified scene-calibration results are not validation evidence.

Native review pending: check compiler and shader ABI, compare native telemetry, capture static and moving day/night views, inspect fade and seams, compare LT1 and LT2 with identical settings. Actual data from V17.033 benchmark should be used for calibration. No compile before explicit approval.
