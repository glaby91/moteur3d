# CSE WARP — NRU / RayLearn roadmap

Decision record, 16 December 2026. Experimental branch feature/nru018-spherical; no master merge.

## Invariants

- Learn maximum fidelity offline with ray/path tracing; no source triangles or ray traversal during NRU presentation.
- Preserve immutable HDR EXR masters on disk. Runtime sampling never alters them.
- SceneToObject partitions oversized geometry into coherent local assets, default maximum 4 m per local axis, preserves parent UV and transforms, shares identical geometry/material/UV assets. No artificial cut caps in the current surface partitioner. Custom normals, unsupported primitives and contextual illumination remain open.
- Separate memory residency, sampling density and FSAA. Keep full-resolution resident patterns when budget permits; evict inactive pages first, then use lower-resolution derivatives if necessary. Restore higher quality as memory permits.
- Only calculate at presentation what cannot be learned offline. Measure end-to-end frame time, bandwidth, visual fidelity and temporal stability, not just individual kernel speed.

## Roadmap

| Stage | Scope | State |
|---|---|---|
| NRU018 | Angular RGBA/depth, NPM Hybrid, native DX11 composition | CPU and software DX11 parity verified on two 960x540 cameras; not hardware performance or artistic validation |
| NRU019 | Perspective architecture, authored UV, artwork, adaptive acquisition | Perspective CPU tests passed; quality campaign requires visual review |
| NRU020 RayLearn | Offline Cycles EXR, SceneToObject, asset catalogue | Catalogue, smoke and real-asset packing validated; Master partial acquisitions validated; complete Master scene and replacement pending |
| NRU021 NPM Advanced | Fine-grained paging, compression, shared memory | Planned |
| NRU022 Adaptive Sampling | Independent runtime density and FSAA | Planned |
| NRU023 Dynamic Lighting | Separate optical channels, relighting, temporal stability | Planned |
| NRU Future DeepLearn 3D | Internal structure, physical states and destruction | Long-term research only |

## RayLearn master

Master defaults: 1024 x 1024, 17 elevations x 64 azimuths (1088 grid observations, including redundant pole directions), up to 4096 samples and 32 bounces, adaptive sampling, 32-bit floating-point multilayer EXR, lossless ZIP. Ultimate: 512 x 512, 288 views, up to 1024 samples, 24 bounces. These are configuration targets, not a completed full-scene library. Isolated studio/HDRI capture is not equivalent to scene-context reflections or dynamic global illumination. Store radiance, depth, normals, diffuse/glossy/transmission direct and indirect passes, emission, environment, AO and alpha; future layers include explicit material parameters and lighting bases.

## NPM Advanced

A pointer does not save payload bytes. At 1024 squared, RGBA8 + float32 depth alone costs 8 MiB per view, 8.5 GiB per 1088-view asset, excluding HDR layers. SSD master library, compressed angular pages, bounded decoded cache, optional spatial microtiles (e.g. 32 squared), per-layer residency, lossless constant blocks and differential coding between adjacent views. Benchmark decompression, cache misses, stalls, bandwidth and total resident memory including staging/driver allocations. On UMA HD620 avoid unnecessary CPU/GPU copies, but do not assume zero-copy without measurement. Prefetch conservatively and prioritize current visible regions.

## Sampling and FSAA

Nominal fractions of source samples: Ultimate 1/1, High 1/2, Premium 1/4, Performance 1/8, Low 1/16. These are independent of resident pattern resolution. FSAA 2x/4x/8x multiplies sample budget up to available source density; use stratified screen-footprint filtering, alpha/coverage and depth-aware composition. Adaptive density by projected size and local complexity; preserve thin silhouettes and text. Temporal reuse optional, with disocclusion and motion rejection. Reduced samples do not imply proportional FPS gains. True screen-space antialiasing also requires object-boundary coverage, not just texture filtering.

## Shared WARP modules

Audit existing Z-Memory implementation before introducing overlapping APIs. Candidate reusable modules: Z-Memory (residency), Z-Compress (lossless/differential payloads), Z-Sampling (sample schedules), Z-Reconstruct (filter/reconstruction), Z-Predict (prefetch), Z-Partition (spatial partition), Z-Layer (channel handling), RayLearn (offline acquisition). Independent APIs/tests/benchmarks for DX11, Vulkan, LT2/LT3 and NRU; no forced adoption until proven beneficial. Differential tests and 1000 randomized cases where appropriate.

## DeepLearn 3D — deferred

Learn authored internal layers, constituent materials, fracture surfaces and reusable fragments; a physics module selects exposed states and moves fragments, NRU composes their learned representations. Do not enumerate every possible destruction. Explore shared material libraries and sparse internal cells. Arbitrary fractures, continuous deformation and unknown interior geometry cannot be reconstructed exactly from exterior patterns alone. No implementation or performance claim; defer until ordinary NRU quality and speed are validated.

## Acceptance gates

1. Correct UV orientation, silhouette, geometry coverage, texture continuity; compare same cameras with WARP/Cycles references.
2. Master acquisition, metadata, checksum, complete angular coverage and recoverable per-asset outputs.
3. NPM conversion with correct depth, alpha and handedness; verify CPU/native parity and visual accuracy separately.
4. Real HD620 720p/1080p benchmark with memory budget, frame-time percentiles, cache metrics and quality comparisons.
5. Interactive WARP integration and packaging only after these gates. Keep experimental branch isolated.

## Future — Z-Deform / mathematical pattern transformations

Represent a spatially 3D scene without requiring source meshes during presentation. Each learned object has an instance pose, local depth/coverage and an optional bounded deformation function F(local_position, time). Start with affine transforms, then bend, twist, compression and waves. Transform reconstructed depth samples consistently; transform normals with the inverse-transpose Jacobian where nonsingular. Preserve immutable masters. Use inverse mapping or depth-aware splats where appropriate; evaluate visibility, disocclusion, self-overlap, silhouettes, collision proxy and temporal stability. A deformation cannot recover unseen surfaces or changed light transport exactly; use additional learned states/internal layers or explicitly approximate. Keep Z-Deform independent of NRU for potential reuse in other WARP backends. Long-term research, not implemented.

## Verified checkpoint — 17 December 2026

See [NRU status and reproducibility index](README.md) for all code, CI measurements, artifacts and outstanding issues. Master artistic acquisitions run 49931937540: luminaire and ZORB facet passed three 1024-square views each; lift still running at checkpoint. These are isolated assets/fragments, not complete objects or contextual reflections. Never replace a complete angular bank with three views silently. Full-resolution master stays immutable; display derivatives are separate.
