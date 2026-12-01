# LT2.003 — Overflow hardening (OF01–OF06)

Status: source and independent numerical preflight only; no compiler, no shader build, no hardware validation. Base 5aeb10f. No master promotion.

- OF01: DXGI adapter3 LOCAL memory budget minus current process usage, reserve at most one quarter of that available amount, capped at 128 MiB for the optional LT2 GPU buffers. Unknown budget: 32 MiB. Also cap each optional resource to 128 MiB. Budget is checked at configuration, not a reservation or continuous VRAM monitoring.
- OF02: sticky LT1 fallback on optional allocation, shader creation, invalid plan/BVH, scheduling or submission errors. Reset on scene/device change, user toggle or policy change. Device removal remains a real renderer error. Debug output reports the reason. No repeated allocation every frame. Base LT1 itself is not protected by these new memory caps.
- OF03: pixel-shader dimensions checks on extension map, aliases, sample states, radiance, owner and vertex stream. Base LT1 primitive mapping remains unchanged.
- OF04: validate remap/alias/owner/token consistency once; verify work batch and dirty upload bounds before submission.
- OF05: finite checks for optional geometry, normals, light inputs and interpolation/radiance; reject optional candidate positions outside +/-1e6 units and invalid normals. Compute invalid extended sample sums are replaced by zero. This does not sanitize every legacy shader or asset.
- OF06: pre-count candidates/slots; bound estimated CPU vector payload (including temporary tables, full reserves and BVH validation scratch) to 256 MiB before large allocations. Native uses sizeof(Candidate); model assumes 32 bytes. Allocator, driver and existing engine overhead are not included.

Reference scene population from previous V17.634 audit, without sharing: optional GPU payload 27,916,768 bytes (26.62 MiB); the 32 MiB unknown-budget ceiling admits that estimate. Worst case 320,032,768 bytes is rejected. Actual available memory and exact scene must be tested on hardware. All-or-nothing fallback deliberately avoids partial allocations and inconsistent shared edges. Work budget remains 512 default / 4096 max; no new rays, no Escargot or BVH modification, no workflow modification.

Five passes: memory, indices/uploads/queue, fallback lifecycle, shader range/numeric guards, BVH + source checks. Results: [JSON](LUMATRACE2_SHARED_OVERFLOW.json). Reproduce model: node v17/tools/lumatrace2_shared_overflow.js.

Before promotion: native compilation only with explicit approval, verify actual GPU allocations and fallback on HD620, simulate low memory and device removal, compare exact night bench camera and measure PS cost. The extra dimension checks can have a performance cost. No claim that the bench image is fixed or the code compiles until verified.
