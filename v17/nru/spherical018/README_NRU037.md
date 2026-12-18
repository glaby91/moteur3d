# NRU037 — Instanced spherical object catalogue

## Contract
Scene source: unchanged NRU020 partition of WARP V17.650. There are three different levels:
1. Logical object (tree, plant, tile, building, ZORB): author-defined parents/known multipart assemblies, coarse selection bounds only.
2. Physical sphere: existing bounded NRU020 surface cell, local instance transform (positive determinant), conservative center and radius, and independent light-shell identifier. The maximum source cell extent stays 4 m; actual maximum shell radius is 3.306 m. No large object is represented by one giant lighting sphere.
3. Intrinsic master: a reusable local HDR acquisition with original material and relevant UVs. Reuse never requires generating WARP meshes at playback. A full multi-sphere object can further share a prefab with other exact instances, with its own world pose and independent light shells.

The 620 acquired geode masters are pinned; no replacement, rendering, or re-acquisition of those masters. Material/UV-specific geometry is never merged merely by name or proximity. Positive scale/orthogonal-yaw equivalents are checked numerically, with anisotropic scaling allowed only without a normal-map channel. Directional appearance is not certified by geometry parity; dense and concave objects may require more view directions or depth layers. Contextual light must be acquired per physical shell, not baked into reusable masters.

## Actual WARP scene catalogue (local execution)
- 6,576 authored parent instances -> 5,265 logical objects; 4,347 single-sphere and 918 multi-sphere.
- 19,244 physical sphere placements; unchanged source placements and 620 archived masters.
- 10,463 old geometry/material master IDs -> 7,601 reusable masters (2,862 acquisitions avoided; 27.35%); 6,981 new intrinsic masters remain to acquire.
- 2,010 masters serve multiple placements; one imported grass master serves 1,356 placements, one terrazzo tile master 756 placements, one dark steel mullion master 207 placements.
- Multi-sphere prefabs: 918 object placements -> 644 unique assemblies; 83 repeated prefabs remove 3,977 repeated child slots. Five tree pairs are exact rigid prefab matches; unmatched trees are not replaced with approximations.
- Max measured vertex equivalence error 2.10e-14 m, relevant UV error 6.44e-14; max prefab reconstruction component error 2.85e-14. These are offline geometry checks, not optical-image certification or FPS measurements.

## Implemented pipeline
- [Scene instance catalogue](scene_instances037.py): masters.json, instances.json, objects.json, acquisition-plan.json.
- [Assembly prefabs](prefabs037.py): prefabs.json, object-placements.json, report.json. Preserves instance IDs for each light shell.
- [Blender intrinsic HDR master](master_sphere027.py): consumes the acquisition plan; original master tiles are immutable. Acquisition of a master happens once for all exact instances.
- [Instance compositor export](export_instances037.py): one local point buffer per acquired master plus a compact matrix/normal-transform buffer per instance; references to the remaining masters are never substituted. The packet exporter verifies all retained samples are inside their destination sphere.
- [Free camera pilot](viewer_instances037.html): WebGL2 drawArraysInstanced, one draw per loaded master, no original mesh or per-instance point duplication. Intrinsic neutral shading only, not a fully illuminated WARP scene. Point samples are reduced from source masters; master resolution is not overwritten.
- [Unit tests](test_instances037.py), [actual catalogue report](instance037-report.json), [actual prefab report](prefabs037-report.json), [CI](https://github.com/glaby91/moteur3d/actions/runs/50301108226).

The successful CI pilot acquired two real masters (vegetation and actual terrace tile, 512px per cube face, 8 Cycles samples) and composed their 2,112 authored placements in two WebGL instanced draws. Both camera views passed the browser check. The packet contained 4,531 unique points versus 3,820,836 expanded-equivalent points; 217,488 bytes of master samples and 185,856 bytes of instance transforms. This is measured storage, not a GPU FPS claim. The latest prefab-expansion code additionally passed local reconstruction of all 19,244 placements and light-shell IDs. [Verified viewer](https://github.com/glaby91/moteur3d/actions/runs/50301108226/artifacts/17229305512) · [Actual Blender HDR pilot](https://github.com/glaby91/moteur3d/actions/runs/50301108226/artifacts/17228912886) · [Full catalogue](https://github.com/glaby91/moteur3d/actions/runs/50301108226/artifacts/17228583059). This is a reduced-resolution functional test rather than the ultimate master bank. Original HDR and derivative playback buffers are distinct. Future acquisition can use the NRU027 tiled high-definition path without changing master identity. The next step is contextual light for more object types, coverage of concavities/transmission, and general scene composition. Do not claim a complete full-scene render from this catalogue.
