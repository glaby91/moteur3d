# LumaTrace 2.5.001 — shared temporal core

Independent branch from master (ZE2 feature branch was contained in master at creation). LT2 remains reference; LT3 remains separate research. Goal: improve real rendered FPS and stability without reducing image quality or generating intermediate frames.

## Initial scope
- Common C++17 temporal validity kernel and standalone test imported unchanged from research/lt3-temporal-source-audit-001.
- Exact reuse only when complete dependencies match. A changed pose yields a candidate requiring validation, never permission to reuse a rendered image. World-invariant scope requires adapter proof.
- No production renderer modifications or activation. No engine build. No performance claim. Test source imported; execution must be verified separately.

## Planned stages
001 — shared temporal policy, tests, audit dependency tokens and lifetime.
002 — LT2 async preparation and ZE2 selection adapter, preserve existing conservative coverage and current projection, default OFF; compare outputs and CPU cost.
003 — exact world-space light/material cache, dependency and invalidation audit, separate diffuse/specular.
004 — depth, motion and reactive/confidence masks, selective optical revalidation. No temporal color blend by default; mirrors, water, transparency and disocclusion fall back to reference.
005 — dirty tiles and GPU-resident compute preparation, SM5 first; Vulkan parity after profiling.
006 — physical HD620 and newer GPU benchmarks 720p/1080p, day/night, pool, geode, exterior, sudden camera changes. Measure true FPS, 1% lows, latency, CPU/GPU timings, memory, pixel parity/visual quality. No promotion without approval.

## Governance
Keep LT2 algorithm and default startup intact. LT2.5 opt-in until validated. No forced reduction in MSAA/resolution/ray budget; no NRU requirement, no future-frame prediction, no frame generation. Five method passes and five code passes before authorized engine build. Reuse shared module in LT3 by reviewed commits, not duplicate implementations.
