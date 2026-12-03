# Z Escargot Vulkan port — audit and plan

Status: port in progress. Pass 1 audit is recorded; Pass 2 carries authored receiver IDs through the Vulkan raster interfaces. Pass 3 has added projected-layer GLSL and shader build rules, but Vulkan resources, packet upload, main-fragment sampling, and dispatch are not connected. Escargot is not active on Vulkan. No compilation or runtime test has been run.

## Scope

Port the already validated Z Escargot path from the dedicated DX11 branch to the Vulkan raster backend. Keep the existing DX11 path intact. Work only on `feature/z-escargot-vulkan`, based on validated DX11 commit `377dca9956cf6fde766197910635b2cb990f4064`. Do not change `master` or the DX11 branch.

## Findings from the DX11 branch

- `Request::escargot` is part of the shared render request.
- The DX11 adapter checks this flag and calls `renderD3D11EscargotRaster`.
- The Vulkan adapter currently ignores this flag and calls the ordinary Vulkan raster preview or direct-present path.
- The shared Escargot preparation builds projected optical ranges and resident blocks, but the submission calls are D3D11-specific or LumaTrace-specific.
- DX11's `ProjectedOptics` renders up to four projected layers, with depth testing, opaque/transparent passes, receiver-plane clipping, a scissored viewport, shadow/material inputs, and a cache keyed to the optical plan and lighting state.
- Vulkan currently has regular raster graphics pipelines and descriptor/render-pass infrastructure; the audited shader build rules compile raster, sky, and atmosphere GLSL to SPIR-V. No Escargot Vulkan pipeline, image-layer resource, or shader integration is present.
- The direct Vulkan path owns a swapchain renderer and returns no CPU image. Escargot must therefore be composed before presentation on the GPU; CPU readback is not a suitable native path.
- The UI/backend capability gate currently does not advertise Escargot for Vulkan.

## Port requirements

1. Route an Escargot request to an explicit Vulkan Escargot entry point in both preview and native direct-present modes.
2. Reuse the existing shared optical-plan preparation and receiver ownership data where platform-independent. Keep API-specific GPU submission isolated from the DX11 implementation.
3. Add Vulkan resources for projected color/depth layers and resident optical geometry/blocks, with explicit lifetime, resize, scene-revision, shadow, and lighting invalidation.
4. Add Vulkan graphics pipelines and GLSL/SPIR-V shader integration for projected layer rendering and final sampling/composition. Match DX11's clipping, depth, transparent blending, material/albedo choice, lighting, and shadow behavior.
5. Declare and enforce image layouts, access masks, and pipeline-stage dependencies between projected rendering, main-scene sampling, and swapchain output. Preserve zero CPU readback in native presentation.
6. Make preview return a complete frame and make direct presentation use the same Escargot path. If Escargot was requested and its Vulkan path fails, report that failure; do not silently present ordinary Vulkan raster as if Escargot were active.
7. Enable the Vulkan Escargot UI/launcher gate only after both Vulkan output modes dispatch to the new path.

## Pass 2 checkpoint — Vulkan receiver IDs

The Vulkan mesh builder now copies each triangle's authored Escargot receiver ID into its GPU vertex. Candidate receiver geometry is kept out of the box and foliage instancing shortcuts so its identity survives mesh conversion. The Vulkan raster, box, and foliage vertex layouts now pass a receiver ID to a matching fragment input; ordinary/instanced geometry carries ID zero. The main fragment still does not consume the ID. This is preparatory plumbing only: no Vulkan Escargot output path or UI option is enabled yet.

## Pass 3 checkpoint — projected layer shaders

Added GLSL vertex/fragment stages matching the DX11 projected optical layer inputs, with Vulkan camera projection, receiver-plane clipping, albedo/preserved-albedo selection, illumination, emission, and opacity. CMake now includes these two shader sources in the Vulkan SPIR-V target. The renderer now reserves descriptor bindings for the packet SSBO and projected layer array, creates a clamped sampler and valid 1×1 fallback resources, and releases them with the Vulkan context. The projected shaders are still not loaded or dispatched by `VulkanRaster`; no per-frame layer targets, packet upload, or final Escargot sampling has been implemented.

## Work sequence

- Pass 1 — establish the isolated branch and record this audit.
- Pass 2 — map the Vulkan frame/image/descriptor lifetime and define the narrow Escargot submission API.
- Pass 3 — implement projected layers, resident geometry upload, and graphics shaders/pipelines.
- Pass 4 — connect final composition, preview/direct-present dispatch, and backend capability gate; statically review error and invalidation paths.
- Pass 5 — report remaining verification requirements. Compilation and runtime comparison require separate authorization.

## Verification boundary

This document records static source inspection only. It is not evidence that Vulkan Escargot is implemented, compiled, or visually validated. No shader or C++ code has been changed in this pass.
