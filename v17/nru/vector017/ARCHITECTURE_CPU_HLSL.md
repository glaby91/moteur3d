# NRU017 — CPU reference then HLSL execution

Decision approved 2026-12-15. Complete the CPU correctness reference before implementing a production HLSL compositor. Keep master unchanged during research.

## Reference phase
Canonical shared atlas; inverse homographies; coverage; local reciprocal-depth ordering; transparency; tiled scheduling; dynamic light response in linear color; temporal coherence and real-scene acquisition. Validate against independent reference images and quantify coverage, depth, color, memory and elapsed time. Python is a correctness oracle; a native CPU implementation is required before judging CPU performance.

## Production split
CPU: visibility candidates, instance and atlas residency, transforms, tile lists, stable ordering identifiers, cache invalidation and compact command buffers.
GPU HLSL: sample atlas, inverse projective mapping, coverage, local depth ordering, alpha composition, light response and output image. No scene triangle rasterization or ray traversal in the presentation path. Use compute dispatch per tile, initially test 8x8 and 16x16 groups on HD620. Keep atlas resident, transfer changed descriptors only. No per-frame CPU image upload or mandatory GPU readback.

## Contract
Explicit pixel centers, viewport clipping, finite coefficients, positive reciprocal depth, stable tie ordering, defined texture filtering and color/alpha conventions. Reject invalid or unsupported descriptors. Overflow must have a correct fallback, not silently drop visible layers. Preserve transparent depth ordering; opaque early termination only after nearer fragments are known. Compare CPU and HLSL output with explicit tolerances.

## Gates
1. CPU synthetic regressions and independent oracle.
2. CPU real scene, moving viewpoint, disocclusion, lighting, transparency.
3. Native CPU profiling and memory budget.
4. HLSL parity on target hardware and end-to-end timing including uploads.
5. Integrate with WARP only after validation. No target FPS is claimed before measured results.

Current prototype uses prepared planar contours and encoded RGBA blending; it is not yet a full scene renderer or a physically linear lighting compositor.
