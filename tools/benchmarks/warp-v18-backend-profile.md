# WARP V18 backend profiling

Run the PowerShell script from the WARP performance laboratory using a pinned HTTPS raw GitHub URL and its SHA-256, or invoke it locally with the executable, scene directory, output directory and cancellation file.

The script uses the existing benchmark runner. By default it tests DX11 raster, Vulkan and LumaTrace with Z-Escargot off and on, at 960 x 540. The quick mode uses up to three preview viewpoints and at least three measured frames per case after warmup. Full mode uses up to six viewpoints and at least twelve measured frames. DurationSeconds is a minimum campaign time target, distributed across cases; zero uses the minimum frame counts only.

Example local invocation in PowerShell

```powershell
.\warp-v18-backend-profile.ps1 -Executable 'C:\WARP\CSE_WARP.exe' -Scene 'C:\WARP\scene' -Output 'C:\Bench\profile-001' -CancelFile 'C:\Bench\cancel-001' -CompareShadows
```

Optional parameters include Backends, Mode, DurationSeconds, Width, Height, CompareShadows and VariantsFile. VariantsFile follows the schema accepted by WARP's --benchmark-config; the script enables functionProfiling in each variant. When running through the laboratory, the default parameters are used. Edit and re-pin the script to change remote defaults.

Outputs include benchmark.json and benchmark.csv from WARP, backend-summary.csv, functions.csv and functions.json. The latter files contain the reported CPU main-thread, worker and GPU stages per backend, camera and variant, sorted by descending exclusive time in functions.csv. A failed or unsupported backend is recorded by the native runner. The partial report is used if the campaign was interrupted.

CPU exclusive and inclusive times are separate. Worker time can overlap the main thread. GPU timings are reported only when supplied by the backend and may refer to a previously completed frame. GPU stages are not individual shader instruction timings. The current Vulkan backend exposes draw and transfer timings; LumaTrace may expose compute, optical, main and copy timings. Missing stages must be treated as unavailable. Profiling adds overhead. Use a separate unprofiled campaign for final frame-rate comparisons.
