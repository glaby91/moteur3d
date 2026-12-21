# WARP BENCH003 — V17.050 Windows x64

Extract the complete package. Close WARP and other GPU workloads before starting.
Use the same driver, power profile, resolution and MSAA for A/B results.

- `BENCH_WARP_10MIN.bat`: entire benchmark, 575 seconds maximum allocated to cases (small additional setup/reporting overhead). Seven cases, native DX11, Vulkan, LT1, LT2 (009), LT2.5 (surface V15), then Genesis raster reference and compute optimized. One authored camera, day/night, five seconds measured after two warmup frames per native view. If the cold startup consumes the budget, the case is marked timeout, not replaced by a software fallback.
- `WARP_LAST_EXTENDED.bat`: maximum four hours **per backend group**, five groups by default (about 20 hours total). Six authored views and day/night; 30 seconds static and 30 seconds deterministic camera yaw motion each. Alternates case order each round. The DX11 group also tests Genesis reference/optimized raster and same compute mode without/with GENESIS013 arithmetic; Vulkan incremental, LT1 light index and LT2.5 exact surface reuse each get single-variable A/B in the native instrument. Stop early if all cases fail or data cap reached. Genesis uses fixed frame counts, not a thirty-second trajectory.

Examples:
```bat
BENCH_WARP_10MIN.bat -Height 720 -Samples 1
WARP_LAST_EXTENDED.bat -Backend LT25 -HoursPerBackend 1 -Height 1080 -Samples 8
WARP_LAST_EXTENDED.bat -PlanOnly
```

All native cases use the same scene revision V17.650 and identical requested quality. The short and extended defaults enable Z Escargot 2 module 016 on DX11, LT2 and LT2.5. LT1 and Vulkan run with optics off. Z Reflect and clouds remain disabled. Use `-NoZE2` for direct comparisons with earlier optics-off benchmarks. DXGI, R028, Shared, Genesis, Raster and All probes retain their isolated baseline settings. Vulkan requires a hardware ICD; unsupported options and validation failures are recorded (no silent fallback). Genesis is a separate instrument (offscreen, timestamped); do not compare its wall FPS directly to native swapchain FPS. LT modes share the production renderer; LT2.5 uses V15 planar surface path and LT25 cache switches, not an independent hardware backend. Fixed triangle count from the reference scene; 2M/4M/8M scene scaling and optical parity should use the existing dedicated research campaigns; this diagnostic does not synthesize extra triangles or capture images. CPU PBR and HLSL Compute remain available through the existing benchmark UI/other tools, outside this priority campaign.

Output: plan.json, status.csv, build metadata, Windows GPU metadata, per-case stdout/stderr, summary.jsonl, sampled frames.jsonl, timings.csv, gpu-stages.csv, and Genesis CSVs. Stage validity flags indicate which GPU measurements are usable; blanks or invalid timings are not zero cost. Native wall percentiles use every measured frame, not only sampled telemetry. Startup/shadow stages include elapsed timing. GPU timestamps may be delayed; inspect sample-age and validity. Case timeouts retain partial rows but never label them complete. Native telemetry sampled every 500 ms (short) or 3 s (long). Each backend directory monitored against a 95,000,000-byte stop threshold (target below 100 MB, allowing for asynchronous output). No network upload. Only the dedicated reflection and raster probes save extra PNGs in native test campaigns. The previous extended launcher was a GUI launcher; BENCH003 is a real separate benchmark.

Windows CI validates both plans, executable capability and DX11 software fixture; actual HD620/Iris and Vulkan driver measurements are not implied by CI.


## Z Escargot 2 module 016

`BENCH_REFLETS.bat` compares OFF and ZE2 on LT2.5, LT2 and DX11. LT1 and Vulkan provide two OFF controls, for eight configurations in total. The dedicated Vulkan SPIR-V path still uses the historical algorithm. It stays off unless explicitly requested. Run `BENCH_REFLETS.bat -Include008C` to add the four historical controls. Use `-PlanOnly` first on the command line to print the planned settings without rendering.

