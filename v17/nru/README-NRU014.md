# NRU 014 — Spherical Matrix Engine

Independent experiment derived from the validated NRU 013 beta. The existing WARP renderers remain unchanged.

## Contract

- One canonical **surface atlas per object family**, not per view or per scene.
- Instance record = family ID + local-to-world rotation + translation + positive scale.
- Direct surface addressing: a conservative bounding sphere selects candidates in screen tiles; the camera ray is transformed by the inverse instance matrix.
- A box uses six plane charts; a sphere uses one periodic longitude/latitude chart; a cylinder uses one periodic side chart and two cap charts.
- No search through angular snapshots, no triangles submitted, no dependence on previous frames.
- Analytic surface intersection yields the nearest valid depth and chart coordinates. All objects compete in the same depth buffer. Normals are transformed by the inverse transpose.
- The atlas is sampled only for the winning visible surface. A simple directional diffuse response is independent of the baked color.

## Current prototype

A synthetic procedural teacher acquires three 128 x 128 canonical atlases. NS14 stores RGB8 chart data. Reload allocates and reads the saved texels without reevaluating the teacher. The runtime itself is a portable CPU reference implementation.

`nru014.exe results 320 180` (or `./nru014 results 320 180`) runs 72 offset camera poses around a scene of repeated shapes. It writes BMP captures, chart previews, the binary bank and CSV/JSON statistics. Twelve orbit views and an inside-object view use an unculled reference; box plane intersections use a separate reference implementation. The continuous synthetic teacher evaluates surface colors for the error check. The sphere and cylinder intersections are shared by both paths, so this is not an independent full geometric reference for those shapes.

## Acceptance

- Exact atlas round trip and periodic seam.
- Inverse rotations, box inside/outside, cylinder side/cap, sphere hit and behind-camera tests.
- No owner/depth discrepancy against the brute-force reference.
- RGB mean absolute error < 0.6/255, maximum <= 6/255 over the orbit.
- No triangle submissions in the prototype.

## Limits and next step

No WARP material extraction, arbitrary concave meshes, alpha/refraction, dynamic shadows, PBR reflections, GPU execution, or hardware FPS claim yet. Analytic intersections remain per-pixel calculations. The sphere is an acceleration/addressing envelope, not a substitute for the real surface. General objects require chart geometry/position and normal data, with multilayer charts for overhangs and concavities. Next: extract canonical charts from WARP scene families; implement inverse-projection and tile composition as a GPU compute kernel; compare against the original DirectX reference using held-out cameras, depth, normals and color; accept substitution only when quality and total frame cost improve. Store validated, versioned canonical atlas assets, not redundant angular snapshots.

NRU is spatial reconstruction; LT3 remains temporal and separate.
