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

Branch: `feature/lt2-backend-neutral-core-001`; PR #107. **The Vulkan LT2 renderer now compiles on Windows CI, but the 18-frame validation is still blocked by LT2 Vulkan initialization on the software Vulkan device.** This implementation is an LT2 compute-assisted raster path. It does not port all LumaTrace GPU features or Escargot to Vulkan.

### Present in source

- Backend-neutral dispatch view and fixed shader parameter ABI.
- Vulkan geometry/scene packing, two SPIR-V compute entry points, LT2 dispatch and raster interpolation.
- An opt-in `M3D_V17_LUMATRACE2_VULKAN` path and a separate `LT2_Vulkan` profile in the branch's modular benchmark.
- Static preflight checks for source wiring and a deterministic dispatch/budget model.

These source checks establish that the expected pieces are wired by name; they do not prove a native build, execution of the LT2 Vulkan profile, correct GPU synchronization, image quality or performance.

### Validation gap and stale records

Windows workflow run #12 passed at commit `ea4d8315c289277b5b651b9a1d755b74662572d5`. It compiled `lumatrace_lt2_selected_points.comp.spv` and passed the then-configured 18-frame benchmark, but that run used Vulkan Raster and LT2 DX11 profiles; it did **not** execute LT2 Vulkan.

The Run #15 source blob has since been restored as valid C++ in commit `765b40e6752a27608049bcf169e9be23ed8aaef9`. Run #18 compiled the Windows app and benchmark successfully at that commit, but runtime LT2 Vulkan validation failed. Run #12 validates only its older commit and does not validate LT2 Vulkan.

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


## Run #15 failure and source integrity deviation

Run #15 (workflow run `47119354410`, head `3898a6eab4883412ccb495c0f580a26d74b49717`) completed Qt/Vulkan SDK setup and scene V17.644 retrieval/verification. Its combined configure/build step failed; the 18-frame benchmark was skipped. The uploaded metadata artifact is only 406 bytes and contains the requested profile list, not rendered images.

Commit comparison identifies a source integrity regression earlier in this branch history. At commit `8c104bdefe37132c9e4be0ec7ee2bdae754b83aa`, `v17/vulkan/m3d_vulkan.cpp` changed from the valid 2,499-line C++ file at parent `3913d1bfd03be518fa632f3763fb9a72f4df7e23` (152,625 characters) to a one-line binary-like blob (75,030 decoded characters). It remains in that form at the Run #15 head. The GitHub commit comparison reports a binary replacement (1 addition, 2,499 deletions), so the change cannot be recovered from a text patch. This invalid source is the concrete cause to address before another CMake/build attempt.

The workflow log download endpoint currently fails with a transport-closed error, and the job annotation reports only exit code 1. Therefore the exact first CMake/compiler diagnostic is unavailable from the connector. Do not mark the build failure resolved based on this diagnosis alone.

### Recovery and validation required

1. Recover/reconstruct the Vulkan renderer source and reapply the intended LT2 changes as normal UTF-8 C++; the pre-regression parent restores the older renderer only and does not contain the new LT2 implementation.
2. Run source/static checks, then CMake configure and compile the app and benchmark on Windows with Qt and Vulkan SDK.
3. Run all 18 requested frames in sequence: DX11 (4), Vulkan (4), LT2 DX11 (5), LT2 Vulkan (5). Confirm LT2 Vulkan reports active dispatch on all five requested frames.
4. Preserve full build logs, benchmark images, and telemetry. Compare output and timings before describing LT2 Vulkan as validated.


## Run #18 — compile succeeded, LT2 Vulkan initialization failed

