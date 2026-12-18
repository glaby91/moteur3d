# Z-GPU Compare 001 (standalone, 720p)

One common HLSL source, compiled with FXC for D3D11 and glslang to SPIR-V for Vulkan.
This is a **new synthetic visibility microbenchmark** derived from GENESIS, not the
full GENESIS015 engine implementation or a port of its entire optimized pipeline.
No engine, Qt, scene loading, LumaTrace, GPU readback or presentation inside the
timed interval. The same seed, source records, opaque triangles, 25% on-screen
ratio, depth convention and resolution are used in each backend. Constant world
Z per triangle intentionally simplifies depth and stores projected geometry in
32 bytes; the results cannot be interpreted as the cost of the full WARP scene.

Four rendering paths: DX11 raster, Vulkan raster, DX11 compute, Vulkan compute.
Each API also measures an independent depth-only hardware draw (NOT the exact
internal cost of rasterization or depth; stages overlap). Combined raster uses
hardware depth + depth-key/owner render targets. Compute has projection,
depth and owner passes (GENESIS-style exact edge tests, atomic max, 16 software
lanes); both visibility modes finish with the same diagnostic integer resolve.
Clip-space rasterization and software coverage can differ at edges and depth
ties, so raw owner hashes are reported, not required to be bit-identical.
Diagnostic shade is not PBR, texturing or LumaTrace.

Run BENCH_Z_GPU.bat on a physical GPU. Default 100k, 500k, 1M, 1.5M, 2M, 3M, 4M
triangles, 1/4/16px bounding-square sizes; two reversed backend-order rounds
with warmup and three timed samples per case. -Sweep selects 1.5M..4M every
100k. -Counts 2000000,4000000 -Sizes 1,4 -Rounds 1 is a shorter run.
A fixed 96M estimated on-screen bounding-box budget skips high-fill tests
to avoid excessive dispatches; status.csv explains exclusions. This is not a
guarantee against driver timeout. Cases exceeding hardware storage limits fail
explicitly. Run at AC power; close other GPU apps; match adapter names.

Each runner writes raw GPU timestamps, pipeline invocation counters where
supported, and a one-time owner-map readback after timing. Hardware phases
are necessarily combined. Empty metric cells mean not applicable; never
treat zero counters as utilization; pipeline_stats_valid indicates validity.
Vulkan uses timestamp period and queue timestamp validity bits; DX11 rejects
disjoint timestamps. No actual EU active/stall, sampler busy, or bandwidth
counter collection is claimed in this first version. The per-run capabilities.txt lists D3D11 device-counter names when exposed and Vulkan performance extension names. Inventory is not sampling. D3D user annotations
and Vulkan debug labels identify the passes for compatible external tooling;
offscreen workloads do not present a swapchain, so GPA frame-capture support
depends on the installed version/tool (System Analyzer/trace may be usable).
Intel GPA/Metrics Discovery is a separate optional hardware analysis route.
Do not infer individual hardware stage duration by subtracting pipeline times.

Each CSV records the actual GPU name. --software selects WARP or CPU Vulkan
only for CI correctness checks; software results are not physical rankings.
Owner maps use little-endian uint triangle IDs, 0 background. For quick manual:
  zgpu_dx11.exe --mode raster --count 200000 --size 4 --frames 3 --out dx
  zgpu_vk.exe --mode compute --count 200000 --size 4 --frames 3 --out vk

Output summary.csv contains averages and submitted triangles/second, individual
frames/status/owner hashes retained in ZIP. For a saturation finding, compare
throughput slope and latency by count/size at the same backend and adapter;
no fixed threshold is assumed. Native depth vs full visibility difference is
a differential experiment, not a pure stage timer. Future version: driver
counter collector and true GENESIS015 optimized/indirect pipeline port.