The six fixed V17.650 cameras cover the facade, pool mural, three geode views and square. Each process measures native motion at 14.75 and 23.00 for three seconds per view, then renders those poses as offscreen PNG images outside the timed interval. The default resolution is 1280 × 720 with MSAA 1x. The process deadline is 420 seconds per configuration. Native FPS and the fixed images use different presentation paths. The player normally uses the V17.651 scene profiles.

Inspect `status.csv` before using `reflets.csv`. The latter reports the observed mode and module, GPU and frame timing, slowest frame index (zero-based), receivers and triangles. A change in the PNG hash confirms a change somewhere in the image. Compare the mirrors, pool and geode visually to assess the reflection itself. `RAPPORT_REFLETS.zip` contains top-level metadata and tables. Local PNG files are excluded from the archive and the report data limit.

`BENCH_WARP_10MIN.bat -Probe Raster` isolates the light grid on DX11 and Vulkan and checks image equality. It also tests Vulkan with two frames in flight. Separate diagnostic cases turn off lights, shadows or normal maps to quantify cost.

## BENCH003 — targeted diagnostics

The historical three archives (21 Dec 2026) are the baseline, not BENCH003
results. At 720p / MSAA 1 / 1,574,365 triangles: DX11 native 15.40/13.91 FPS
(day/night), CPU-side Present sample medians 30.84/41.86 ms. Genesis offscreen
GPU 36.98 ms versus 20.23 ms raster, visibility 27.00 ms. Do not mix the
offscreen wall time with native FPS.

Run these from the new *complete* package:

```bat
BENCH_WARP_10MIN.bat -Probe DXGI
BENCH_WARP_10MIN.bat -Probe R028
BENCH_WARP_10MIN.bat -Probe Genesis
BENCH_WARP_10MIN.bat -Probe Shared
BENCH_WARP_10MIN.bat -Probe All
```

- **DXGI:** isolated 1x A/B, flip sequential default queue versus queue
  1/2, plus flip discard with default queue. No production default modified.
  Actual swap effect, buffer count, queue latency are in stderr. Present CPU
  duration may include queue backpressure; it is not pure GPU execution time.
- **R028:** compare OFF/ON independently at 4x and 8x (not 1x). Require the
  effective resolve-path marker in stderr, otherwise status is
  `resolve_path_mismatch`. Higher MSAA is intentionally heavier; compare only
  within each MSAA pair.
- **Genesis018:** same optimized compactbanddirect-16 mode plus 8/4 lane candidates (fewer idle lanes on small triangles), 8 frames per
  hour, independent prepared-visibility candidate disabled/enabled.
  Reuse first edge/area and reject outside samples early without changing
  covered-sample depth maths or tie rule. Require identical day/night captured
  images; CI also checks the small software fixture at 1x/4x/8x. Candidate is
  off by default. A speed-up is not claimed before hardware measurement.
- **Shared:** one process, one immutable scene build, one shadow build per
  hour for all five native configurations; GPU resources released between
  configurations. Fixed process-wide optimization flags (including LT25
  flags) mean this is a startup-reuse diagnostic, not a substitute for isolated
  renderer A/B or a cross-backend visual-equivalence test.
- **All:** executes all above (13 cases, independent deadlines, maximum
  2760 seconds case allocation: 12 x 180 s + 600 s shared; may take longer
  than the ordinary short campaign).

The short default remains 575 seconds with a larger first DX11 slot in the
full seven-case run. Every run retains process exit validation (BENCH002),
warmup and slow-frame telemetry, and both startup and shadow stages.
Native DX11 timestamps are enabled only by explicit benchmark opt-in;
`zmemory_gpu_valid` distinguishes delayed asynchronous readings from invalid
ones. Summaries aggregate valid matching-hour samples and record actual
Present and CPU-before-Present percentiles, warmup duration, and stalls ≥100ms.
No falsified zero GPU timings. Old package binaries do not support this protocol.

BENCH003 source/CI checks do not replace measurements on the HD620. R028 and
DXGI candidates are opt-in, not validated performance fixes.
