# Z Render Parity 001 — startup follow-up (source only)
Base c44345472e89172bdca4343fccfff5bd206c79b8. No build triggered, no master change.

- DX11 device readiness now means complete shader/layout/state initialization, not merely a non-null device. Failed initialization is discarded transactionally on the next renderer access (including native-to-preview fallback); no half-built GPU objects are used.
- Include compact texture layout in the fast-path key. If a changed setting requires rebuilding while a readback is pending, reject instead of destroying in-flight resources. Unbind old context SRVs and IA buffers before replacing scene data. No explicit Flush or wait; actual peak allocation reduction depends on driver completion.
- Shader cache distinguishes requests with/without diagnostics, retains successful warning blob and HRESULT, counts diagnostic bytes within the 32 MiB payload limit, and avoids the profiling clock on a miss if profiling is off. No disk cache or offline shader generation yet.
- Independent 1000 state/budget model cases, 24812 assertions, 9 source checks. Native shader compilation, exact renders and startup timings remain required. BVH4 is already packaged via CSP001 when valid. Further cold startup opportunities: precompute LT opaque primitive tables/chart topology, embed exact HLSL bytecode in package; neither implemented here.

Test on branch only after explicit compile authorization: fresh process DX11/LT1/LT2, repeated DX11→LT2→DX11, changed texture layout, valid/invalid scene, diagnostic failure injection, compare pixels, first image latency, peak CPU RAM and GPU memory. Preserve WARP and physical GPU distinction.
