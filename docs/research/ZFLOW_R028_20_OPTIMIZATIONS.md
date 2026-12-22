# Z-FLOW R028 — 20 raster opportunities after source and literature review
Scope: targeted review of DX11 main shader, drawScene, mesh construction, transparent sorting, LumaTrace compute, chart dispatch, static geometry preparation and light grid. Not an exhaustive audit of every WARP file or other backends. Reference 88, R027 separate default-off; no new native benchmark for each candidate. Preserve exact images, 720p MSAA8 anisotropy16, stable depth/blend/primitive identity, shadow and optical paths.
## Evidence
R027 CI run 49931977386: general reference 4796 DXBC instructions, 31 virtual temps, 254 dynamic flow, 185 load instructions, 132468 bytes. LT atlas specialization alone 1995/23/102/89/59580; specialization plus shadow header reuse 2016/23/106/89/59920. Guard test 64000 cases; shadow parity 131084 sample positions bit-exact (software WARP). DXBC static counts not native ISA, executed instructions or FPS. Full-scene specialization parity not yet established.
R028 JS executed 500 passes, 891938 comparisons, zero mismatches. 512000 packed-shadow coordinates, 379938 transparent vertex-order comparisons across 126646 triangles. Non-power-of-two shadow addressing can reuse row quotient/remainder for adjacent taps: abstract div/mod operations 1024000->512000 plus 256000 carry tests. Power-of-two path already shifts, leave intact. GpuVertex is 44 bytes; immutable vertices + reordered uint32 indices transfer 12 instead of 132 bytes per triangle on each changed order (-90.91% of stream bytes), not total memory or GPU fetch traffic. Extra index allocation and initial vertex upload need budget; preserve old order, tie handling, primitive IDs and fallback.
## Candidates
ID | area | precise change | priority / constraints
1 | surfaceDiffuse/PSMain | specialize atlas chart-count-positive predicate, remove legacy barycentric path only with exact uploaded guard | high
2 | solar | exact day/night zero-daylight specialization; original materials share uploaded daylight, verify all active slots; do not infer night from hour | high
3 | display | specialize fixed color balance and tonemap controls when exact frame flags match; avoid multiplying permutations | medium
4 | primary depth | compile no-discard primary atlas PS; assess early-Z eligibility and optional SM5 earlydepthstencil only for no-discard/no depth side effects | high
5 | depth color pass | no redundant depth writes only for geometry proved prepassed with same raster depth; preserve LESS_EQUAL and order, other geometry still writes | medium/high risk
6 | roughness | existing CSE_LT2_TEXTURE_002 exact all-mip constant layer metadata off in reference; isolate and verify actual sampler equality | high, existing dormant
7 | lights | exclude exactly zero-contribution finite lights from spatial lists while retaining ascending summation order; existing 002 gate partially covers this | high
8 | light grid | move immutable grid origin/inverse cell width/total from dependent loads to existing frame metadata if ABI permits; audit all shared shaders | medium
9 | light grid | certify immutable table ranges during publication, remove only provably redundant per-pixel validity checks in guarded trusted path; keep position checks and fallback | medium
10 | normal/albedo | schedule independent roughness/albedo loads before consuming earlier sample; bounded live ranges, no speculative read on excluded materials | high
11 | surface chart | shorten dependent surfaceMap -> chart -> atlas chain by narrowing only fields actually fetched; do not duplicate global table or drop fields used by compute | high
12 | surface chart | precompute invariant crop span (exact float operation), retain division and all bounds checks; verify rounding, no reciprocal approximation | medium
13 | optical | use already known atlas dimensions in existing uniform ABI rather than per-pixel GetDimensions, exact resource revision guard | medium
14 | global shadow | row quotient/remainder reuse for adjacent taps; 500-pass integer test passes; keep pow2 path | medium
15 | fine shadow | positive-coordinate unsigned divide-by-four/bit operations in tile calculation, only guarded fine-cell domain; compare compiler | medium
16 | transparency | immutable GpuVertex stream + sorted uint32 index upload preserving original order and all attributes; model passes | high
17 | box/ellipse templates | exact vertex indexing within immutable instance mesh templates if duplicate attributes exist; preserve triangle sequence | medium
18 | geometry | 16-bit index ranges only where existing draw spans fit and no new draw calls, preserve compute 32-bit ABI or reject memory duplication | medium
19 | CPU instancing | skip projected-radius math when LOD disabled; precompute stable conservative instance bounds at mesh preparation if footprint justified; no LOD change | low
20 | geometry locality | audit existing exact dedup in m3d_static_geometry_prepare.h; improve vertex fetch order by remapping without changing primitive/draw order, update all dependent index consumers, no blind triangle reorder | medium/high risk
## External references
Intel Gen9+ shader execution https://www.intel.com/content/www/us/en/docs/gpa/cookbook/2022-4/optimize-shader-execution.html ; sampler https://www.intel.com/content/www/us/en/docs/gpa/cookbook/2023-3/optimize-sampler.html ; hardware metrics https://www.intel.com/content/www/us/en/docs/gpa/user-guide/2024-3/gpu-metrics.html ; SIMD/occupancy https://www.intel.com/content/www/us/en/docs/oneapi/optimization-guide-gpu/2023-0/gpu-analysis-with-intel-graphics-performance.html
Microsoft https://learn.microsoft.com/en-us/windows/win32/direct3d11/how-to--use-dynamic-resources ; https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/sm5-attributes-earlydepthstencil
NVIDIA shader scheduling/specialization https://developer.nvidia.com/blog/advanced-api-performance-shaders/ ; AMD occupancy principles https://gpuopen.com/learn/occupancy-explained/ (architecture-specific details not applied to HD620)
Meshoptimizer https://meshoptimizer.org/ (exact vertex/index remap only; no quantization or uncontrolled triangle reorder).
## Execution order
Consolidate specialization first, then texture latency / zero work, then immutable transparent index stream, then exact geometry/depth improvements. Offline compiler and parity gates per candidate, native one short grouped A/B only after candidates survive. Avoid new cache, lowered image quality, synthetic activity, or claiming summed estimated FPS. No new runtime modifications in this report; R027 earlier default-off source changes remain as-is. 
