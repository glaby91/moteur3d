# ZGPU004 — WARP full-engine diagnostic

Status: design only; not implemented or validated.
Base: Genesis017 Windows complete, WARP V17.048.

External launcher BENCH_WARP_ZGPU004.bat + PowerShell UI: select backends (Genesis raster if exposed, DX11 raster, Vulkan raster, HLSL compute, SPIR-V compute, LT2, CPU reference), individual optimization toggles, baseline/all-on, Escargot off/on, MSAA 1/8, resolution, day/night, camera list, duration. Persist selection as JSON. Run actual moteur3d_v17.exe in fresh processes, no QSettings mutation. Unsupported options must be marked unsupported, not silently ignored.

Generalize existing startLt2AsyncBench in v17/moteur3d_v17_qt.cpp: remove LT-only assumptions through explicit backend selection and capability validation; retain native presentation and deterministic camera path. Add applied feature reporting, actual viewport, scene digest, module revisions, GPU adapter, startup/first-present timing, per-frame CPU preparation/submission/wait/present and GPU timestamps where supported. Integrate existing ZGpuAnalyzer capture with synchronized phase markers; EU active/stall/idle only when supported, never substitute estimated values. No upload by default.

Cameras: v4_place, v7_pool_fresco, v650_zorb_facade, v650_zorb_interieur; additional glass/mirror cameras only after validating IDs. Day 14.75, night 1.0. Compare identical paths and settings, warmup excluded, repeated paired runs. Escargot diagnostics per receiver class: planar vs complex, selected sources, deferred, omitted, rays, triangles, atlas validity, composition status. Capture one representative image per phase; compare against baseline. Zero rays alone does not establish a fault.

Output compact ZIP: manifest, cases.csv, frame timings, GPU counters, errors, selected screenshots. Record missing metrics and timeouts. Do not claim gain without hardware measurements. No promotion to main before build and hardware parity validation.