Workflow run [#18](https://github.com/glaby91/moteur3d/actions/runs/47143362307) at commit `765b40e6752a27608049bcf169e9be23ed8aaef9`:
- Qt, Vulkan SDK/loader and the pinned V17.644 scene setup passed.
- CMake configuration and compilation of the app and benchmark passed.
- The benchmark produced 13 successful frames: DX11 (4), Vulkan (4), LT2 DX11 (5). The first LT2 Vulkan frame failed before an image was produced. Total frame records: 14/18; six PNG captures were preserved.
- Runtime error: `LT2 Vulkan: geometry or dispatch exceeds device storage-buffer/workgroup limits.` Telemetry identifies llvmpipe and a scene with 1,475,911 triangles. The pre-fix Vulkan LT2 geometry layout used 36 bytes for each of three vertices per triangle (159,398,388 bytes). This is the likely storage-range trigger; the workflow did not record the exact `maxStorageBufferRange` value.

### Follow-up correction now on the branch

Commit `e01f6d5130407ad37fa9c79ad5aa77e76134a7c8` reduces Vulkan LT2 geometry to position+packed normal (16 bytes per vertex; 70,843,728 bytes for this scene) while leaving the DX11 vertex layout unchanged. Review of that change found three missing shader/ABI links, which are now fixed on the current branch:
- Vulkan center-radiance kernel reads the compact vertex stream.
- Raster fragment shader receives the compact-geometry flag and uses the matching 4-word stride.
- GLSL bitcast uses `uvec3`; source preflight now checks these contracts.

Windows workflow run #19 on the first compact layout failed during compilation. Logs identified both an invalid GLSL bitcast in `raster.frag` (`uintBitsToFloat(vec3(...))`) and MSVC `C2026` for the oversized embedded HLSL string. The GLSL input type and compact-kernel routing were corrected. Run #22 then confirmed the remaining compile blocker was only `C2026`. The embedded HLSL literal was shortened to 15,848 characters (from 16,673) without changing shader operations. Run #23 on this corrected revision is pending/in progress; no validation of all 18 benchmark frames has passed yet. All CI Vulkan runs use llvmpipe, not physical GPU hardware.


## Static pass — 2026-12-03: center-radiance validity gate

**Finding:** the Vulkan fragment shader suppresses ordinary local diffuse lighting and adds LT2 center/interpolated radiance whenever `f.misc.z` enables LT2 and the primitive is mapped. It does not check `lt2CenterValid_`. The center buffer is zero-initialized, and the workflow explicitly sets `M3D_V17_LUMATRACE2_VULKAN_SKIP_CENTER=1`; therefore mapped geometry can be rendered with zero/stale LT2 radiance while the profile still reports LT2 active. Lighting invalidation also clears `lt2CenterValid_` while the fragment path remains enabled.

**Planned correction:** publish center-radiance validity through the existing `lt2Controls` frame uniform and require it in both fragment-shader LT2 branches. Until center data is valid, retain the established Vulkan raster diffuse-light path. This keeps skip-center runs useful for dispatch testing without misrepresenting an uncomputed buffer as rendered LT2 lighting.

**Verification boundary:** reviewed the PR head source and workflow configuration statically. No compilation or rendering was run; this pass does not validate Vulkan synchronization or image quality.


## Static pass — 2026-12-03: scene replacement invalidation

**Finding:** `sceneKey()` classifies scene identity/content and geometry changes as `Full` or `Geometry`, and the raster mesh is rebuilt when either occurs. LT2 preparation (`prepareLt2`) currently runs only when LT2 is first enabled. On later scene changes, the raster can therefore use a new mesh with the previous LT2 BVH, CPU object-to-triangle map, compact geometry and sampling plan.

**Planned correction:** rebuild LT2 resources for `Geometry` and `Full` invalidations before rebuilding/drawing the raster mesh. Avoid a duplicate build on first enable, since that frame already prepared LT2 from the current scene. Parameter-only changes remain handled by the existing per-frame lighting-generation invalidation.

**Verification boundary:** confirmed by static control-flow review of `render()`, `sceneKey()` and `vkdirty::classify()`. No compilation or rendering was run.


## Static pass — 2026-12-03: primitive identity through indexed preparation

**Result:** no defect found in this path. `GpuVertex` includes `primitiveId`; the static mesh preparer hashes and compares every byte of the vertex, then emits a matching index for each original vertex. Therefore it cannot merge vertices belonging to different LT2 primitive IDs, and indexed preparation preserves the source triangle order/identity needed by the fragment shader.

**Verification boundary:** source inspection only; no compilation or rendering was run.


## Compatibility pass — 2026-12-03: preserve LT2 DX11

**Result:** the Vulkan-specific fixes in commits `3d9cfb4`, `165c550` and `0be91a8` touch only Vulkan renderer/shader files; the shared audit record is in this document. The DX11 layout builder sets the index flag (bit 0), shared-ray flag (bit 1), and split-count bits starting at bit 3. It leaves bit 2 (`0x4`) clear. The compact Vulkan loader is selected only when bit 2 is set; otherwise it calls the existing `loadVertex`. The existing DX11 extended dispatch still uses the shared `Plan::schedule` and consumes a read-only `DispatchView`; this adapter does not replace the LT2 sampling policy.

No DX11 code change was needed for the two Vulkan correctness fixes. No compilation or rendering was run for this compatibility pass.
