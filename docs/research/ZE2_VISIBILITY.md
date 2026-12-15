# ZE2 receiver visibility on LT2 / D3D11

Run LANCER_WARP.bat in the ZE2 Windows package. LANCER_WARP_010.bat selects the previous atlas and LANCER_WARP_008.bat selects four layers. ZE2 needs CSE_WARP_ESCARGOT_ATLAS_010=1 and CSE_WARP_ZE2_VISIBILITY=1. The standalone ZE010 diagnostic script still compares 008 and 010. The Windows workflow explicitly sets ZE2 for its day and night diagnostic processes.

## Scope

The runtime changes receiver selection and atlas extent. Shared spiral acquisition and source LOD remain separate experiments. Existing source geometry, materials, locks, water priority and the 120000 padded triangle ceiling stay in place. Four primary layers share 90000 triangles when tiles are present. At the maximum of 60 extra tiles, each tile gets only 500 padded triangles. More receivers can therefore reduce source completeness. The Vulkan path is separate.

The new mode tightens the projection of low-transmission one- and two-triangle panels when fully beyond the near plane. With more than 24 eligible candidates a 160 by 90 depth mask estimates their visible area. The mask only ranks receivers. Other geometry can still occlude them in the final image. Water ranks first. History boosts priority by 35 percent instead of unconditionally winning. There are no scene names or object IDs in the runtime logic. The asynchronous worker and main planner use the same projected bounds.

## Reproduction

Run python3 v17/tests/ze2_check.py path/to/benchmark-civic with the verified V17.650 release and g++ on PATH. The ZE2 workflow publishes both CSV files. Compile v17/tests/ze2_depth.cpp separately with C++17 to check the visibility histograms against independent ray intersections on 1024 randomized overlapping scenes.

Four 256-pose orbits use the 620 authored panels and the original camera presets. Compare two bounds policies, four receiver caps and five history modes. Zero bonus represents strict prior selection with box area ranking. A bonus of one uses visible area without history. Coverage is the share of the 640 by 360 receiver-only depth buffer's foreground samples belonging to panels admitted by the atlas packer. Both buffers share the rasterizer. The model omits full-scene occlusion, runtime sidedness filters, other receivers, material shading, source budgets and camera revisit caches. Selection changes count entries plus exits per frame and do not measure displayed flicker.

| Route | Modeled 24 strict box | 64 tight with 1.35 | Changes without / with bonus |
| --- | ---: | ---: | ---: |
| Facade 1920 x 1080 | 9.49% | 98.90% | 2.56 / 2.16 |
| Inside 1920 x 1080 | 68.50% | 99.91% | 4.65 / 3.22 |
| West 1366 x 768 | 11.55% | 98.79% | 15.35 / 10.93 |
| Inside return 1366 x 768 | 40.97% | 96.82% | 8.39 / 7.06 |

64 is the smallest tested cap exceeding 95 percent on every route with this bonus. The 96 variant gained about one percentage point on the facade while increasing selection changes there and reducing the guaranteed tile quota. The west route still shows frequent changes. These numbers measure admission only. Before promoting to master, compare shaded images, frame times and memory on hardware, especially under motion and pool lighting changes.
