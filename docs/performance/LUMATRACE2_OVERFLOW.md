# LumaTrace 2 — last two overflow passes (compile HOLD)

Base fb11a55; corrections 081b646 and this follow-up. No native compilation, no merge.

## Pass 1 — static source and ABI audit
- Signed authoring ranges checked before size_t conversion and indexing.
- Opaque mapping validated for monotonic IDs, duplicates, gaps and invalid authored values; cap matches existing 12M raster vertices (4M triangles).
- Typed adaptive mask and bounds; compile-time arithmetic assertions (raw vertex byte addressing, descriptor, dispatch, mask).
- GPU work and output buffer bounds; allocation/length exceptions handled. GPU allocation still subject to hardware capacity.
- Existing BVH traversal silently skips children if top reaches 60. Added LT2-only read-only preflight: reject malformed or potentially too-deep BVH in shader LIFO order, including invalid order IDs. No modification to BVH structure or traversal. Actual V17.634 BVH not available to evaluate this guard in this session.
- Nonfinite barycentric values and inconsistent active mask fall back to center. Existing center and GI shaders unchanged.

## Pass 2 — independent models and regression
- descriptorCases: 100000
- rangeCases: 441
- remapCases: 39707
- workCases: 108
- bvhCases: 307
- numericCases: 20000
- Boundary checks include exact stack capacity 60 and rejection above it; synthetic comb trees and malformed nodes.
- Existing simulation rerun: 8192 triangles / 96 frames; 100000 interpolation cases; no stationary full rescans; scene population counts unchanged.
- Native compilation, real BVH peak occupancy, driver allocation limits, GPU debug layer, device loss and actual hardware performance remain untested. The validator is conservative and may reject a tree even if actual rays would not hit every branch.

Reproduce: node v17/tools/lumatrace2_overflow_preflight.js; node v17/tools/lumatrace2_preflight.js.
