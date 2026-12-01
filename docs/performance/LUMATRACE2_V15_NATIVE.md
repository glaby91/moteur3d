# LT2 V15 native experimental port — V17.036

Base V17.035 / a3b9a8ac67ac6e1c814dc2ed7e91883121441852. Isolated experimental branch. V15 is the default when LT2 is enabled in this branch; M3D_V17_LUMATRACE2_V15=0 restores legacy LT2. LT1 remains available.

Native adaptation of the planar V15 reference, not a byte-identical port of its synthetic rectangular fixtures. Connected, exact-edge, same-facing flat surfaces are grouped at scene load, with same source object ID when available; chart count and memory are bounded. Source ID zero uses exact topology and material as a conservative fallback. Curved/nonmanifold/unsupported or capacity-excluded faces remain LT1. No guarantee of complete coverage or FPS gain.

GPU BVH4 visibility grids and RGB radiance atlas use 33x33 maximum per chart. Light footprint crop, conservative AABB no-blocker proof and per-light cap on scheduled visibility cells for chart-covered triangles. Cap is based on actual centroid geometry, not both synthetic diagonal variants; the GPU skips mapped barycenter shading. The atlas is evaluated and read at world-space locations for local diffuse and GI hit points. Ambient and standard sun shadow path stay unchanged; ambient influences visibility budget. Tiny shadows may be blurred or missed. No per-pixel neighbor scan or cubic triangle correction.

Native telemetry lt15_enabled, lt15_charts, lt15_mapped, lt15_updated, lt15_visibility_cells (upper bound, not measured rays), lt15_ray_cap (chart-covered blocked-source baseline), lt15_budget_checks, lt15_blocker_checks, lt15_light_jobs. Unmapped triangles still use LT1; no claim that these counters cover all GPU work. Same 64 light source cap as LT1. Test mode --lt2010-case lt15; fail if fallback or coverage is zero. Day/night WARP smoke checks activation and budget, not hardware performance. Windows HD620 A/B required.

Preflight: topology/adjacency, resource bounds, dispatch and cache invalidation, shader/ABI bindings, native test gate. Do not merge main before native visual and speed results.
