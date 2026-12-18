# GPC-R001
Candidate https://github.com/glaby91/moteur3d/commit/f1db9df485c22cd89f05bbbc9b79e8aa62b595b3 ; baseline ce12ca3f361c00bfd77e18a8ecb26ab35484ef53.
CSIndirect in m3d_raytrace_compute.hlsl removes unused albedo texture sample and sRGB conversion; normal map and incoming radiance unchanged. Compiler likely already removes dead code, so no guaranteed GPU improvement. Validate actual compiled shader path, bytecode, GI parity and timings. Candidate default, uncompiled and unmeasured. Not a change to LT or Genesis.
