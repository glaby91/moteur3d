# LumaTrace 2 — modular maintenance map

Refactor from c50b93a2959d4c2a2c929d0b95733292f56ca648. No native compile or workflow authorized. No intended algorithm change.

| Module | Responsibility |
|---|---|
| m3d_lumatrace2_authoring.h | parseSampleLevel, applyInstance: authoring JSON and precedence |
| m3d_lumatrace2_policy.h | distance thresholds, hysteresis, corner ordering, area policy, packed ABI |
| m3d_lumatrace2_plan.h | build, invalidateLighting, rebuildSelection, collectWork, advanceTransitions, schedule |
| m3d_lumatrace2_gpu_d3d11.inl | resource allocation, budget, compute submission, state publication and reset |
| m3d_lumatrace_gpu_d3d11.cpp | existing LumaTrace1/GI unchanged, integration of extended implementation |
| m3d_lumatrace_shader.h | CSShadeSelectedPoints, existing light/BVH traversal |
| m3d_directx11_raster_shader.h | lt2Position, lt2Barycentric, lt2Interpolate, lt2Diffuse |

Scheduler sequence: invalidate light epoch -> rebuild selection if required -> collect missing samples within budget -> advance fades -> publish pending state. No new Z instance; no Escargot change. Keep helper interfaces narrow. The implementation include is included once so CMake and legacy build targets are unchanged.

## Validation
- policyExact: PASS
- schedulerOrder: PASS
- unchangedRebuild: PASS
- unchangedDispatch: PASS
- unchangedFade: PASS
- unchangedGPUBase: PASS
- unchangedGPUDispatch: PASS
- unchangedPublication: PASS
- unchangedAllocation: PASS
- unchangedBudget: PASS
- authoringExtracted: PASS
- unchangedRasterOutsideLT2: PASS
- interpolationEquivalent: PASS
- noWorkflowChange: PASS

Re-executed independent JS model: 75 policy cases, 100000 ABI cases, 2000 hysteresis cases; 8192 triangles / 96 frames, 100000 interpolation cases. Population benchmark unchanged in point counts and queue convergence. Model and static extraction checks are not C++/HLSL compilation or hardware validation.
