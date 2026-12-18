# NRU038 — acquisition one master at a time

**Do not launch the whole 6,981-master queue.** NRU037's immutable priority queue is used as input, but each request identifies one rank and one exact asset hash. No other master is acquired by that job. The 620 previously acquired geode masters remain outside the new queue.

## Current request: master 0001
- Authored WARP grass material asset `6550bf8a77f0e9e3623d3d994d15051cb07695d981a713cd43f213467abe8793`.
- 1,356 spherical placements share the same master.
- 6 x 2,048² native EXR faces; logical atlas 8,192 x 6,144; 24 independently rendered 1,024² tiles.
- 32 Cycles samples; intrinsic P/N/opacity/base/roughness/metallic in float32 HDR; contextual lighting separate. Physical maximum instance pitch about 0.46 mm. The neutral combined pass is not a final illuminated scene and six first-hit directions do not certify every hidden surface of complex vegetation.
- [Corrected single-master acquisition run](https://github.com/glaby91/moteur3d/actions/runs/50302892070).

## Pipeline
- [Request](master038-request.json) — change rank and exact master ID together to select the next one.
- [Queue](master_queue038.py) — validate identity, derive an acquisition profile from physical extent (2 mm default target, minimum 1,024px face; minimum 2,048 for 1,000 or more placements), extract only the selected source asset.
- [Acquisition](master_sphere038.py) — native tiled Blender Cycles, checkpoint after every tile with SHA256. A verified cached tile is reused on resume; a damaged tile is recalculated. Profile, original asset, texture content and Blender version enter the fingerprint. The finalized manifest is immutable.
- [CI](https://github.com/glaby91/moteur3d/blob/feature/nru018-spherical/.github/workflows/nru038-single-master.yml) — serializes acquisitions, checks the durable draft master bank before rendering, validates all intrinsic channels and archives the finished original data. It uploads a checkpoint even if an acquisition fails. If a partial run exists, set `resume_run_id` in the same request and keep its identity/profile unchanged.
- Storage: one ZIP per master in a draft bank grouped by 250 request ranks, no public production release. The current workflow rejects any ZIP above 1.9 GB rather than attempting an invalid upload; add split archive support before extremely large masters. Actions checkpoints expire after 30 days; input catalogue artifacts are temporary and can be rebuilt from the archived WARP scene and checked NRU020/037 code. Do not mark the master complete until full channel validation and archive publication succeed.

## Local verification
Real authored terrazzo source fragment, 64px native test faces (not a production master). Simulated interruption with nine recorded tiles, one corrupted. Eight healthy tiles retained with unchanged modification timestamps, the damaged tile plus fifteen missing tiles rendered, all 24 final tile SHA256 hashes validated. Re-running a complete master reuses the manifest and original tiles. Actual production master #1 is tracked separately by the linked CI run.

## Master 0001 — completed locally
Actual Blender 4.3.2 capture from checksum-verified WARP source archive: 24/24 tiles, 981,648 opaque position samples, 50,480,389 native HDR bytes, 20.522 s acquisition. All EXR channels and tile SHA256 hashes passed. The original 50,506,246-byte ZIP is saved in Rodolphe’s private file library (SHA256 ef53b7402da5e81b855046d01600a0aafbffa28a84d8ecf3ff54bdcf03b78440). [Acquisition report](master038-0001-report.json). The corrected GitHub run 50302892070 completed successfully, including draft bank archival.

## Master 0002 — completed locally
Actual Blender capture: 6 × 4096² native faces (16,384 × 12,288 logical atlas), 96/96 1024² EXR tiles, 16,742,622 opaque samples, 273,764,487 raw HDR bytes, 119.62 s acquisition; all EXR layer shapes, finite values, positions and checksums validated. One master covers 756 authored placements. The 273,858,905-byte immutable archive is saved privately (SHA256 50354eb4e1bd13ab6a1edc657dd4c1491533b9ae993c901cd16a1120465ccf0c). Current importer captures uniform base color/roughness/metallic; WARP's optional procedural concrete microtexture is not reproduced by this master. [Report](master038-0002-report.json) · [Local archival helper](archive_master038.py). Master 0002 is durably saved outside Git; its binary draft-release archival is not yet confirmed.

## Masters 0003–0007 — batch completed
Five highest-reuse remaining master IDs in the strict NRU037 priority queue. Each uses native 2048px faces, 24 1024px float32 EXR tiles, 32 Cycles samples. Sequential acquisition and full verifier completed on all five: 120/120 tiles, 14,331,739 opaque pixels, 1,311 authored physical placements, 143.076 seconds of Blender acquisition, 544,464,198 archive bytes. All five ZIPs saved privately and independently verified by SHA256. The steel mullion uses the source base material; its procedural microtexture is not reproduced by the current importer. No context lighting was acquired. GitHub contains the source and statistics, not these five binary ZIPs. [Batch report](master038-batch-0003-0007.json) · [Sequential batch runner](master_batch038.py), whose existing-archive reuse path was tested on four actual verified masters. New master progress: 7/6,981, remaining 6,974, covering 3,423 placements (plus 620 existing geode masters). No rank 8 was launched.

## Masters 0008–0012 — batch completed
Five highest-reuse remaining master IDs in NRU037 priority order. Four 8K atlases (faces 2048px) and one 16K glazing atlas (faces 4096px), 32 Cycles samples. 192/192 native EXR tiles verified; 34,479,454 fully covered samples (alpha > 0.99; not a claim of physical opacity), 527 authored placements, 309.480 seconds of acquisition, 803,207,254 archive bytes. Five ZIPs individually checksum-verified and durably saved outside Git. Procedural microtexture is not reproduced for steel mullion and glazing. Glazing source material specifies transmission 0.65 and IOR 1.5; its master stores intrinsic first-hit layers and source material metadata, not a fully validated transparency/refraction compositor or contextual lighting. [Batch report](master038-batch-0008-0012.json). New master progress: 12/6,981, remaining 6,969, covering 3,950 placements (plus 620 acquired geode masters). No rank 13 was launched.
