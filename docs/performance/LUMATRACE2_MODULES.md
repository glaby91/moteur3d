# LumaTrace 2 — modular maintenance map

Refactor from c50b93a2959d4c2a2c929d0b95733292f56ca648. The LT2 selection and scheduling policy is shared C++ code; each graphics API owns its resources, dispatch and synchronization.

| Module | Responsibility |
|---|---|
| m3d_lumatrace2_authoring.h | parseSampleLevel, applyInstance: authoring JSON and precedence |
| m3d_lumatrace2_policy.h | distance thresholds, hysteresis, corner ordering, area policy, packed ABI |
| m3d_lumatrace2_plan.h | build, invalidateLighting, rebuildSelection, collectWork, advanceTransitions, schedule |
| m3d_lumatrace2_dispatch.h | read-only DispatchView: work/state ranges and 64-thread group count, without API handles |
| m3d_lumatrace_shader_abi.h | fixed 15,488-byte parameter layout shared by HLSL and Vulkan SPIR-V, with offset assertions |
| m3d_lumatrace2_limits.h | backend-neutral GPU work-budget text parsing and memory limits |
| m3d_lumatrace2_gpu_d3d11.inl | DX11 resource allocation, compute submission, state publication and reset |
| m3d_lumatrace_gpu_d3d11.cpp | existing LumaTrace1/GI unchanged, integration of extended implementation |
| m3d_lumatrace_shader.h | LT2 selected-points and Vulkan center-radiance kernels; shared light/BVH traversal |
| v17/vulkan/m3d_vulkan_lt2_data.h | Vulkan scene/geometry packing and shader parameter construction |
| v17/vulkan/m3d_vulkan.cpp | Vulkan LT2 resource setup, compute dispatch and telemetry |
| v17/vulkan/shaders/raster.frag | LT2 radiance interpolation using the carried primitive identity |

Scheduler sequence: invalidate light epoch -> rebuild selection if required -> collect missing samples within budget -> advance fades -> publish pending state. DX11 and Vulkan consume the shared plan and parameter ABI. The Vulkan raster path carries the primitive identity needed to interpolate LT2 radiance.

## Current branch audit — 2026-12-03

Branch: `feature/lt2-backend-neutral-core-001`; PR #107. **LT2 Vulkan wiring is present in this branch, but the current branch head has not yet been validated by CI or on physical GPU hardware.** This implementation is an LT2 compute-assisted raster path. It does not port all LumaTrace GPU features or Escargot to Vulkan.

### Present in source

- Backend-neutral dispatch view and fixed shader parameter ABI.
- Vulkan geometry/scene packing, two SPIR-V compute entry points, LT2 dispatch and raster interpolation.
- An opt-in `M3D_V17_LUMATRACE2_VULKAN` path and a separate `LT2_Vulkan` profile in the branch's modular benchmark.
- Static preflight checks for source wiring and a deterministic dispatch/budget model.

These source checks establish that the expected pieces are wired by name; they do not prove a native build, execution of the LT2 Vulkan profile, correct GPU synchronization, image quality or performance.

### Validation gap and stale records

Windows workflow run #12 passed at commit `ea4d8315c289277b5b651b9a1d755b74662572d5`. It compiled `lumatrace_lt2_selected_points.comp.spv` and passed the then-configured 18-frame benchmark, but that run used Vulkan Raster and LT2 DX11 profiles; it did **not** execute LT2 Vulkan.

The current feature branch is six commits ahead of `master`, while run #12 used a commit three commits ahead of `master`. Therefore the successful run predates the current Vulkan dispatch, interpolation and dedicated `LT2_Vulkan` benchmark wiring. The PR description and earlier extraction notes that say there is no Vulkan executor are stale; the validation result remains a valid result for its older commit only.

### Gates before calling LT2 Vulkan operational

1. Build the current branch head with the Vulkan SDK and confirm both Vulkan LT2 compute entry points are generated and packaged.
2. Run the dedicated `LT2_Vulkan` benchmark profile on that exact head. Preserve logs, captures, and telemetry, and confirm `vulkanLt2Enabled` is true for the LT2 frames rather than relying only on a successful raster frame.
3. Exercise enable/disable, lighting changes, scene replacement, frame transitions and resource lifetime; inspect the compute-to-raster visibility and synchronization on a real Vulkan driver.
4. Compare matched day/night and moving-camera captures against Vulkan Raster and LT2 DX11. Measure frame time and memory on representative physical hardware, including the HD620 target where available. Software CI results cannot establish those properties.
5. Confirm how a user enables the mode outside the benchmark. The current benchmark uses an environment switch; a user-facing settings/control path has not been verified.

Escargot's GPU trace/projected passes are still a separate Vulkan porting task. They are outside the current LT2 compute-assisted raster implementation.

## Prior isolated validation record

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

The earlier independent JavaScript model covered 75 policy cases, 100000 ABI cases, 2000 hysteresis cases, 8192 triangles / 96 frames, and 100000 interpolation cases. The later backend-neutral preflight models 1000 deterministic dispatch/budget cases and checks source contracts. These are model/static checks, not native C++ execution or GPU rendering.
