# LT2.5.010 — native ZE2 shared-light cache

Experimental DX11 integration, default OFF. Set CSE_WARP_LT25_SHARED_LIGHT_CACHE=1 before launching, in addition to the existing ZE2 visibility/shared-light options. Does not require NRU or frame generation. Keeps existing atlas projection, draw order, geometry, shader code, MSAA, resolution and ray budgets unchanged. No Vulkan changes.

## Native mechanism
- Reuse the CPU SharedLightPlan only when every ordered logical block (first,count) matches, never from a hash. Existing 120000-triangle sharing eligibility is unchanged.
- sourceIllumination in m3d_escargot_projected_d3d11.h uses immutable source vertex/material IDs, light direction, materialDiffuse.w and shadowDepth with shadow transform and zShadowDualUp.w. The exact 276-float snapshot is built from the same FrameConstants passed to the existing DX11 constant buffer. Camera pose is not an input of this particular shader function. Changes to shader dependencies require updating the contract.
- Reuse the resident computed vertex-light buffer only with matching plan, finite bit-identical light constants, source SRV, shadow SRV, shadow upload revision and immediate context. Scene identity/revision change, source invalidation and device change clear memo state. No readback. A failed dispatch invalidates the GPU key; the original direct-light fallback remains. Projection and material sampling still execute for the current camera. No previous rendered image is introduced by this change.
- Added ze2_light_dispatch_skipped to frame telemetry, separate from the preexisting whole-optical-image cacheHit. Counters ze2_light_triangles/groups retain their logical meaning even on a skipped dispatch. Engine/profile layout changes require a coherent rebuild of the package.

## Local standalone validation
GCC C++17 -O2 -Wall -Wextra -Werror -pedantic and separate UBSan builds passed, on actual published header/test bytes (Git blob hashes verified).
- shared_light_cache_test.cpp: 276 individual constant changes, 10000 randomized plan transitions (6623 hits, 3377 misses), key mismatch and invalidation cases, camera-only change, nonfinite constants. First test run exposed an assertion that assigned an already-equal value; corrected test mutation, then both builds passed.
- shared_light_plan_test.cpp: exact parity with original SharedLightPlan (actual header blob cd8d5d514c92c634f6400d61e9e7be2c1e15ae97), 1000 synthetic frames of 3000 blocks (96000 triangles), 666 hits and 334 misses; identical records, counts, eligibility. Three paired CPU timings ms: 59.808/16.0794, 30.6695/9.78554, 31.8637/16.0561, medians 31.8637/16.0561. UBSan also passed. Timings are noisy container CPU microbenchmarks, not FPS or GPU measurements. Cache hit ratio is constructed, not observed on WARP.
- Tested blobs: m3d_lt25_shared_light_cache.h f73755c7e7546dae8b751f1e82207ae7f29b0315; shared_light_cache_test.cpp 596817c6638eac3c782fc27c622e779fff23fbee; shared_light_plan_test.cpp 10360b71cfda3435d4754ea5ac0cdd3395b3c144.

## Reproduce from repository root
```sh
INC=experiments/2026-10-30-cote-ete-gt/native_v14/src
for TEST in shared_light_cache_test shared_light_plan_test; do
  c++ -std=c++17 -O2 -Wall -Wextra -Werror -pedantic -I "$INC" v17/temporal/$TEST.cpp -o /tmp/$TEST
  /tmp/$TEST
done
```

## Remaining gates
Native Windows/D3D11 code and HLSL have not been compiled or run in this turn. Verify dependency closure and D3D11 resource lifetime on actual device, scene/material edits, day/night, atlas change, camera movement, pool/geode and device reset. Compare ON/OFF with actual HD620 timings, skipped dispatch count, image parity and EU occupancy; cache may miss on changing selected blocks. No production activation, no merge, no claim of GPU gain. No LT3/NRU dependency.
