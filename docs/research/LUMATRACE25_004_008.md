# LT2.5.004–008 — common temporal pipeline, laboratory revision

## Implementation
- 004 MotionRegion: interval bounds for translation and rotation basis components, fixed projection. Always-in/out proofs, exact fallback on uncertainty. No native adapter until arithmetic equivalence and amortization on real routes are demonstrated.
- 005 ExactCache: fixed-capacity direct-mapped storage with complete key equality, reference provenance and expiration. No allocation by the container; Value itself may allocate. Cache collision is a miss. World-invariant scope requires adapter proof.
- 006 exactLighting: conservative admission for diffuse, specular and transparent data; no pose-independent reuse of specular/transmitted data. Unknown surfaces reject. This is a policy, not a radiance cache implementation or denoiser.
- 007 dirty: tile validity predicate (complete dependencies, reference, age, reactive status); not a GPU tile dispatch or per-pixel reprojection. Caller must include all neighbouring/secondary-ray dependencies.
- 008 Budget: bounded admission of optional work, integer overflow guard, mandatory rendering unaffected. Not yet a GPU timestamp scheduler or automatic quality control.
No frame generation, no quality reductions, no imported third-party code. Shared by future LT3 adapters.

## Actual local tests
Files tested with GCC C++17 -O2 -Wall -Wextra -Werror -pedantic -ffp-contract=off -fno-fast-math. UBSan separate run PASS. Published Git blob IDs verified:
- temporal_pipeline.h d258bbe92f8966ae2a3466f2a1effa6176aee97b
- temporal_pipeline_test.cpp 003dbb9556932cce38cbcc2b9fb209fb636ade6b

32 frames/region, 4096 spheres, 100 anchors, yaw +/-0.035 radians and translation +/-0.5 m per axis:
13,107,200 decisions, 12,173,728 stable, 933,472 fallback, 409,600 proof builds, 0 mismatches. Cache/confidence/dirty/budget assertions PASS, including 10,000 random dependency invalidations, collision, age, reactive and budget overflow cases.
Initial branch-per-object evaluation: 79.40 ms baseline, 132.08 ms proof+reuse. Improved mask copy + uncertain list: three paired runs baseline/proof+reuse (ms): 65.2707/96.9412, 69.7494/103.085, 88.6561/122.022. Median 69.7494/103.085 (+47.79% time). Reject activation for this workload.

Longer synthetic region lifetime: replace frame<32 by frame<128 in a temporary copy of the test. 52,428,800 decisions, 48,690,560 stable, 3,738,240 fallback, 409,600 proof builds, 0 mismatches. Three paired runs (ms): 334.847/196.564, 210.013/125.741, 215.096/104.384. Median 215.096/125.741 (-41.54% time). This does not establish realistic camera region lifetime or engine FPS. Measurement excludes shared test setup, containment check and parity loop; includes classifications and mask copy/fallback, not complete native preparation.

## Reproduction
From v17/temporal:
```sh
c++ -std=c++17 -O2 -Wall -Wextra -Werror -pedantic -ffp-contract=off -fno-fast-math temporal_pipeline_test.cpp -o temporal_test
./temporal_test
```
For UBSan add -fsanitize=undefined -fno-sanitize-recover=all and use -O1.

## Native gates
Existing 002 exact-pose memo remains experimental OFF by default. 003–008 are standalone policies/prototypes; no native integration added by this revision. Audit native float contraction, identity and dependency tokens, real reflective paths, lifetime and costs before wiring. Test actual pool, geode, exterior, day/night, abrupt rotations on HD620 and recent GPU. Separate actual FPS and quality; no native compile, no merge. Local container could not clone GitHub (DNS unavailable), so source read/write used GitHub connector, and local standalone source hashes were compared.
