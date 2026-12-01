# Z Shadow 001 — persistent solar shadow projection
Base: validated master 088499c5c22af67f77fdcea228d6921e683f3a93. Experimental branch only. Scene geometry is not changed.

## Contract
One 1024² world-space depth map, scene/BVH bounds fit, no extra texture samples or ray casts per raster frame. The animated cycle deliberately uses a fixed daytime (12:30) projection; live illumination (including night) continues to change. Manual solar time uses deterministic 15-minute bins; geometry/material revision invalidates the cache. Camera movement and intensity alone are not invalidators. Approximate solar angle during automatic animation is deliberate, not physical accuracy. No new point-light shadow algorithm; Compute retains its existing geometric ray tests, with live light energy.

The projection direction is derived from the same cached right/up basis on CPU, DX11/LT, Vulkan, Escargot and atmosphere. CPU uses the same nine receiver-plane taps as raster instead of its 25-tap fallback. Vulkan direct diffuse/specular now explicitly follows daylight. No new uniform layout. Thin projected opaque triangles are conservatively stamped into intersected texels at map construction, with far-side/receiver-plane depth guard; no ray count increase. Exact edge-on triangles and transmissive materials are skipped. The overlay may widen thin shadows; steep surfaces and overlapping casters still need real rendering validation. Non-triangle primitives use existing ray sampling.

## Verification so far
Static audit of the actual master paths. Internal synthetic test: 1,000 strips at randomized angles, widths .05–1.45 texels, lengths 3–83 texels; 64,000 centerline samples. Original point sampling covered 43,131; cell intersection covered 64,000. Far-depth guard was at or behind the center plane for all 64,000 and all were detectable at one test depth unit behind. These are isolated geometric model results, not native shader results or actual FPS. No native build or GPU benchmark yet. 
