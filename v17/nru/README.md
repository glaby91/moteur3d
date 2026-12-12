# NoRender Ultimate — NRU 001
Independent research branch. No changes to WARP's existing backends.

## Goal
Move scene complexity offline. Discover a small dictionary of graphical patterns,
reuse it across instances, and reconstruct using integer interpolation and spans.
The reference scene remains untouched. Final target: stable UT1999-like readability,
no temporal accumulation, hardware-neutral and deterministic output.

## Implemented in 001
- Read the verified V17.648 master manifest and identify opaque box families by exact
  normalized XYZ aspect ratio, independently of color and placement.
- Learn only the most reused families (default eight). Orthographic reference masks
  come from projecting the eight corners and intersecting their convex hull.
- Fold yaw to 0..90 degrees using true box symmetries; fixed elevation bands 0/30/60.
- Adaptively insert samples when training silhouette interval error exceeds 2%.
  Evaluate independent half-degree views and report worst/mean error (no guarantee
  for unsampled angles or continuous elevation).
- Generate a dictionary, instance-to-pattern mapping and measurement report.
- Portable C++17 demo loads the dictionary, interpolates Q8 scanline endpoints,
  mirrors the mask, composites flat colors using fractional horizontal coverage
  and block fills. Tests cover exact samples, periodicity, mirror, clipping, blending.
- Synthetic placement grid preview (not the actual scene), timing and checksum.

## Explicit non-goals of 001
No integrated WARP backend, actual camera navigation, texture sampling, depth
occlusion, mesh/organic learning, arbitrary elevation or perspective, persistent
online learning, or complete 2D AA yet. Do not compare the demo FPS with WARP.
Opaque masks may share a pattern; asymmetric RGB, lighting and depth need separate
representations and symmetry checks. Text file size differs from estimated packed
state bytes; both are reported. Runtime currently expands endpoints to int.

## Next stages
002: textured plane patterns and exact perspective, fractional coverage in both
axes, depth/visibility, scene instance transforms and test against reference views.
003: residual shape dictionary with shared topology, multi-span masks, local
perspective/depth reprojection, merge/split pattern families by cost and held-out
error. Maintain immutable dictionary revisions and deterministic fallbacks.
004: camera integration, progressive discovery of unknown views with bounded
memory and background-free deterministic replay, end-to-end A/B benchmark.

## Reproduce
    python v17/nru/learn.py --out nru-synthetic
    g++ -O3 -std=c++17 -Wall -Wextra -pedantic v17/nru/runtime.cpp -o nru_demo
    ./nru_demo nru-synthetic/dictionary.nru nru-synthetic/preview.ppm

For real master pattern learning:
    python v17/backends/fetch_reference_scene.py reference
    python v17/nru/learn.py --scene reference/scene/benchmark-civic/scene.json --out nru-master
    ./nru_demo nru-master/dictionary.nru nru-master/preview.ppm

Promotion requires measuring visual silhouette/coverage, RGB and depth error,
memory including dictionaries and transforms, operation counts and frame-time
percentiles at identical camera/resolution on the same hardware. A small synthetic
kernel measurement alone is not proof of scene performance.
