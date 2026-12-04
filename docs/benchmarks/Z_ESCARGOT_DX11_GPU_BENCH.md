# Z-Escargot 008B — DX11 GPU capture bench

This package records a reproducible DX11 reference from the accepted engine commit, so the Vulkan 008B port can be compared against the existing DX11 path and the LT2 reference protocol.

## Scope

- Engine source is pinned by the package build to the selected Git commit; the package metadata records that SHA.
- Scene is the exact published V17.644 archive, checked against its SHA-256 and embedded manifest.
- Renderer under measurement: DirectX 11 Raster with Z-Escargot Object GPU 008B enabled.
- The GPU Analyzer first requests a WARP PID-filtered capture for 120 seconds. If the driver returns no samples, it retries once on the whole GPU and labels that scope in the archive. Close other GPU-heavy applications for this fallback to be useful. Upload stays disabled.
- The renderer and scene are not modified by the benchmark branch.

## Run

1. Extract the complete ZIP and run `LANCER_ZESCARGOT_DX11_GPU_BENCH.bat`.
2. In WARP, select `DirectX 11 Raster`, enable `Z-Escargot Object GPU 008B`, and use the same pool/fresco camera, resolution, lighting, and material settings as the LT2 comparison.
3. Keep the camera still while the GPU capture runs. The script asks for the average FPS shown in the WARP HUD and writes it beside the analyzer archive.
4. Find `bench-manifest.json` and the copied `zgpu-*.zip` under `benchmark-results` in the extracted package.

Repeat with the same camera and settings for Vulkan 008B and LT2 before drawing a parity conclusion. The DX11 sample is a reference measurement, not a claim that the Vulkan output already matches LT2.

## Limits

Z GPU Analyzer collects hardware metric activity when the installed GPU driver exposes it and records whether the capture was process-filtered or used the explicitly labeled whole-adapter fallback. It does not identify saturation of an individual shader or software module. Exit code 4 means the adapter and metric inventory were found but no usable sample was read; that archive is diagnostic inventory, not a performance result. The screenshot/HUD FPS remains a manual entry, so keep its resolution and camera identical across runs.
