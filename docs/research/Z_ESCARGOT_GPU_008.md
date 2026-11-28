# Z Escargot Object 008 — consolidation experiment
Base: Object007 GPU commit 077cd2b4333995a8bfd65f8c305a54468ec2cc6e. Keep main and 007 unchanged.
## Scope
- Preserve resident vertex shader projection, material/alpha/depth compositing and native DX11 presentation. No full RT.
- Build object AABB median-split index once; transform camera basis by mirror plane and conservatively traverse source boxes; no sparse discovery rays in 008. Geometry tests remain conservative; no guarantee of identical source admission to 007.
- Maintain admitted source IDs per receiver patch while its padded footprint intersects. Prior sources sort before new sources, with stable ID ordering. If a previously admitted source exceeds remaining quota, reuse its previous block set when it fits. This is not mesh simplification. Report `locked_kept`, `locked_lost_budget`, `index_visits`. Hard cap remains 120000 padded triangles, 4 receivers, 160 sources per receiver. Receiver admission is now generic (no water-first override). Receivers may still be displaced, and at saturation locks may fail or newly visible portions may be missing. Prioritization is history dependent under contention; exact return-to-pose parity is not guaranteed. No timer-based enrichment.
- Per-material authored roughness tiers: <=0.12:75%, <=0.30:50%, <=0.55:35%, otherwise 25%; missing roughness ->75%. Reduced viewport in each slice of 75% array with normalized sampling and half-texel guard. Allocation and full slice clears remain at 75%; pixel counters represent active viewport, not memory or measured shader invocations. No explicit roughness blur introduced.
- Default 008; set CSE_WARP_ESCARGOT_ADAPTIVE_008=0 for 007. Profiler runs six variants including 007-full and 008-full. Native smoke checks 007 unchanged and 008 plan/render/cache.
## Five pre-build passes
These are source inspection and independent synthetic JavaScript models, not execution of C++ or HLSL and not hardware benchmarks.
1. Reflection basis: 100000 random projections; maximum double precision difference 8.53e-14.
2. Spatial index: 8192 synthetic boxes, 256 randomized views, 2097152 brute force tests, 91104 leaf candidates, 50616 node visits, zero missed conservative support hits.
3. Locks and padded budget: 10000 two-frame randomized allocations, 700410 retained, 3116 previous-geometry fallbacks, 12398 budget losses, max work 95362 <= cap. Losses are explicit unresolved behavior under pressure, not a passed zero-loss criterion.
4. Viewport/scissor/normalized sample: 100000 randomized sizes/rectangles/tiers, bounds and sample guards passed.
5. Integration: 13 source contracts, 10000 receiver table index tests passed.
## Deferred
True mesh LOD and shared GPU main mesh, full geometry revision separation, multi-plane-per-object packet redesign, local-light fidelity, absolute lock guarantees and cross-path determinism under saturation. Adaptive resolution currently uses authored roughness only. The source water-exclusion behavior and optical compositing are inherited; no scene-specific optimization added. DX11 only, Vulkan not ported. Native compile, shaders, WARP smoke and HD620 performance require verification.
