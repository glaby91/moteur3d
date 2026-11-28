# LumaTrace 2 — preflight / compilation HOLD

Base G01–G03 B build 13: `9aad3cc7981ab1073bc64313ad5bb23f1d49e375`. Implementation snapshot: `f07a19c32f9b566a6d72594555df8ba1afebb63d`.
**No C++/HLSL compilation authorized. No workflow dispatch, no merge.** LT1 remains default.

## Steps and checks
1. Author schema: optional manifest `lumaTraceDefaultSamples`, instance `lumaTraceSamples`, exact-length `lumaTraceTriangleSamples` array (null inherits). 0 auto; 1..4 forced, absent legacy 1. Values validated. No BVH or mesh changes.
2. Compact CPU remap: immutable triangle-to-candidate index, canonical corner order, 26-bit radiance offset + masks; separate mutable 8-byte candidate state. Transparent triangles excluded by existing compact remap.
3. GPU resources: dedicated CS t8/u3, PS t30..34. Existing t3 GI radiance and indexed 36-byte stream preserved. GPU buffers only when enabled and samples exist. Immediate-context publication after compute; SRVs detached before updates.
4. Work scheduling: squared distance 100/50/20 m, 5% hysteresis, explicit values absolute. Conservative existing no-light group mask, 512 points/frame default (64..4096 via env). Forced triangles bypass distance. Cache by light generation; no camera invalidation. One-frame deferral after light epoch changes prevents repeated stale work. Continuous lighting changes may temporarily show barycenter only. Eight submitted-frame fade in/out; idle GUI drains pending work. Budget is a work count, not a measured millisecond guarantee.
5. Raster: virtual three-region barycentric interpolation, center exact; missing corners use center, weighted fade. No per-pixel BVH ray. Degenerate triangle returns center. PS reconstruction uses actual indexed/nonindexed raw position stream. No optical or GI algorithm changes.
6. GUI checkbox LumaTrace 2 (experimental, Windows LT backend only), atomic toggle. CLI/startup `M3D_V17_LUMATRACE2=1`. Optional `M3D_V17_LUMATRACE2_AREA_POLICY=1` assigns policy C only to unspecified triangles: <.01 m² forced 1; .01..1 m² auto; >=1 m² forced 4. Explicit authored values always win. Old scene unchanged, policy C opt-in. To match prior test also set `M3D_V17_LUMA_ADAPTIVE=1`.
7. Five offline passes: structural comparison, policy/ABI, scheduler/cache, interpolation, full measured population count and interpreted sweep. See `docs/performance/LUMATRACE2_PREFLIGHT.json` and executable JS model.
8. Hold gate: no native compile or WARP/HD620 run for this implementation until owner approval. Raw previous reference: run 46192368651, V17.634, exact measured population. ZIP for positions could not be retrieved in this session; modeled distances are synthetic, not actual camera trajectories.

## Open verification / deliberately deferred
- Native C++ linkage and shader compile, exact indexed raster visuals, runtime resource debugging, HD620 cold/steady timings, raster bandwidth, actual per-light BVH ray counts, actual camera trajectory, scene-authored policy by object (Porsche ID not identified in previous benchmark).
- Cross-triangle mutualization is deliberately disabled: source triangle ID is excluded in existing occlusion traversal; equal position/normal alone does not prove equal visibility. No unsafe deduplication. Adjacent triangles with equal edge endpoint samples are continuous; mixed levels cannot guarantee perfect continuity when a mode-1 triangle must remain constant. Visual test required before any smoothing or cross-triangle reuse. 
- Scheduler scans compact candidates only on camera moves or light epoch changes. At stationary convergence the persistent job queue and short fade queue eliminate full rescans. State buffer upload only when changed; no new Z instance or hierarchy. Raster PS position reads are an optimization candidate, not measured. 
- Preflight tests are independent JS models and source checks, not a native build or runtime validation.

## Commit trace
- 7143ba9: schema, tables, scheduling, GPU and raster implementation.
- 3f8d05c: compact mutable state, fade and GUI.
- 5634b20: fix nested setter, no-light culling, budget, telemetry, idle convergence.
- c45a1c0: stable light epoch deferral and scheduler optimization.
- This commit: five-pass executable preflight and results; compilation hold.

- f07a19c: persistent work queue optimization. Final offline five-pass rerun: see JSON. Static camera cold convergence benchmark compares candidate visit counts against full rescans; interpreted timings are not native timings.

## Decision 2026-11-29 — scene separation and standalone backend
- First Windows build uses the existing scene unchanged. No scene repository edit, no new authored sample table or published precomputed sidecar. Runtime builds the compact candidate/remap tables from scene geometry; the optional area policy is enabled by the experimental launcher. The existing scene's authored overrides, if any, retain priority.
- Future work: add an offline scene-precompiler output for LT2's immutable sample plan, versioned with the scene and validated against its geometry/material mapping and policy version. Persist candidate IDs, canonical corner ordering and authored sample policy; keep camera-dependent selection, light generations, radiance and fades runtime-only. Fall back to runtime preparation if absent or incompatible. LT1 must remain compatible with both scene revisions. No scene change authorized by this note.
- LT2 is intended to become a distinct selectable backend, with its own ID, version, telemetry and benchmark profile; share BVH4 and common implementation with LT1. The first build still exposes the experimental toggle; standalone backend integration is pending.
- First native compilation authorized; Windows experimental build only, no master merge. The historical HOLD above describes the pre-authorization phase.

## LT2.002 — bench image correction
HD620 captures on V17.634 show strong diagonal/triangular lighting artifacts with or without Escargot. The previous min(barycentric) interpolation was piecewise linear with internal derivative discontinuities. Replace with bounded linear corner interpolation plus a smooth cubic interior correction (27*b0*b1*b2), preserving exact center and vertices and linear shared edges when endpoint data agree. No additional BVH rays, geometry, sample table or LT1 change. Clamp may introduce slope changes at extrema; differing shared endpoint samples and partially sampled edges remain possible. The JS regression covers bounds, center, vertices, edge parity, affine fields and the previous internal region slope discontinuity. Visual and hardware validation still required; no FPS improvement claimed.
