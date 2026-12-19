# OPT-AUDIT-001 — Compilation readiness, GENESIS017 / ZGPU / SPIR-V
Source branch: feature/genesis-017-zgpu-integration.
Reviewed candidate head: 0c0bc617f04166ee6f789b783881f1a2b4da0987.
Compared master: 6d5e29485c6135000d767487c27eb46ad800d2c5.
At review: feature 421 commits ahead and 36 behind; 267 changed paths on
feature and 35 on master from their merge base, no common changed paths.
The master benchmark records are synchronized onto the feature branch only.

## Candidate inventory and evidence
| Series | Included | Status before compilation |
|---|---|---|
| GEN017 | 001–012, includes cross-backend candidates | Source and integration review; new coverage mode corrected |
| DX11 | R001–R007 | R001 prior reference; R002–R007 candidate code |
| Vulkan Raster | R001–R008 | Candidate code, optional switches retained |
| Compute HLSL | R001–R010 | Candidate code, five workgroup shapes |
| Compute SPIR-V | C001–C018 | C010 standalone shader build succeeded on run 50413237107; native C011–018 not yet compiled |
| LumaTrace / LT2.5 / CPU PBR | Included in existing GEN017 ancestry | Production CPU PBR implementation also receives exact invariant hoist |
| ZGPU | 006 | Weighted metrics and software/hardware distinction; archive measurements do not certify new integrated candidates |

The identifiers overlap across the general GEN017 series and specialized
backend series; do not sum them as independent performance gains.

## Repaired before build
- Accept mode 28 (tilehybrid) in the actual DX11 visibility dispatcher;
  use overflow-safe capacity check; expose the mode in real-scene bench.
- Include mode 28 in deterministic depth/owner checker, 26 modes over 2,386
  cases = 62,036 comparisons planned, not executed.
- Integrate Vulkan Compute into the shared core where lighting globals live;
  preserve Windows optional Vulkan loader delay-load.
- Bind indexed Vulkan geometry independently of optical/depth-prepass state;
  opt-in box packing falls back on allocation failure and avoids a retained
  duplicate CPU box cache on ordinary launches.
- Use compiler-provided D3D shader reflection IID, avoiding an external GUID
  linkage requirement.
- Apply exact PBR loop invariants in the V17 bridge that actually builds
  (the legacy procedural generator was not a V17 core translation unit).
- Report valid per-pass SPIR-V timings and distinguish a software ICD.
- Register module revisions, new Vulkan Compute module C018 and its source
  ownership. Static review found 47 modules, 183 unique paths, no missing
  manifest sources, duplicate source or dangling dependency.

## Consolidated preflight to run when compilation is authorized
`.github/workflows/warp-optimization-preflight.yml`:
Windows Release desktop build (DX11, HLSL, LumaTrace, Genesis, Vulkan);
existing CPU/policy tests; HLSL compilation/reflection of 10 combinations;
render parity for five groups on 31×19 at full and quarter primary budgets;
deterministic coverage checker; day/night and MSAA 1/8 image comparison;
individual opt-in DX11 candidates. Linux desktop Vulkan build and lavapipe
raster smoke; standalone shader compilation/validation, exact cache
contract tests and odd-resolution software Vulkan Compute smoke.
Only small logs/CSV/TSV are archived by the full preflight (no scene ZIP).

This is preparation and static checking, not compilation. Test jobs are not
yet executed; WARP/lavapipe test correctness but not HD620 FPS, EU stall,
thermal/power, or native driver behaviour. Real-scene moving-camera
comparisons on Intel HD620 and Iris remain required before promoting
experimental flags or asserting exact parity against the previous master.
No experimental flag is forced globally. macOS and Android are not validated
by this workflow. The feature branch is not merged into master.
