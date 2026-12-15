# LT2.5.011 — global DX11 lighting and constant transfer consolidation

Default OFF, no native build or merge. Existing direct radiance, GI probes, surface atlas and local light grid already have exact or specialized cache policies; preserve them rather than add duplicate caches. Extended sampling retains its existing scheduling, work and validity updates. ZE2 light reuse from 010 remains independently configurable.

## New integration
- Single byte-exact UploadMemo for the resident 15488-byte LumaTrace compute Params buffer: triangle radiance, both GI probe passes, chart/atlas and selected LT2 samples. All three original Map sites consolidated through uploadParams. Skip only identical consecutive payload on same resource/context; no hash, no approximation. Invalidate before any new write, commit only after successful Map/copy/Unmap; reset on resource lifetime change.
- Separate memo for FrameConstants in DX11 main renderer, both original writes consolidated; all relevant raster passes including reflection reuse the same mechanism. Sky/cloud and other buffers are intentionally unchanged. No shader code, MSAA, resolution, ray count or light sampling change.
- Global startup flag CSE_WARP_LT25_GLOBAL=1 enables 002 visibility memo (requires LT2 async preparation), 010 shared light cache (requires existing ZE2 shared-light conditions), 011 constant memo. Explicit CSE_WARP_LT25_VISIBILITY_MEMO=0, CSE_WARP_LT25_SHARED_LIGHT_CACHE=0 or CSE_WARP_LT25_UPLOAD_MEMO=0 override the global flag. No region proof cache activation.
- Frame telemetry: lt25_constant_uploads, lt25_constant_upload_skips, lt25_constant_bytes_skipped; lt25_radiance_reused, lt25_probe_reused, lt25_surface_reused report historical cache hits, not new speedups; ze2_light_dispatch_skipped remains separate. These native stats currently populate the direct-present path.
- Source review confirms one remaining Map site per targeted constant buffer, reset on allocation/recreation. Full engine compile and runtime parity not yet performed; requires coherent rebuild due to Stats layout changes.

## Local validation, 2026-12-15
Final published portable helper blob 07ab66b283413230c9a78f37f7aefb0fc2d6eefe and test blob de70f216fc7ae6238bee32055525887471bf53bc match local git hash-object results. GCC C++17 -O2 -Wall -Wextra -Werror -pedantic and separate UBSan builds both PASS. 20000 synthetic 15488-byte payloads, 4920 writes, 15080 skips, 233559040 logical bytes not submitted, zero content mismatch. Tests also cover resource/context replacement, disabled mode, failure, exception, reset. Separate local option smoke test: default 000, global ON 111, global ON plus individual shared light OFF 101. Synthetic workload intentionally repeats payloads; not GPU bandwidth, timing, actual engine FPS or actual skip ratio.

## Reproduce
From repository root:
```sh
c++ -std=c++17 -O2 -Wall -Wextra -Werror -pedantic -I experiments/2026-10-30-cote-ete-gt/native_v14/src v17/temporal/upload_memo_test.cpp -o /tmp/lt25_upload_test
/tmp/lt25_upload_test
```
## Validation gates
Native Windows/D3D11 compile and actual GPU A/B, exact scene/pixel comparisons with same camera and settings, moving geometry and day/night, HD620 and recent GPU. Compare global OFF/ON then independent options. Measure map calls, CPU before Present, GPU timestamp and FPS. Real gains might be small if payloads change each frame or existing caches already avoid dispatches. Vulkan and actual per-tile selective ray/light recomputation remain separate work. No master change.
