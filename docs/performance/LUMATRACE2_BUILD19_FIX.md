# Build 19 — WARP initialization failure

Run 46208746732: C++ diagnostic compilation and seven native tests passed; DX11 R001 first render returned 6 (renderDirectX11Preview false), not pixel difference (8). The detailed runtime error was absent from CI output. Hypothesis: newly introduced buffer GetDimensions or forced unroll with early returns in shared ps_4_0 shader. This patch replaces these calls with CPU validated frame counts, appends two aligned uint4 to FrameConstants, uses explicit three corner calls, preserves interpolation/finite/overflow checks and emits stderr on render failure. No profile upgrade, no test threshold relaxation, no fallback of the parity test. Native validation is still required.

Model: {"cases":100000,"rejected":66667,"scope":"numeric simulation only; no native shader execution"}
Source checks: {"noPixelGetDimensions":true,"noForcedUnroll":true,"boundsLayout":true,"boundsSources":true,"diagnostics":true}
