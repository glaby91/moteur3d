# LumaTrace 2 — async preparation 001

Experimental branch from master d046f602f43a6dee260c109013703ad5be77352c.
No master merge, no Windows application build or hardware FPS claim.

## Scope

The native Windows LumaTrace 2 GUI now has an independent CPU preparation
worker. As soon as an exploration frame N is submitted, prime the next
real camera pose; subsequent motion ticks replace that candidate while N
is in flight. One running job and one replaceable pending job at most.
The original render worker remains the sole owner of the D3D11 immediate
context and native presentation. The worker does not submit GPU commands,
read GPU textures, or predict an image.

Preparation computes the real camera and masks for the opaque/instanced-box
chunk catalogue. The catalogue contains immutable CPU AABBs copied once
after successful native geometry construction, not a copy of the scene
or BVH. Limit: 262144 chunks (6 MiB of raw bounds; 256 KiB masks per
candidate, plus vector/object overhead). Failure or an oversized
catalogue retains the synchronous render path. New geometry creates a
new catalogue identity, even when counts are identical.

The GUI consumes only a ready candidate with exactly matching pose,
generation, viewport and catalogue identity. The native renderer checks
the actual catalogue identity, camera and mask sizes again. It uses
the masks for the primary camera only, with the original visibility
predicate. Reflection cameras, ellipse/foliage LOD, lighting/GI, LT2
sample scheduling, Escargot plan and all GPU resources are unchanged.
If the new camera differs or the preparation is late, use the normal
code without waiting for the worker. No image interpolation and no
additional GPU readback.

## A/B

Native display + LT2 checked (branch default):
- ON: CSE_WARP_LT2_ASYNC_PREPARE=1 (or unset)
- OFF: CSE_WARP_LT2_ASYNC_PREPARE=0 (legacy path)

Compare same package, scene, resolution, quality, trajectory, day/night
and Escargot state. Separate integrated GPU from discrete GPU. Verify
FPS, P50/P95/P99 frame times, CPU submission, GPU occupancy, input-to-
presentation latency, image parity and scene/backend/resize transitions.
Native GPU pixel readback count should remain zero. Test the GUI movement
path, not only the offline direct-render benchmarks.

Telemetry: lt2_prepare_enabled/hit/compute_ms/age_ms,
lt2_prepare_visibility_used/chunks, lt2_prepare_submitted/replaced/
completed/hits/misses/executed/discarded/failed/worker_total_ms.
The worker total includes discarded work; age is not a GPU execution
overlap measurement. Counters are process-lifetime totals.

## Checks performed 2026-12-11

1. Static: one permanent D3D11 submission worker; independent preparation
   receives only copied pose and immutable catalogue.
2. Actual isolated C++17 mailbox test (GCC, -O2 -Wall -Wextra -Werror
   -pthread): PASS, 50 additional consecutive runs PASS. Covers replacement,
   exact match, duplicate suppression, late result, exception and shutdown.
3. Actual isolated C++17 visibility test: PASS, 262144 exact comparisons
   over 8192 synthetic bounds and 32 cameras; same-count stale catalogue,
   changed camera, wrong size and concurrent publication rejected/checked.
   The local visibility test used the exact V/Camera/math definitions
   extracted from the native engine header as a minimal fixture, not a
   full build of the engine. Four test/header Git blob hashes matched
   the branch files byte for byte.
4. Integration audit: scoped frame context, no GPU context on new worker;
   catalogue reset at geometry rebuild, fallback on mismatch, primary
   camera mask only, no shader or optical algorithm change.
5. Native validation remains outstanding: compile Windows package and
   compare identical camera paths, output parity and actual performance
   before any merge. No FPS improvement has been measured.

Standalone tests are registered with the experimental backend QA targets
(v17_lt2_async_prepare and v17_lt2_visibility_prepare).
Next scope if A/B confirms benefit: assess moving the expensive Escargot
CPU planning and LT2 work selection using immutable inputs and separate
state ownership. Do not parallelize mutable session caches or D3D11
immediate-context calls.
