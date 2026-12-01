# LT2.006 — Stage A (experimental, not compiled)
Base: LT2.005 Build 27, a48115b23976d8dda6eb5735af50d4aad4e10829.

## Implemented
- Global exact compatible manifold edge sharing, independent of 256-triangle culling groups. Retains material/normal/plane barriers and authored opt-outs; ambiguous hash buckets do not join. Global scratch checked against existing CPU ceiling; old group-local fallback remains.
- The canonical corner owner still supplies an identical world-space point and normal. Its conservative group mask remains valid for this point. Reciprocal rectangle slot encoding is unchanged.
- Light priority uses triangle AABB instead of center; camera-adaptive quality uses that priority. AABB false positives only increase priority. Explicit authored levels unchanged.
- Valid extended samples no longer fade away on camera LOD reduction; generation changes still invalidate radiance. No extra GPU resources.
- Cheap squared-distance rejection before exact light evaluation; no change to BVH or final radius test.

## Deliberately not implemented in Stage A
Unlimited spatial light list, per-light visibility cache, analytic reconstruction and targeted interior samples require separate shader/buffer and shadow validation. The 64-light cap remains. Do not claim removal of all seams or performance gains from this stage. Untested Windows/HLSL integration; run native diagnostics and PHOTO-006 only after authorization. Existing earlier preflight scripts describe historical implementations, not this stage.

## Update discipline
Five method passes, five code passes, independent modules, actual measurements separate from simulations. No full build or CI authorized for this commit.
