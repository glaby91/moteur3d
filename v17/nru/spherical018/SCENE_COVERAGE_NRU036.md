# NRU036 — Scene coverage and compositeur status

**Scope: direct display in the new geode compositeur (NRU028–034), not contextual reflections or earlier scene prototypes.** Source release: WARP `scene-z-orb-V17.650`. Exact placement identity is parent ID, asset SHA and physical partition cell.

| Unit | Original WARP catalogue | Directly displayable via current geode bank | Missing in current geode composer |
|---|---:|---:|---:|
| Authored instances | 6576 | 620 | 5956 |
| Physical placements after partitioning | 19244 | 620 | 18624 |
| Unique geometry/material masters | 10463 | 620 | 9843 |

No unmatched planned placement; no partially covered authored parent in this comparison. All 620 parent/asset/cell identities match. The existing partitioner reported no unsupported geometry types. This does **not** certify that all geometry is acquired or that the full scene is rendered by NRU.

## Local ZORB accessories missing from direct display

19 original authored instances, 78 physical placements, 67 new unique masters:

- External support/frame (44 placements), plinth and floor (9 placements each).
- Entry landing and three steps.
- Twelve light objects (geometry only; actual source lights remain to be imported).

All original IDs and placements are in the [annex queue](coverage036/zorb-annex-placements.json). The remaining 5937 missing authored instances belong to the rest of the scene, including the pool, lift, vegetation, glazing, mirrors, fresco, lighting fixtures and other architectural parts. Some may already appear in the acquired reflected environment or earlier legacy experiments; they are not direct objects in the current geode viewer.

## Compositeur implementation

- [NRU028 export](export_freecam028.py) derives surface points from EXR Position/Normal/material layers and local placements.
- [NRU029](freecam029.html) depth-tested perspective surfel composition, four closest Cycles angular layers, local HDR and camera navigation.
- [NRU030](freecam030.html) physical point LODs 1/16, 1/64, 1/256, 1/1024; [verified viewer](https://github.com/glaby91/moteur3d/actions/runs/50270887237/artifacts/17217630737).
- [NRU033](freecam033.html) reversible original alpha-coverage mask; [verified viewer](https://github.com/glaby91/moteur3d/actions/runs/50289937289/artifacts/17224551337).
- [NRU034](freecam034.html) reversible depth-aware local HDR correction; [verified viewer](https://github.com/glaby91/moteur3d/actions/runs/50290256387/artifacts/17226080065). Held-out RGB mean absolute error 17.5185 -> 17.4191, only marginal improvement. NRU033 and NRU034 are separate candidate viewers; their switches are not yet rolled into a single executable.
- NRU035: 12 higher-resolution masters acquired and archived, 2 mm target physical pitch. Not a complete 16K/64K full-scene bank.

The current NRU028 exporter explicitly assumes 620 unique masters and 620 shells. For a full-scene composer, replace this assumption with an asset-to-placement mapping allowing reuse of masters by multiple instances; page/stream the data spatially. First expansion should be the 19 missing ZORB accessories, then the rest of the full scene. No WARP C++ integration, no validated physical GPU FPS or source dynamic lighting yet.

## Evidence and reproduction

- Original catalogue [NRU020-ci catalogue](https://github.com/glaby91/moteur3d/actions/runs/49910750467/artifacts/17052186414).
- Current direct-display plan [NRU026 plan](https://github.com/glaby91/moteur3d/actions/runs/50176138729/artifacts/17174085570).
- [Exact complete instance inventory (CSV)](coverage036/scene-coverage.csv) · [machine-readable totals](coverage036/scene-coverage.json).
- [Reproducible audit](scene_coverage036.py): `python scene_coverage036.py --catalogue catalogue --plan plan/zorb-plan.json --out coverage`. No new renderer or capture is required for the audit. CI compares the published evidence with the original artifacts.
