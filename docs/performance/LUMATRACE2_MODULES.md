# LumaTrace 2 — modular maintenance map

Refactor from c50b93a2959d4c2a2c929d0b95733292f56ca648. No native compile or workflow authorized. No intended algorithm change.

| Module | Responsibility |
|---|---|
| m3d_lumatrace2_authoring.h | parseSampleLevel, applyInstance: authoring JSON and precedence |
| m3d_lumatrace2_policy.h | distance thresholds, hysteresis, corner ordering, area policy, packed ABI |
| m3d_lumatrace2_plan.h | build, invalidateLighting, rebuildSelection, collectWork, advanceTransitions, schedule |
| m3d_lumatrace2_dispatch.h | read-only DispatchView: work/state ranges and 64-thread group count, without API handles |
| m3d_lumatrace_shader_abi.h | fixed 15,488-byte parameter layout shared by HLSL and future SPIR-V, with offset assertions |
| m3d_lumatrace2_limits.h | backend-neutral GPU work-budget text parsing and memory limits |
| m3d_lumatrace2_gpu_d3d11.inl | DX11 resource allocation, compute submission, state publication and reset |
| m3d_lumatrace_gpu_d3d11.cpp | existing LumaTrace1/GI unchanged, integration of extended implementation |
| m3d_lumatrace_shader.h | CSShadeSelectedPoints, existing light/BVH traversal |
| m3d_directx11_raster_shader.h | lt2Position, lt2Barycentric, lt2Interpolate, lt2Diffuse |

Scheduler sequence: invalidate light epoch -> rebuild selection if required -> collect missing samples within budget -> advance fades -> publish pending state. LT2’s selection, sampling policy and state machine remain shared C++ code. The DX11 backend still owns D3D11 resources and dispatch; it now consumes the backend-neutral DispatchView and parameter ABI. HLSL and all shader formulas remain unchanged. No new Z instance; no Escargot change. The implementation include remains included once, so existing build targets are unchanged.

This extraction does not implement a Vulkan executor or claim LT2/Vulkan support. Vulkan still needs its own SPIR-V pipeline and resource/synchronization adapter. Escargot’s GPU trace/projected passes also need a Vulkan implementation; their existing CPU plans remain the reference.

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

## Backend-neutral extraction pass
Run `node v17/tools/lt2_backend_neutral_preflight.js` to check the API-free headers, HLSL field order and fixed parameter offsets, DX11 adapter use of the shared view, and 1,000 deterministic dispatch/budget cases. This preflight is a model/static check; a native Windows build and Linux/macOS Vulkan shader validation remain separate gates.
