# LT2.007 — P4 beta / V17.636

Base: V17.032 LT2.006 Build 30, commit 26ff7ab9068eca3e2068c2f837045c907e82d01b. No compilation authorized. Scene is a separate local beta; do not overwrite V17.634. Z Shadow issue #96 is out of scope.

## Method preflight (five checks)
1. P4 re-read from beta recalibration: area <=0.25 -> 1; (0.25,0.5] -> 2 below 15m; (0.5,1] -> 2 below 60m; >1 -> 2. Zero remains conservative light-group culling. Native distance, not light-weighted distance.
2. Keep three aliasable corners for all native candidates; schedule at most one extra per triangle. A level is a request, not a ray count; aliases and cached samples may be used by adjacent triangles. Legacy explicit area-policy=0 remains for A/B.
3. Existing shared-edge manifold/material/normal guards and bounded CPU/GPU layout stay. Native P4 suppresses rectangle links: existing cubic interpolant uses the center, unlike quad mode. Shared endpoint continuity is guaranteed in the mathematical model only for actually aliased edges; uncovered edges and shadow boundaries still need visual validation.
4. Independent numeric simulation: 200000 random matrix cases, hysteresis at 15/60m, 100000 edge checks; max edge gap 0. On beta V17.636 prior data: 212521 potential candidates, at most 637563 unshared corner slots; cold requested samples day 318395 vs 565095; night 1509466 vs 2134672. These are not native ray or FPS measurements.
5. Keep stable source/geometry and isolated branch; no technique change to BVH, lighting shader or shadow path; no automatic compile. Explicit authored 1 opts out. Other requests obey native cap in P4; legacy manual opt-out is an internal A/B switch.

## Code preflight (five checks)
- Exact source anchors checked before substitutions. Default area policy becomes P4 when LT2 is enabled, explicit 0 keeps old manual mode.
- Both allocation passes use same classification; all native candidates store three slots and only request 0/1 additional; existing validation, CPU/GPU bounds and fallback retained.
- Request histogram updated at selection refresh; both native/readback Stats paths emit levels 0..4 via Z Telemetry. Counts are requested levels, not actual rays or unique active samples.
- Independent JS model and boundary script included. Not a C++/HLSL compilation, not WARP, not a GPU test. Partial/nonmanifold edges, exact normal mismatches and stale caches still require native verification.
- Module revisions updated independently. Product build and workflow version remain unchanged until explicit compilation approval. No main/master merge.

## Validation before release
Same beta geometry and cameras, LT1/LT2.006/LT2.007, matched source limits, day/night, static/moving, full warmup and cold cache. Record histogram, actual submitted slots, GPU frame time, convergence and visible seams (entry floor). The matrix alone cannot guarantee LT2 faster than LT1.
